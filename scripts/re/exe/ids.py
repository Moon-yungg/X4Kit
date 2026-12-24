"""What xe.py does not show: the XML names behind the numbers a reader compares, and who uses a field.

python ids.py name <attribute>...   the functions that hand over all these attributes' numbers (the readers of an element)
python ids.py read <rva>            a function's disassembly with the attribute behind each number set as an argument
python ids.py field <hex>...        the functions that use all these displacements (fields of one struct)

The attribute table is found by some of its own names, so it needs no address. Elements have tables of their own: a name
shown for one of their numbers is wrong.
"""
import contextlib
import io
import re
import struct
import sys

import numpy as np
import xe

PROBE, INDEX = b"overheat", {0x1C3: "overheat", 0x87: "coolrate", 0x21E: "reenable"}  # 9.00


def pointers(name):
    for m in re.finditer(b"\0" + re.escape(name) + b"\0", xe.D):
        rva = xe.rva(m.start() + 1)
        if rva is None:
            continue
        want, at = struct.pack("<Q", xe.B + rva), -1
        while (at := xe.D.find(want, at + 1)) >= 0:
            if (r := xe.rva(at)) is not None:
                yield r


def table():
    at = next(i for i, n in INDEX.items() if n == PROBE.decode())
    for p in pointers(PROBE):
        names = {}
        for i in range(1100):
            o = xe.off(p + (i - at) * 16)
            if o is None:
                continue
            rva = struct.unpack_from("<Q", xe.D, o)[0] - xe.B
            s = xe.off(rva) if 0 < rva < 0x8000000 else None
            text = xe.D[s:s + 50].split(b"\0")[0] if s is not None else b""
            if text and text.isascii():
                names[i] = text.decode()
        if all(names.get(i) == n for i, n in INDEX.items()):
            return names
    raise SystemExit("attribute table not found: another build? set INDEX")


def users(names):
    ids, found = {n: i for i, n in table().items()}, None
    for n in names:
        if n not in ids:
            raise SystemExit(f"{n}: not in the table")
        here = set()
        for op in (b"\xba", b"\x41\xb8", b"\x41\xb9"):  # mov edx / r8d / r9d, id
            for m in re.finditer(re.escape(op + struct.pack("<I", ids[n])), xe.D[:xe.T[2] + xe.T[3]]):
                if (f := xe.func(xe.rva(m.start()) or 0)):
                    here.add(f)
        found = here if found is None else found & here
    return found


def fields(offsets):
    t, found = xe.table(), None
    base = np.arange(len(t), dtype=np.int64) + xe.T[0] + 4
    for off in offsets:
        here = {xe.func(int(p) + xe.T[0]) for p in np.nonzero((t - base) == off)[0]}
        found = here if found is None else found & here
    return {f for f in found if f}


if __name__ == "__main__":
    if len(sys.argv) < 3 or sys.argv[1] not in ("name", "read", "field"):
        raise SystemExit(__doc__)
    what, args = sys.argv[1], sys.argv[2:]
    if what == "read":
        names, out = table(), io.StringIO()
        with contextlib.redirect_stdout(out):
            xe.dis(int(args[0], 16))
        for line in out.getvalue().splitlines():
            m = re.search(r" mov (?:edx|r8d|r9d), 0x([0-9a-f]+)$", line)
            print(line + (f"  [{names.get(int(m[1], 16), '?')}]" if m else ""))
    else:
        found = users(args) if what == "name" else fields([int(a, 16) for a in args])
        print(" ".join(f"{f:x}" for f in sorted(found)))
