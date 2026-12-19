#!/usr/bin/env python3
"""
Define, in an overlay's compiled objects, the names its C uses for places
inside other objects (pre-link step).

The PS1 link script names addresses inside C objects: aliases such as
"D_800C1578 = D_800C1554 + 0x24;" in config/linker_syms.<overlay>.txt, and
the X_ targets of data pointers ("X_800CCAB0 = 0x800CCAB0;"). C cannot
declare a name for the inside of an object, but a COFF symbol is only a
section and an offset. So for every D_/X_ name that some object uses and no
object defines, this finds the object named after the nearest lower address
(D_XXXXXXXX), and adds the name to that object's file at the same distance
from it. An alias that would fall outside its base's section is an error.

Run on the objects of one overlay before it is linked. Each object it
patches is kept unpatched beside it (<name>.obj.unaliased, with the patched
file's time); while the object has not been compiled again, the next run
starts from that copy, so aliases that are no longer needed go away.

usage: coff_alias.py <object dir> <log file>
"""
import bisect
import os
import re
import struct
import sys
from pathlib import Path

NAME_RE = re.compile(r"_([DX]_([0-9A-F]{8}))$")
SYM_SIZE = 18


def unaliased(path):
    return path.with_name(path.name + ".unaliased")


def original_bytes(path):
    """The object as the compiler wrote it."""
    keep = unaliased(path)
    if keep.exists():
        if keep.stat().st_mtime_ns == path.stat().st_mtime_ns:
            return keep.read_bytes()
        keep.unlink()  # compiled again since it was patched
    return path.read_bytes()


class Obj:
    def __init__(self, path):
        self.path = path
        self.data = bytearray(original_bytes(path))
        d = self.data
        (self.machine, nsec, _, self.symptr, self.nsym, opt, _) = struct.unpack_from("<HHIIIHH", d, 0)
        if self.machine != 0x14C:
            raise SystemExit(f"{path}: not an x86 COFF object")
        self.sec_size = []
        for i in range(nsec):
            self.sec_size.append(struct.unpack_from("<I", d, 20 + opt + i * 40 + 16)[0])
        self.strtab = self.symptr + self.nsym * SYM_SIZE
        strsize = struct.unpack_from("<I", d, self.strtab)[0]
        if self.strtab + strsize != len(d):
            raise SystemExit(f"{path}: the string table does not end the file")
        self.syms = []  # (index, name, value, section, class)
        i = 0
        while i < self.nsym:
            off = self.symptr + i * SYM_SIZE
            raw = bytes(d[off:off + 8])
            if raw[:4] == b"\0\0\0\0":
                s = self.strtab + struct.unpack_from("<I", raw, 4)[0]
                name = bytes(d[s:d.index(b"\0", s)]).decode()
            else:
                name = raw.rstrip(b"\0").decode()
            value, sec, _, cls, aux = struct.unpack_from("<IhHBB", d, off + 8)
            self.syms.append((i, name, value, sec, cls))
            i += 1 + aux
        self.added = []  # (name, value, section)
        self.changed = {}  # symbol index -> (value, section)

    def save(self):
        d = self.data
        strings = bytearray(d[self.strtab + 4:])
        for index, (value, sec) in self.changed.items():
            struct.pack_into("<Ih", d, self.symptr + index * SYM_SIZE + 8, value, sec)
        recs = bytearray()
        for name, value, sec in self.added:
            raw = name.encode()
            if len(raw) <= 8:
                rec = raw.ljust(8, b"\0")
            else:
                rec = struct.pack("<II", 0, 4 + len(strings))
                strings += raw + b"\0"
            recs += rec + struct.pack("<IhHBB", value, sec, 0, 2, 0)  # external, no aux
        out = d[:self.strtab] + recs + struct.pack("<I", 4 + len(strings)) + strings
        struct.pack_into("<I", out, 12, self.nsym + len(self.added))
        keep = unaliased(self.path)
        if not keep.exists():
            keep.write_bytes(self.path.read_bytes())
        self.path.write_bytes(out)
        t = self.path.stat().st_mtime_ns
        os.utime(keep, ns=(t, t))

    def restore(self):
        """Put back the unpatched object, if a run before patched it."""
        keep = unaliased(self.path)
        if keep.exists():
            self.path.write_bytes(keep.read_bytes())
            keep.unlink()


def main():
    objdir, log = Path(sys.argv[1]), Path(sys.argv[2])
    objs = [Obj(p) for p in sorted(objdir.glob("*.obj"))]

    defined = {}  # name -> (obj, value, section)
    common = set()
    undefined = {}  # name -> [(obj, symbol index)]
    for o in objs:
        for index, name, value, sec, cls in o.syms:
            if cls != 2:
                continue
            if sec > 0:
                defined[name] = (o, value, sec)
            elif sec == 0 and value != 0:
                common.add(name)
            elif sec == 0:
                undefined.setdefault(name, []).append((o, index))

    bases = sorted((int(m.group(2), 16), n) for n in defined if (m := NAME_RE.match(n)))
    addrs = [a for a, _ in bases]
    report = []
    errors = []
    for name in sorted(undefined):
        m = NAME_RE.match(name)
        if not m or name in defined or name in common:
            continue
        addr = int(m.group(2), 16)
        i = bisect.bisect_right(addrs, addr) - 1
        if i < 0:
            errors.append(f"{name}: no object below it")
            continue
        base_addr, base = bases[i]
        o, value, sec = defined[base]
        offset = addr - base_addr
        # the base ends where the next symbol of its section starts
        end = min([v for _, n, v, s, _ in o.syms if s == sec and v > value] + [o.sec_size[sec - 1]])
        if value + offset >= end:
            errors.append(f"{name}: {base} + 0x{offset:X} is past the end of {base} in {o.path.name}")
            continue
        own = [index for obj, index in undefined[name] if obj is o]
        if own:
            o.changed[own[0]] = (value + offset, sec)
        else:
            o.added.append((name, value + offset, sec))
        report.append(f"{name[1:]} = {base[1:]} + 0x{offset:X}  ({o.path.name})")

    for o in objs:
        if o.added or o.changed:
            o.save()
        else:
            o.restore()
    log.write_text("\n".join(report + [f"ERROR {e}" for e in errors]) + "\n")
    for e in errors:
        print(f"coff_alias: error: {e}", file=sys.stderr)
    if errors:
        sys.exit(1)


if __name__ == "__main__":
    main()
