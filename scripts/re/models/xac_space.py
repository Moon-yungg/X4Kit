"""Which way is an actor's space, and what do its tangents and node boxes mean? The measurements behind docs/formats/xac.md
("Space", "Tangents", "Node boxes").

Usage: python xac_space.py <file.xac> [more.xac ...]   (needs numpy)
"""
import struct
import sys

import numpy as np


def rotation(q):
    x, y, z, w = q
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def load(path):
    d = open(path, "rb").read()
    u = lambda p: struct.unpack_from("<I", d, p)[0]
    nodes, meshes, skins, at = [], {}, [], 8
    while at < len(d):
        kind, length, _ = struct.unpack_from("<iIi", d, at)
        b = at + 12
        at = b + length
        if kind == 3:  # the layers lie outside the length
            at = b + 88 + u(b + 84)
            for _ in range(d[b + 83]):
                at += 32 + u(at + 28)
        elif kind == 11:
            p = b + 8
            for _ in range(u(b)):
                f = struct.unpack_from("<17f", d, p)
                m = np.eye(4)
                m[:3, :3] = rotation(f[:4]) * np.array(f[11:14])
                m[:3, 3] = f[8:11]
                parent = struct.unpack_from("<i", d, p + 76)[0]
                n = u(p + 156)
                nodes.append((d[p + 160:p + 160 + n].decode("latin-1"), parent if parent >= 0 else None,
                              m if parent < 0 else nodes[parent][2] @ m, np.array(struct.unpack_from("<16f", d, p + 88)).reshape(4, 4)))
                p += 160 + n
        elif kind == 1:
            node, ranges, verts, _, subs, layers = struct.unpack_from("<6I", d, b)
            p, a, tris, first = b + 28, {}, [], 0
            for _ in range(layers):
                t, size = struct.unpack_from("<2I", d, p)
                if t in (0, 1, 2, 3, 5):
                    a.setdefault(t, np.frombuffer(d, "<u4" if t == 5 else "<f4", verts * size // 4, p + 12).reshape(verts, -1))
                p += 12 + size * verts
            for _ in range(subs):
                ni, nv, _, nb = struct.unpack_from("<4I", d, p)
                tris.append(np.frombuffer(d, "<u4", ni, p + 16).reshape(-1, 3) + first)
                p += 16 + 4 * (ni + nb)
                first += nv
            meshes[node] = (ranges, a, np.concatenate(tris))
        elif kind == 2:
            node, _, count = struct.unpack_from("<3I", d, b)
            table = np.frombuffer(d, np.dtype([("w", "<f4"), ("b", "<u2"), ("p", "<u2")]), count, b + 16)
            skins.append((node, table, np.frombuffer(d, "<u4", meshes[node][0] * 2, b + 16 + 8 * count).reshape(-1, 2)))
    return nodes, meshes, skins


def main():
    for path in sys.argv[1:]:
        nodes, meshes, skins = load(path)
        print(path)
        for name, _, g, _ in nodes:
            if name in ("Bip01 L Hand", "Bip01 L Foot", "Bip01 L Toe0"):
                print(f"  {name:<14} at {g[:3, 3].round(1)}")
        for node, (_, a, f) in meshes.items():
            p, n, t, uv = a[0], a[1], a[2], a[3]
            e1, e2 = p[f[:, 1]] - p[f[:, 0]], p[f[:, 2]] - p[f[:, 0]]
            d1, d2 = uv[f[:, 1]] - uv[f[:, 0]], uv[f[:, 2]] - uv[f[:, 0]]
            det = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]
            ok = (abs(det) > 1e-12) & (np.ptp(t[f][:, :, 3], axis=1) == 0)
            unit = lambda x: x / np.maximum(np.linalg.norm(x, axis=1), 1e-9)[:, None]
            s = np.sign(det)[:, None]
            du, dv = unit((e1 * d2[:, 1:2] - e2 * d1[:, 1:2]) * s), unit((e2 * d1[:, :1] - e1 * d2[:, :1]) * s)
            normal, tangent = unit(n[f].mean(1)), unit(t[f][:, :, :3].mean(1))
            dot = lambda x, y: (x * y).sum(1)
            print(f"  {nodes[node][0]}: corner order around the normal {np.mean(dot(np.cross(e1, e2), normal) > 0):.3f}, "
                  f"T.dP/du {dot(tangent, du)[ok].mean():.3f}, w*(N x T).dP/dv {(dot(np.cross(normal, tangent), dv) * t[f][:, 0, 3])[ok].mean():.3f}, "
                  f"dP/du x dP/dv along N {np.mean(dot(np.cross(du, dv), normal)[ok] > 0):.3f}")
        worst, boxes = 0, 0
        points = {}
        for node, table, ranges in skins:
            _, a, _ = meshes[node]
            for v, r in enumerate(a[5].ravel()):
                for k in range(ranges[r, 0], ranges[r, 0] + ranges[r, 1]):
                    if table["w"][k] > 0:
                        points.setdefault(int(table["b"][k]), []).append(a[0][v])
        for bone, pts in points.items():
            _, _, g, box = nodes[bone]
            if box[0, 3] < -1e30:
                continue
            local = (np.linalg.inv(g) @ np.c_[pts, np.ones(len(pts))].T).T[:, :3]
            reach = abs((local - box[3, :3]) @ box[:3, :3].T).max(0)
            worst, boxes = max(worst, abs(reach - box[:3, 3]).max()), boxes + 1
        print(f"  {boxes} node boxes; largest difference between a box and its bone's vertices: {worst:.4f}")


if __name__ == "__main__":
    main()
