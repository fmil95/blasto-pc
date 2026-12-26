#!/usr/bin/env python3
"""
Translate hand-written MIPS (src/blasto/gtedraw.s) into C for the PC build.

gtedraw.s is not compiler output: it switches $sp to the scratchpad, keeps
data in $gp and $fp, returns from shared tails through return addresses it
sets by hand, and recurses through a stack it keeps in the scratchpad. Its
C equivalent is generated instruction by instruction, keeping exactly what
the CPU does:

- every register is a 32-bit local; $zero reads 0;
- branch and jump delay slots run before the branch is taken;
- a load whose result the next instruction reads gives that instruction the
  old value (the R3000's load delay);
- `jr $ra` goes to the label whose address $ra holds (the hand-set return
  addresses), or returns;
- the scratchpad (0x1F800000) and the low RAM below the executable
  (0x80010000-0x80034800) that the code addresses by number are the PC's
  psx_scratchpad and D_80010000; a NULL pointer (the code stores through
  D_800CDDA4 when the game left it 0, harmless in the PS1's RAM at 0) is
  pc_null_page; every other address is a real pointer;
- the GTE is the port's (gte.c): mtc2/mfc2/ctc2/cfc2/lwc2/swc2 move its
  registers by number, and each command calls psx_gte_op;
- an ordering-table slot (`andi rd, rs, 0x1FFC`) past the table's far end
  is clamped to the far end instead of wrapping to the near end, or with
  stable 3D in a table of its own (blasto_pc.c);
- the registers that carry projected vertices (XY_REGS) each have an
  `x_...` beside them with the vertex's exact position (exact.c), carried
  along where the vertex is loaded, stored, moved to or from the GTE,
  shifted, or put into the shadow's picture;
- the screen's left and right edges, where polygons being split are left
  out, move by pc_cull (blasto_pc.c) with Hor+ and 60 FPS;
- ordering-table links made from a primitive's address (`and rd, prim,
  0xFFFFFF` stored into an OT entry) use psx_link, as libgpu does.

The VERSION_BABES alternatives are left out: this is BLASTO.EXE's code.

usage: mips2c.py [--trace] <gtedraw.s> <out.c>

--trace records the gtedraw.s line of each instruction and logs it when an
address in the first 64 KiB (a NULL pointer) is used.
"""
import re
import sys

REGS = ["zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7",
        "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"]

GTE_OPS = {
    "rtps": 0x0180001, "rtpt": 0x0280030, "nclip": 0x1400006, "avsz3": 0x158002D,
    "avsz4": 0x168002E, "dpcs": 0x0780010, "ncct": 0x118043F,
}

# Registers that hold a projected vertex's x, y word somewhere.
XY_REGS = {"t5", "t6", "t7", "s0", "s1", "s2"}
SXY = {"$12", "$13", "$14"}


# The C signature of each routine (as its callers declare it); arguments go
# to a0-a3 in order.
SIGNATURES = {
    "func_8007CC2C": "void func_8007CC2C(void *a0_, s32 a1_, void *a2_)",
    "func_8007D0EC": "void func_8007D0EC(void *a0_, s32 a1_)",
    "func_8007D5E8": "void func_8007D5E8(void)",
    "func_8007D5F0": "void func_8007D5F0(void)",
    "func_8007D5F8": "void func_8007D5F8(void)",
    "func_8007D608": "void func_8007D608(void *a0_, s32 a1_)",
    "func_8007DAE8": "void func_8007DAE8(u8 *a0_, s32 a1_, s32 a2_, s32 a3_)",
    "func_8007E00C": "void func_8007E00C(u8 *a0_, s32 a1_, s32 a2_, s32 a3_)",
    "func_8007E688": "void func_8007E688(u8 *a0_, s32 a1_, s32 a2_, s32 a3_)",
    "func_8007F6F4": "void func_8007F6F4(u8 *a0_, s32 a1_, s32 a2_, s32 a3_)",
    "func_80080924": "void func_80080924(s32 a0_, s32 a1_, s32 a2_, u32 a3_)",
}

# Masks of a primitive's address into an ordering-table link:
# (address register, mask register) of `and rd, address, mask`.
LINK_MASKS = {("t1", "t8"), ("t4", "t3"), ("a3", "t3"), ("t8", "t3")}

LOADS = {"lw": ("u32", "s32"), "lh": ("s16", "s32"), "lhu": ("u16", "u32"), "lb": ("s8", "s32"),
         "lbu": ("u8", "u32")}
STORES = {"sw": "u32", "sh": "u16", "sb": "u8"}
BRANCH1 = {"beqz": "==", "bnez": "!=", "bgez": ">=", "bltz": "<", "blez": "<=", "bgtz": ">"}


class Insn:
    def __init__(self, op, args, line):
        self.op, self.args, self.line = op, args, line
        self.labels = []


def parse(path):
    """Functions as lists of instructions, and the data labels."""
    funcs, data = [], {}
    cur = None
    skip = []  # .ifdef VERSION_BABES state: True while lines are left out
    in_comment = False
    dname = None
    pending = []
    for n, raw in enumerate(open(path), 1):
        line = raw.split("#")[0].rstrip()
        if in_comment:
            if "*/" in line:
                in_comment = False
                line = line.split("*/", 1)[1]
            else:
                continue
        line = re.sub(r"/\*.*?\*/", "", line)
        if "/*" in line:
            in_comment = True
            line = line.split("/*")[0]
        s = line.strip()
        if not s:
            continue
        if s.startswith(".ifdef"):
            skip.append(s.split()[1] == "VERSION_BABES")
            continue
        if s == ".else":
            skip[-1] = not skip[-1]
            continue
        if s == ".endif":
            skip.pop()
            continue
        if any(skip):
            continue
        if s.startswith("glabel "):
            cur = (s.split()[1], [])
            funcs.append(cur)
            pending = []
            continue
        if s.startswith("endlabel "):
            cur = None
            continue
        if s.startswith("dlabel "):
            dname = s.split()[1]
            data[dname] = []
            continue
        if s.startswith("enddlabel"):
            dname = None
            continue
        if dname and s.startswith(".word"):
            data[dname].append(int(s.split()[1], 0))
            continue
        if s.startswith("."):
            m = re.match(r"^\.(L[0-9A-F]+):$", s)
            if m and cur:
                pending.append(m.group(1))
            continue
        if cur is None:
            continue
        parts = s.split(None, 1)
        args = split_args(parts[1]) if len(parts) > 1 else []
        ins = Insn(parts[0], args, n)
        ins.labels, pending = pending, []
        cur[1].append(ins)
    return funcs, data


def split_args(s):
    out, depth, buf = [], 0, ""
    for c in s:
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
        if c == "," and depth == 0:
            out.append(buf.strip())
            buf = ""
        else:
            buf += c
    if buf.strip():
        out.append(buf.strip())
    return out


symbols = set()
TRACE = False


def reloc(expr, kind):
    """%hi(SYM + k) / %lo(SYM + k): C for the symbol's address, split as
    the PC keeps whole addresses in registers (%hi gives all of it, %lo 0).
    Symbols in the scratchpad (D_1F80xxxx) keep their number."""
    m = re.match(r"^(\w+)\s*(?:\+\s*(\w+))?$", expr.strip())
    sym, k = m.group(1), int(m.group(2), 0) if m.group(2) else 0
    s = re.match(r"^D_(1F80[0-9A-F]{4})$", sym)
    if s:
        v = int(s.group(1), 16) + k
        return str((v >> 16) if kind == "hi" else (v & 0xFFFF))
    symbols.add(sym)
    if kind == "lo":
        return "0"
    return f"((u32){sym} + {k})" if k else f"(u32){sym}"


def imm(expr, signed=True):
    """An immediate as C: a number (16-bit sign-extended when signed), or the
    address of a symbol."""
    m = re.match(r"^%(hi|lo)\((.*)\)$", expr.strip())
    if m:
        r = reloc(m.group(2), m.group(1))
        if r.lstrip("-").isdigit():
            return int(r), None
        return None, r
    v = eval(expr, {"__builtins__": {}})
    if signed:
        v &= 0xFFFF
        if v & 0x8000:
            v -= 0x10000
    return v, None


def num(v):
    if v < 0:
        return f"(u32){v}"
    return f"{v}" if v < 0x10000 else f"0x{v & 0xFFFFFFFF:X}u"


def reg(name):
    name = name.lstrip("$")
    assert name in REGS, name
    return "0u" if name == "zero" else name


def mem(arg):
    m = re.match(r"^(.*)\((\$\w+)\)$", arg)
    off, base = m.group(1) or "0", reg(m.group(2))
    v, sym = imm(off)
    if sym:
        return f"M({base} + {sym})"
    return f"M({base} + {num(v)})" if v else f"M({base})"


def reads(ins):
    """Registers an instruction reads."""
    op, a = ins.op, ins.args
    regs = []
    if op in LOADS or op in STORES or op in ("lwc2", "swc2"):
        regs.append(re.search(r"\((\$\w+)\)", a[-1]).group(1))
        if op in STORES:
            regs.append(a[0])
    elif op in ("mtc2", "ctc2"):
        regs.append(a[0])
    elif op in ("lui", "mfc2", "cfc2", "mflo", "mfhi", "j", "b", "nop", "break") or op in GTE_OPS or \
            op in ("sqr", "mvmva"):
        pass
    elif op == "jr":
        regs.append(a[0])
    else:
        regs += [x for x in a[1:] if x.startswith("$")]
        if op in BRANCH1 or op in ("beq", "bne", "multu", "mult"):
            regs = [x for x in a if x.startswith("$")]
    return {r.lstrip("$") for r in regs} - {"zero"}


def dest(ins):
    if ins.op in LOADS or ins.op in ("mfc2", "cfc2"):
        return ins.args[0].lstrip("$")
    return None


def emit_insn(ins, fname, nxt):
    """C for one instruction (not a branch)."""
    op, a = ins.op, ins.args
    if op == "nop":
        return ""
    if op in GTE_OPS:
        return f"psx_gte_op(0x{GTE_OPS[op]:07X});"
    if op == "sqr":
        return f"psx_gte_op(0x{0x0A00428 | int(a[0], 0) << 19:07X});"
    if op == "mvmva":
        sf, mx, v, cv, lm = (int(x, 0) for x in a)
        return f"psx_gte_op(0x{0x0400012 | sf << 19 | mx << 17 | v << 15 | cv << 13 | lm << 10:07X});"
    if op == "break":
        return f'psx_log("blasto: {fname}: break at gtedraw.s:{ins.line}\\n");'
    if op in ("mtc2", "ctc2"):
        return f"psx_gte_{op}({a[1].lstrip('$')}, {reg(a[0])});"
    if op == "lwc2":
        return f"psx_gte_mtc2({a[0].lstrip('$')}, *(u32 *){mem(a[1])});"
    if op == "swc2":
        return f"*(u32 *){mem(a[1])} = (u32)psx_gte_mfc2({a[0].lstrip('$')});"
    if op in ("multu", "mult"):
        t = "u64" if op == "multu" else "s64"
        c = "u32" if op == "multu" else "s32"
        return f"{{ {t} p_ = ({t})({c}){reg(a[0])} * ({c}){reg(a[1])}; lo = (u32)p_; hi = (u32)(p_ >> 32); }}"
    if op in STORES:
        return f"*({STORES[op]} *){mem(a[1])} = ({STORES[op]}){reg(a[0])};"
    if op == "lui" and a == ["$v1", "(0x2000000 >> 16)"]:
        # the right edge of the screen, for polygons all past it
        return "v1 = (u32)(0x200 + pc_cull) << 16;"
    if op == "lui" and a == ["$v1", "(0xF00000 >> 16)"]:
        return "v1 = (u32)(0xF0 + pc_cull_y) << 16;"
    if op == "and" and getattr(ins, "all_above", False):
        return "v0 = (s32)s0 >> 16 < -pc_cull_y && (s32)s1 >> 16 < -pc_cull_y && (s32)s2 >> 16 < -pc_cull_y ? 0x80000000u : 0;"
    if op == "and" and getattr(ins, "all_left", False):
        # v1 is the sign of x: the polygon is all past the left edge
        return "v0 = (s16)s0 < -pc_cull && (s16)s1 < -pc_cull && (s16)s2 < -pc_cull;"
    d = a[0].lstrip("$") if a else None
    if d == "zero":
        return ""  # writes to $zero are dropped
    if op in ("mfc2", "cfc2", "mflo", "mfhi") or op in LOADS:
        if op in LOADS:
            t, w = LOADS[op]
            val = f"({w})*({t} *){mem(a[1])}"
        elif op in ("mflo", "mfhi"):
            val = op[2:]
        else:
            val = f"(u32)psx_gte_{op}({a[1].lstrip('$')})"
        if op not in ("mflo", "mfhi") and nxt is not None and d in reads(nxt):
            # the next instruction still sees the old value
            return f"ld_ = (u32){val};", d
        return f"{d} = (u32){val};"
    if op == "lui":
        v, sym = imm(a[1], signed=False)
        return f"{d} = {sym};" if sym else f"{d} = 0x{(v << 16) & 0xFFFFFFFF:X}u;"
    s = reg(a[1]) if len(a) > 1 and a[1].startswith("$") else None
    t = reg(a[2]) if len(a) > 2 and a[2].startswith("$") else None
    if op in ("addu", "add"):
        return f"{d} = {s} + {t};"
    if op in ("subu", "sub"):
        return f"{d} = {s} - {t};"
    if op == "negu":
        return f"{d} = 0u - {s};"
    if op == "and":
        if (a[1].lstrip("$"), a[2].lstrip("$")) in LINK_MASKS:
            return f"{d} = psx_link((void *){s}); /* {s} & {t} */"
        return f"{d} = {s} & {t};"
    if op in ("or", "xor"):
        return f"{d} = {s} {'|' if op == 'or' else '^'} {t};"
    if op == "nor":
        return f"{d} = ~({s} | {t});"
    if op == "slt":
        return f"{d} = (s32){s} < (s32){t};"
    if op == "sltu":
        return f"{d} = {s} < {t};"
    if op in ("sll", "srl", "sra"):
        sa = int(a[2], 0)
        if op == "sra":
            return f"{d} = (u32)((s32){s} >> {sa});"
        return f"{d} = {s} {'<<' if op == 'sll' else '>>'} {sa};"
    if op in ("sllv", "srlv", "srav"):
        if op == "srav":
            return f"{d} = (u32)((s32){s} >> ({t} & 31));"
        return f"{d} = {s} {'<<' if op == 'sllv' else '>>'} ({t} & 31);"
    if op == "addiu" and a[1:] == ["$zero", "0x251C"]:
        return f"{reg(a[0])} = pc_far_y;"
    if op in ("addiu", "addi"):
        v, sym = imm(a[2])
        return f"{d} = {s} + {sym};" if sym else f"{d} = {s} + {num(v)};"
    if op in ("andi", "ori", "xori"):
        v, sym = imm(a[2], signed=False)
        assert sym is None, ins.line
        if op == "andi" and v & 0xFFFF == 0x1FFC:
            # An ordering-table slot (2048 entries): depth past the far end
            # wrapped around to the nearest slots, so distant ground drawn in
            # a cutscene landed on top of everything as thin lines. Clamped
            # to the farthest slot on PC, or in the far table (blasto_pc.c).
            return f"{d} = pc_ot_slot((s32){s});"
        return f"{d} = {s} {dict(andi='&', ori='|', xori='^')[op]} 0x{v & 0xFFFF:X}u;"
    if op == "slti":
        v, _ = imm(a[2])
        return f"{d} = (s32){s} < {v};"
    if op == "sltiu":
        v, _ = imm(a[2])
        return f"{d} = {s} < 0x{v & 0xFFFFFFFF:X}u;"
    raise SystemExit(f"gtedraw.s:{ins.line}: no translation for {op}")


def is_branch(ins):
    return ins.op in BRANCH1 or ins.op in ("beq", "bne", "b", "j", "jr")


def cond(ins):
    a = ins.args
    if ins.op in BRANCH1:
        return f"(s32){reg(a[0])} {BRANCH1[ins.op]} 0", a[1]
    if ins.op in ("beq", "bne"):
        return f"{reg(a[0])} {'==' if ins.op == 'beq' else '!='} {reg(a[1])}", a[2]
    return None, a[0]


def emit_xy(ins, out):
    """The exact position's part of an instruction, around its C `out`."""
    a = ins.args
    d = a[0].lstrip("$") if a else ""
    if ins.op == "swc2" and a[0] in SXY:
        st = f"psx_gte_stsxy{int(a[0][1:]) - 12}({mem(a[1])});"
        if a[0] == "$14" and a[1] == "0x8($a1)":
            # the new corner of a polygon split in two, in the middle of the
            # edge from $a0's to $a1's (which it replaces)
            return f"psx_exact_middle({mem('0x8($a0)')}, {mem(a[1])}); " + st
        return st
    if d not in XY_REGS:
        return out
    if ins.op == "lw" and a[0] not in a[1]:  # not a pointer followed
        return f"{out} psx_exact_load({mem(a[1])}, {d}, &x_{d});"
    if ins.op == "sw":
        return f"{out} psx_exact_store({mem(a[1])}, {d}, &x_{d});"
    if ins.op == "mfc2" and a[1] in SXY:
        return f"{out} psx_exact_mfc2({a[1][1:]}, &x_{d});"
    if ins.op == "mtc2" and a[1] in SXY:
        return f"{out} psx_exact_mtc2({a[1][1:]}, &x_{d});"
    if ins.op == "or" and a[1:] == ["$v0", "$v1"]:  # its place in the shadow's picture
        return f"{out} psx_exact_shadow(&x_{d}, {d});"
    if ins.op == "addu" and a[1] == a[0] and a[2] != "$zero":
        return f"ld_ = {d}; {out} psx_exact_move(&x_{d}, ld_, {d});"
    return out


def translate(fname, body, out):
    # every instruction's address, checked against the labels the file has
    start = int(fname[5:], 16)
    for k, ins in enumerate(body):
        for l in ins.labels:
            if int(l[1:], 16) != start + 4 * k:
                raise SystemExit(f"gtedraw.s:{ins.line}: {l} is not at 0x{start + 4 * k:08X}")
    # `ori v1, zero, 0x8000` and three `and`: whether x is negative in the
    # three corners s0, s1 and s2, the left edge of the PS1's screen
    for k, ins in enumerate(body):
        if ins.op == "ori" and ins.args == ["$v1", "$zero", "0x8000"]:
            want = [["$v0", "$s0", "$s1"], ["$v0", "$v0", "$s2"], ["$v0", "$v0", "$v1"]]
            assert [(i.op, i.args) for i in body[k + 1:k + 4]] == [("and", w) for w in want], ins.line
            body[k + 3].all_left = True
    # the same two `and` and a bltz: y is negative in all three, the top
    for k, ins in enumerate(body[:-1]):
        if ins.op == "and" and ins.args == ["$v0", "$v0", "$s2"] and body[k + 1].op == "bltz":
            assert body[k + 1].args[0] == "$v0" and body[k - 1].args == ["$v0", "$s0", "$s1"], ins.line
            ins.all_above = True
    returns = []  # where hand-set return addresses point
    for ins in body:
        if ins.op == "ori" and ins.args[0] == "$ra":
            m = re.search(r"0x([0-9A-F]{8})", ins.args[2])
            k = (int(m.group(1), 16) - start) // 4
            l = "L" + m.group(1)
            if l not in body[k].labels:
                body[k].labels.append(l)
            returns.append(l)
    labels = {l for ins in body for l in ins.labels}

    lines = []

    def one(ins, nxt, indent):
        c = emit_insn(ins, fname, nxt)
        if not isinstance(c, tuple):
            c = emit_xy(ins, c)
        if TRACE and not isinstance(c, tuple):
            c = f"trace_line_ = {ins.line}; " + c
        if isinstance(c, tuple):
            return [indent + c[0]], c[1]
        return ([indent + c] if c else []), None

    i = 0
    while i < len(body):
        ins = body[i]
        for l in ins.labels:
            lines.append(f"{l}:")
        if is_branch(ins):
            slot = body[i + 1]
            delay, late = one(slot, None, "    ")
            assert late is None
            if ins.op == "jr":
                assert ins.args[0] == "$ra", ins.line
                lines.append("    {")
                lines += ["    " + d for d in delay]
                lines.append("        goto ret_;")
                lines.append("    }")
            else:
                c, target = cond(ins)
                target = target.lstrip(".")
                assert target in labels, (fname, ins.line, target)
                if c is None:
                    lines.append("    {")
                    lines += ["    " + d for d in delay]
                    lines.append(f"        goto {target};")
                    lines.append("    }")
                else:
                    lines.append(f"    if ({c})")
                    lines.append("    {")
                    lines += ["    " + d for d in delay]
                    lines.append(f"        goto {target};")
                    lines.append("    }")
            # the delay slot as an instruction of its own: reached by falling
            # through a conditional branch, or by a jump to its label
            for l in slot.labels:
                lines.append(f"{l}:")
            if c_falls(ins) or slot.labels:
                d2, late = one(slot, body[i + 2] if i + 2 < len(body) else None, "    ")
                lines += d2
                if late:
                    raise SystemExit(f"gtedraw.s:{slot.line}: load delay out of a delay slot")
            i += 2
            continue
        nxt = body[i + 1] if i + 1 < len(body) else None
        c, late = one(ins, nxt, "    ")
        lines += c
        if late:
            if nxt.labels or is_branch(nxt):
                raise SystemExit(f"gtedraw.s:{ins.line}: load delay into a label or branch")
            c2, late2 = one(nxt, body[i + 2] if i + 2 < len(body) else None, "    ")
            assert late2 is None
            lines += c2
            lines.append(f"    {late} = ld_;")
            i += 2
            continue
        i += 1

    out.append(SIGNATURES[fname])
    out.append("{")
    params = re.findall(r"\b(a[0-3])_\b", SIGNATURES[fname])
    decl = []
    for r in REGS[1:]:
        if r in params:
            decl.append(f"{r} = (u32){r}_")
        elif r == "sp":
            decl.append("sp = (u32)(stack_ + sizeof(stack_))")
        elif r == "ra":
            decl.append("ra = 0")  # the return to C
        else:
            decl.append(f"{r} = 0")
    out.append("    u8 stack_[0x100];")
    out.append("    u32 " + ", ".join(decl) + ";")
    out.append("    u32 lo = 0, hi = 0, ld_ = 0;")
    out.append("    PsxExact " + ", ".join(f"x_{r} = {{0}}" for r in sorted(XY_REGS)) + ";")
    out.append("")
    out += lines
    out.append("ret_:")
    if returns:
        out.append("    switch (ra)")
        out.append("    {")
        for r in returns:
            out.append(f"        case 0x{r[1:]}u:")
            out.append(f"            goto {r};")
        out.append("    }")
    out.append("    (void)at; (void)lo; (void)hi; (void)ld_;")
    out.append("    " + " ".join(f"(void)x_{r};" for r in sorted(XY_REGS)))
    out.append("}")
    out.append("")


def c_falls(ins):
    return ins.op in BRANCH1 or ins.op in ("beq", "bne")


def main():
    global TRACE
    args = sys.argv[1:]
    if args[0] == "--trace":
        TRACE = True
        args = args[1:]
    src, dst = args
    funcs, data = parse(src)
    body = []
    for name, ins in funcs:
        translate(name, ins, body)
    out = [
        "/*",
        " * Generated by tools/mips2c.py from src/blasto/gtedraw.s: do not edit.",
        " * The hand-written GTE drawing of BLASTO.EXE, instruction by instruction.",
        " */",
        "#include \"common.h\"",
        "#include \"psyq.h\"",
        "#include \"psxpc.h\"",
        "",
        "typedef unsigned long long u64;",
        "typedef long long s64;",
        "",
        "extern u8 D_80010000[];",
        "extern u8 pc_null_page[0x1000];",
        "extern s32 pc_cull, pc_cull_y;",
        "extern u32 pc_far_y;",
        "u32 pc_ot_slot(s32 at);",
    ]
    for s in sorted(symbols - set(data)):
        out.append(f"extern u8 {s}[];")
    for name, words in data.items():
        out.append(f"static const u32 {name}[] = {{{', '.join(f'0x{w:08X}u' for w in words)}}};")
    out += [
        "",
        "/* An address as the code computes it: the scratchpad and the low RAM",
        " * it names by number are the PC's, NULL is a page that takes what is",
        " * written there, and any other value is a real pointer. */",
        "static int trace_line_;",
        "static __inline u8 *M(u32 a)",
        "{",
        *(['    if (a < 0x10000u)', '    {', '        psx_log("gtedraw.s:%d: address %08x\\n", trace_line_, a);', '    }']
          if TRACE else []),
        "    if (a - 0x1F800000u < 0x400u)",
        "    {",
        "        return psx_scratchpad + (a - 0x1F800000u);",
        "    }",
        "    if (a - 0x80010000u < 0x24800u)",
        "    {",
        "        return D_80010000 + (a - 0x80010000u);",
        "    }",
        "    if (a < 0x1000u)",
        "    {",
        "        return pc_null_page + a;",
        "    }",
        "    return (u8 *)a;",
        "}",
        "",
        "#pragma warning(disable : 4102 4189) /* labels and registers left unused */",
        "",
    ]
    out += body
    open(dst, "w", newline="\n").write("\n".join(out))


if __name__ == "__main__":
    main()
