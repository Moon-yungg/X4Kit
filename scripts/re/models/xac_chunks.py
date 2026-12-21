"""List the chunks of an EMotionFX .xac file (type, version, length, offset). Research aid for docs/formats/xac.md.
Usage: python -I xac_chunks.py <file.xac>"""
import struct
import sys

NAMES = {1: "mesh", 2: "skin", 3: "material", 7: "metadata", 11: "nodes", 12: "morphs", 13: "material totals"}
d = open(sys.argv[1], "rb").read()
print(d[:4], "version", d[4], d[5], "big-endian", d[6], "mul-order", d[7], "size", len(d))
o = 8
while o + 12 <= len(d):
    t, n, v = struct.unpack_from("<iii", d, o)
    print(f"  @{o:8d} type {t:3d} {NAMES.get(t, '?'):16s} v{v} length {n}")
    o += 12 + n
print("end", o, "of", len(d))
