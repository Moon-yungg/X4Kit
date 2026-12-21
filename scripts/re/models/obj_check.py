"""Sanity check of an OBJ written by x4kit-cli: counts, bounds, references in range, and whether the faces wind
counter-clockwise around the normals stored with them (vn), as OBJ expects. A mirrored export shows up as most faces
disagreeing. Standard library only.

Usage: python -I obj_check.py <file.obj>
"""
import math
import sys


def main():
    v, vn, vt, faces, objects, mtls = [], [], [], [], 0, set()
    for line in open(sys.argv[1], encoding="utf-8"):
        k, _, rest = line.partition(" ")
        if k == "v":
            v.append(tuple(map(float, rest.split())))
        elif k == "vn":
            vn.append(tuple(map(float, rest.split())))
        elif k == "vt":
            vt.append(tuple(map(float, rest.split())))
        elif k == "f":
            faces.append([tuple(int(x) if x else 0 for x in c.split("/")) + (0, 0) for c in rest.split()])
        elif k == "o":
            objects += 1
        elif k == "usemtl":
            mtls.add(rest.strip())
    bad = sum(1 for f in faces for c in f if not (1 <= c[0] <= len(v)) or (c[1] and c[1] > len(vt))
              or (c[2] and c[2] > len(vn)))
    agree = disagree = 0
    for f in faces:
        if len(f) != 3 or not f[0][2]:
            continue
        a, b, c = (v[x[0] - 1] for x in f)
        e1 = [b[i] - a[i] for i in range(3)]
        e2 = [c[i] - a[i] for i in range(3)]
        n = (e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0])
        s = [sum(vn[x[2] - 1][i] for x in f) for i in range(3)]
        d = sum(n[i] * s[i] for i in range(3))
        if d > 0:
            agree += 1
        elif d < 0:
            disagree += 1
    lo = [min(p[i] for p in v) for i in range(3)] if v else [0] * 3
    hi = [max(p[i] for p in v) for i in range(3)] if v else [0] * 3
    nan = sum(1 for p in v if any(math.isnan(x) or math.isinf(x) for x in p))
    print(f"objects {objects}, vertices {len(v)}, normals {len(vn)}, uvs {len(vt)}, faces {len(faces)}, "
          f"materials {len(mtls)}")
    print(f"bounds min {tuple(round(x, 3) for x in lo)} max {tuple(round(x, 3) for x in hi)} "
          f"size {tuple(round(hi[i] - lo[i], 3) for i in range(3))}")
    print(f"bad references {bad}, non-finite vertices {nan}")
    if agree + disagree:
        print(f"winding vs normals: {agree} counter-clockwise ({100 * agree / (agree + disagree):.1f} %), "
              f"{disagree} clockwise")
    return 1 if bad or nan else 0


sys.exit(main())
