#!/usr/bin/env python3
"""
Check, with MSVC, that the decomp's structs keep their PS1 layout.

Struct members in the decomp carry their PS1 offset in a comment
("/* 0x5C */ s16 f5C;"). MSVC lays some structs out differently from the
PS1 compiler (a u32 bit-field after narrower members starts a new word),
and then code that indexes or copies them disagrees with the data. For
every source file of an overlay this compiles the file once more with an
offsetof() check appended for each commented member of the structs that
file can see, and reports each member whose offset differs.

usage: check_layouts.py <decomp dir> <overlay> [<cl.exe options>...]
Run where cl.exe is on the PATH (a Visual Studio x86 prompt).
"""
import os
import re
import subprocess
import sys
import tempfile

COMMENT = re.compile(r"/\*\s*(0x[0-9A-Fa-f]+)\s*\*/\s*(.*)")


def structs_in(path):
    """(typedef name, [(member, offset, line)]) for each typedef'd struct."""
    text = open(path, encoding="latin-1").read()
    out = []
    for m in re.finditer(r"typedef\s+struct\s*\w*\s*\{", text):
        depth, i = 0, m.end() - 1
        while True:
            c = text[i]
            if c == "{":
                depth += 1
            elif c == "}":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        tail = re.match(r"\s*(\w+)\s*;", text[i + 1:])
        if not tail:
            continue
        name = tail.group(1)
        members = []
        depth = 0
        start_line = text.count("\n", 0, m.end()) + 1
        for k, line in enumerate(text[m.end():i].split("\n")):
            if depth == 0:
                cm = COMMENT.search(line)
                if cm and ":" not in cm.group(2).split("/*")[0] and "{" not in line:
                    decl = cm.group(2).split("/*")[0].split(";")[0]
                    # with several declarators the comment gives the first one's offset
                    fm = re.search(r"(\w+)\s*(\[[^\]]*\])*\s*$", decl.split(",")[0].strip())
                    if fm and not decl.strip().startswith("}"):
                        members.append((fm.group(1), int(cm.group(1), 16), start_line + k))
            depth += line.count("{") - line.count("}")
        size = re.match(r"\s*\w+\s*;\s*/\*\s*size\s*(0x[0-9A-Fa-f]+)", text[i + 1:])
        if size:
            members.append(("sizeof", int(size.group(1), 16), text.count("\n", 0, i) + 1))
        if members:
            out.append((name, members))
    return out


def local_headers(path, seen=None):
    seen = seen if seen is not None else set()
    d = os.path.dirname(path)
    for inc in re.findall(r'#include\s+"([^"]+)"', open(path, encoding="latin-1").read()):
        h = os.path.normpath(os.path.join(d, inc))
        if os.path.exists(h) and h not in seen:
            seen.add(h)
            local_headers(h, seen)
    return seen


def main():
    decomp, overlay, opts = sys.argv[1], sys.argv[2], sys.argv[3:]
    src = os.path.join(decomp, "src", overlay)
    bad = 0
    tmp = tempfile.mkdtemp()
    for f in sorted(os.listdir(src)):
        if not f.endswith(".c"):
            continue
        path = os.path.join(src, f)
        files = [path] + sorted(local_headers(path))
        checks, where, done = [], {}, set()
        for p in files:
            for name, members in structs_in(p):
                if name in done:
                    continue
                done.add(name)
                for mem, off, line in members:
                    checks.append((name, mem, off, f"{os.path.relpath(p, decomp)}:{line}"))
        if not checks:
            continue
        unit = os.path.join(tmp, f)
        with open(unit, "w") as u:
            u.write(f'#include "{path}"\n#include <stddef.h>\n')
            first = 3
            for n, (name, mem, off, loc) in enumerate(checks):
                what = f"sizeof({name})" if mem == "sizeof" else f"offsetof({name}, {mem})"
                u.write(f"typedef char layout_check_{n}[{what} == 0x{off:X} ? 1 : -1];\n")
                where[first + n] = (name, mem, off, loc)
        r = subprocess.run(["cl", "/nologo", "/c", "/Fo" + os.path.join(tmp, "x.obj"), *opts, unit],
                           capture_output=True, text=True, cwd=src)
        unchecked = set()
        for line in r.stdout.splitlines():
            m = re.match(r"(.*)\((\d+)\)[^:]*: error (C\d+)", line)
            if not m or not m.group(1).startswith(tmp) or int(m.group(2)) not in where:
                continue
            name, mem, off, loc = where[int(m.group(2))]
            if m.group(3) == "C2118":  # negative subscript: the offset differs
                print(f"{loc}: {name}.{mem} is not at 0x{off:X}")
                bad += 1
            else:
                unchecked.add(f"{name}.{mem}")
        if unchecked:
            print(f"{f}: not checked (does not compile there): {', '.join(sorted(unchecked)[:8])}"
                  f"{' ...' if len(unchecked) > 8 else ''}")
    print(f"{bad} member(s) out of place")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
