#!/usr/bin/env python3
"""
List the data objects that touch in the PS1 image but are apart in the PC
build (an audit aid, not a build step).

Some of the game's tables run on into the object after them: a list ends with
the next table's first entry, a font header carries on into its glyphs, an
alias near the end of one object is read past it. That works on the PS1
because the link keeps .data in source order. MSVC emits a unit's globals in
reverse order and 8-aligns objects of 64 bytes or more, so those pairs come
apart. A pair that must stay together is put in grouped sections
(#pragma data_seg(".data$xxN")), which the linker merges in name order.

For every data symbol with a PS1 address (D_XXXXXXXX, or a name from
config/symbol_addrs.<overlay>.txt) this takes, in PS1 address order, the next
one. The pair touched on the PS1 if the distance between them is the room the
first has in the PC map, give or take the up to 7 bytes of alignment after it
(the map gives no sizes). It is reported if the PC map does not keep that
distance.

Most reported pairs are harmless neighbours: read each one's code to see
whether anything reaches from the first into the second. Aliases into the
first (from build/<overlay>_aliases.txt) are listed beside it, since they are
the usual way in.

usage: check_adjacency.py <map file> <symbol_addrs file> <aliases log>
"""
import re
import sys

MAP_RE = re.compile(r"^\s*([0-9a-f]{4}):([0-9a-f]{8})\s+(\S+)\s+([0-9a-f]{8})\s+(?:f\s+)?(?:i\s+)?(\S+)\s*$")
ADDR_RE = re.compile(r"^(\w+)\s*=\s*0x([0-9A-Fa-f]{8});")
ALIAS_RE = re.compile(r"^(\w+) = (\w+) \+ 0x([0-9A-F]+)")
DNAME_RE = re.compile(r"^[DX]_([0-9A-F]{8})$")


def main():
    map_path, addrs_path, alias_path = sys.argv[1:4]

    ps1 = {}
    for line in open(addrs_path, encoding="utf-8", errors="replace"):
        m = ADDR_RE.match(line)
        if m and "type:func" not in line:
            ps1[m.group(1)] = int(m.group(2), 16)

    aliases = {}  # alias name -> (base, offset)
    for line in open(alias_path):
        m = ALIAS_RE.match(line)
        if m:
            aliases[m.group(1)] = (m.group(2), int(m.group(3), 16))

    syms = []  # (section, pc address, name, object)
    sections = {}
    in_syms = False
    for line in open(map_path):
        if "Publics by Value" in line:
            in_syms = True
            continue
        if not in_syms:
            m = re.match(r"^\s*([0-9a-f]{4}):([0-9a-f]{8}) ([0-9a-f]{8})H (\S+)\s+(\w+)", line)
            if m:
                sections.setdefault(int(m.group(1), 16), []).append(m.group(4))
            continue
        m = MAP_RE.match(line)
        if not m:
            continue
        sec = int(m.group(1), 16)
        if not any(s.startswith((".data", ".bss", ".rdata")) for s in sections.get(sec, [])):
            continue
        name = m.group(3)
        name = name[1:] if name.startswith("_") else name
        syms.append((sec, int(m.group(2), 16), name, m.group(5)))

    # the room each real object has: up to the next real object in its section
    real = sorted(s for s in syms if s[2] not in aliases)
    room = {}
    for i, (sec, addr, name, obj) in enumerate(real):
        nxt = real[i + 1] if i + 1 < len(real) and real[i + 1][0] == sec else None
        room[name] = (nxt[1] - addr) if nxt else None
    pc = {name: (sec, addr, obj) for sec, addr, name, obj in syms}

    def ps1_addr(name):
        m = DNAME_RE.match(name)
        return int(m.group(1), 16) if m else ps1.get(name)

    placed = sorted((ps1_addr(n), n) for n in pc if n not in aliases and ps1_addr(n) is not None)
    into = {}
    for a, (base, off) in aliases.items():
        into.setdefault(base, []).append((off, a))

    found = 0
    for (a_ps1, a), (b_ps1, b) in zip(placed, placed[1:]):
        dist = b_ps1 - a_ps1
        r = room.get(a)
        if r is None or not r - 8 < dist <= r:
            continue  # a gap on the PS1 too, or the first is bigger on PC
        (sa, pa, oa), (sb, pb, ob) = pc[a], pc[b]
        if sa == sb and pb - pa == dist:
            continue
        found += 1
        where = f"+0x{pb - pa:X}" if sa == sb else "another section"
        al = ", ".join(f"{n}=+0x{o:X}" for o, n in sorted(into.get(a, [])))
        print(f"{a} ({oa}) -> {b} ({ob}): PS1 +0x{dist:X}, PC {where}" + (f"   aliases: {al}" if al else ""))
    print(f"{found} pairs that touch on the PS1 are apart on PC", file=sys.stderr)


if __name__ == "__main__":
    main()
