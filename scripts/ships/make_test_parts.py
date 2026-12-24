"""Small models of X4Kit's own for testing the import of station modules and weapons; plain Python, no Blender. Nothing in
them comes from a game or another model.

    python scripts/ships/make_test_parts.py <out folder>

    lantern.glb   a station module: a tube of eight sides along z with two flanges and a glowing ring, 100 m long
    thorn.glb     a turret in four pieces named like the game's own parts (part_socket, part_rotator, part_gun, part_barrel)
    spike.glb     a weapon in one piece, its front along z
    terrace.glb   a floor to walk on beside the Argon M dock (module_arg_dock_m_01): a ramp of 20 degrees over the dock's
                  railing, a step of 0.35 m down onto a terrace with a wall to walk round, places for four people

glTF's space: right-handed, y up, the front along +z.
"""
import json
import math
import struct
import sys
import zlib
from pathlib import Path


def png(size, pixel):
    rows = b"".join(b"\0" + b"".join(bytes(pixel(x / size, y / size)) for x in range(size)) for y in range(size))

    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))

    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")


def plates(u, v):
    """grey plates with dark lines and an orange band"""
    if min(u * 8 % 1, v * 8 % 1) < 0.06:
        return (70, 72, 80, 255)
    return (235, 120, 30, 255) if 0.45 < v < 0.55 else (178, 182, 190, 255)


class Shape:
    """triangles with flat faces: every face its own corners"""

    def __init__(self):
        self.pos, self.nor, self.uv, self.idx = [], [], [], []

    def quad(self, a, b, c, d):  # counter-clockwise seen from outside
        e1, e2 = [b[i] - a[i] for i in range(3)], [d[i] - a[i] for i in range(3)]
        n = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
        length = math.sqrt(sum(x * x for x in n)) or 1
        base = len(self.pos)
        for p, t in ((a, (0, 1)), (b, (1, 1)), (c, (1, 0)), (d, (0, 0))):
            self.pos.append(p)
            self.nor.append([x / length for x in n])
            self.uv.append(t)
        self.idx += [base, base + 1, base + 2, base, base + 2, base + 3]

    def tube(self, sides, rings, axis="z"):
        """rings: (radius, place along the axis); closed at both ends"""
        def at(r, z, k):
            a = 2 * math.pi * (k + 0.5) / sides
            x, y = r * math.cos(a), r * math.sin(a)
            return [x, y, z] if axis == "z" else [y, z, x]  # (both turns keep the hand)
        for (r0, z0), (r1, z1) in zip(rings, rings[1:]):
            for k in range(sides):
                self.quad(at(r0, z0, k), at(r0, z0, k + 1), at(r1, z1, k + 1), at(r1, z1, k))
        for (r, z), front in ((rings[0], False), (rings[-1], True)):
            for k in range(sides):
                p, q, c = at(r, z, k), at(r, z, k + 1), at(0, z, 0)
                self.quad(*((c, p, q, q) if front else (c, q, p, p)))
        return self

    def box(self, lo, hi):
        x0, y0, z0 = lo
        x1, y1, z1 = hi
        self.quad([x0, y0, z1], [x1, y0, z1], [x1, y1, z1], [x0, y1, z1])
        self.quad([x1, y0, z0], [x0, y0, z0], [x0, y1, z0], [x1, y1, z0])
        self.quad([x1, y0, z1], [x1, y0, z0], [x1, y1, z0], [x1, y1, z1])
        self.quad([x0, y0, z0], [x0, y0, z1], [x0, y1, z1], [x0, y1, z0])
        self.quad([x0, y1, z1], [x1, y1, z1], [x1, y1, z0], [x0, y1, z0])
        self.quad([x0, y0, z0], [x1, y0, z0], [x1, y0, z1], [x0, y0, z1])
        return self


def glb(path, nodes, materials):
    """nodes: (name, place, Shape or None, material)"""
    data, views, accessors, meshes, out = b"", [], [], [], []

    def add(raw, **accessor):
        nonlocal data
        data += b"\0" * (-len(data) % 4)
        views.append({"buffer": 0, "byteOffset": len(data), "byteLength": len(raw)})
        data += raw
        if accessor:
            accessors.append({"bufferView": len(views) - 1, **accessor})
        return len(accessors) - 1 if accessor else len(views) - 1

    for name, place, shape, material in nodes:
        node = {"name": name, "translation": list(place)}
        if shape:
            n = len(shape.pos)
            flat = lambda rows: struct.pack(f"<{n * len(rows[0])}f", *(x for r in rows for x in r))
            lo, hi = ([f(p[i] for p in shape.pos) for i in range(3)] for f in (min, max))
            meshes.append({"name": name, "primitives": [{"attributes": {
                "POSITION": add(flat(shape.pos), componentType=5126, count=n, type="VEC3", min=lo, max=hi),
                "NORMAL": add(flat(shape.nor), componentType=5126, count=n, type="VEC3"),
                "TEXCOORD_0": add(flat(shape.uv), componentType=5126, count=n, type="VEC2")},
                "indices": add(struct.pack(f"<{len(shape.idx)}I", *shape.idx), componentType=5125, count=len(shape.idx), type="SCALAR"),
                "material": material}]})
            node["mesh"] = len(meshes) - 1
        out.append(node)
    picture = add(png(128, plates))
    doc = {"asset": {"version": "2.0", "generator": "X4Kit make_test_parts.py"}, "scene": 0, "scenes": [{"nodes": list(range(len(out)))}],
           "nodes": out, "meshes": meshes, "materials": materials, "textures": [{"source": 0}], "images": [{"name": "plates", "bufferView": picture, "mimeType": "image/png"}],
           "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(data)}]}
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    data += b"\0" * (-len(data) % 4)
    Path(path).write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(text) + len(data)) + struct.pack("<I4s", len(text), b"JSON") + text +
                           struct.pack("<I4s", len(data), b"BIN\0") + data)
    print(path, sum(len(s.idx) // 3 for _, _, s, _ in nodes if s), "triangles")


HULL = {"name": "hull", "pbrMetallicRoughness": {"baseColorTexture": {"index": 0}, "metallicFactor": 0.3, "roughnessFactor": 0.6}}
GLOW = {"name": "glow", "pbrMetallicRoughness": {"baseColorFactor": [0.1, 0.3, 0.5, 1], "metallicFactor": 0, "roughnessFactor": 0.4}, "emissiveFactor": [0.2, 0.7, 1]}


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    body = Shape().tube(8, [(14, -50), (14, -46), (9, -44), (9, -12), (16, -6), (16, 6), (9, 12), (9, 44), (14, 46), (14, 50)])
    ring = Shape().tube(24, [(16.2, -1.5), (17.5, -1), (17.5, 1), (16.2, 1.5)])
    glb(out / "lantern.glb", [("body", (0, 0, 0), body, 0), ("ring", (0, 0, 0), ring, 1)], [HULL, GLOW])

    socket = Shape().tube(16, [(3.0, 0), (3.0, 0.6), (2.4, 1.0)], "y")
    rotator = Shape().box([-1.6, 0, -1.6], [1.6, 0.5, 1.6]).box([-1.6, 0.5, -0.8], [-1.0, 2.2, 0.8]).box([1.0, 0.5, -0.8], [1.6, 2.2, 0.8])
    gun = Shape().box([-0.95, -0.7, -1.5], [0.95, 0.7, 1.5])
    barrels = Shape().tube(10, [(0.22, 0), (0.22, 3.4), (0.3, 3.4), (0.3, 3.9)])
    left = Shape()
    for i, p in enumerate(barrels.pos):  # two barrels, one shape
        left.pos.append([p[0] - 0.5, p[1], p[2]])
        left.nor.append(barrels.nor[i])
        left.uv.append(barrels.uv[i])
    count = len(left.pos)
    left.pos += [[p[0] + 1.0, p[1], p[2]] for p in left.pos[:count]]
    left.nor, left.uv = left.nor * 2, left.uv * 2
    left.idx = barrels.idx + [i + count for i in barrels.idx]
    glb(out / "thorn.glb", [("part_socket", (0, 0, 0), socket, 0), ("part_rotator", (0, 1.0, 0), rotator, 0), ("part_gun", (0, 2.8, 0), gun, 0),
                            ("part_barrel", (0, 2.8, 1.5), left, 1)], [HULL, GLOW])

    spike = Shape().box([-0.8, -0.8, 0], [0.8, 0.8, 5]).tube(12, [(0.7, 5), (0.35, 7), (0.35, 12), (0.5, 12), (0.5, 13)])
    glb(out / "spike.glb", [("spike", (0, 0, 0), spike, 0)], [HULL])

    # in the dock's own space, metres; the game's right is the file's left. The dock's floor lies at 59.98 along its rail,
    # whose top is at 63.0, x 61.9 to 62.6
    ramp = Shape()
    low, top, inner, rail, z0, z1 = 59.98, 63.1, -58.6, -61.8, -9.0, -0.43
    ramp.quad([rail, low, z0], [rail, top, z1], [inner, top, z1], [inner, low, z0])
    ramp.quad([inner, low, z0], [inner, top, z1], [inner, low, z1], [inner, low, z1])
    ramp.quad([rail, low, z0], [rail, low, z1], [rail, top, z1], [rail, top, z1])
    ramp.box([rail, low, z1], [inner, top, 5]).box([-64, 62.4, z1], [rail, top, 5])
    deck = Shape().box([-84, 62.25, -12], [-64, 62.75, 12])
    wall = Shape().box([-76.2, 62.75, -11.7], [-75.8, 65.25, 4])
    rails = Shape().box([-84, 62.75, -12], [-83.7, 63.85, 12]).box([-83.7, 62.75, -12], [-64, 63.85, -11.7]).box([-83.7, 62.75, 11.7], [-64, 63.85, 12])
    rails.box([-64.3, 62.75, -11.7], [-64, 63.85, z1]).box([-64.3, 62.75, 5], [-64, 63.85, 11.7])
    rails.box([-64, top, z1 - 0.2], [rail, 64.2, z1]).box([-64, top, 5], [inner, 64.2, 5.2]).box([inner - 0.2, top, z1], [inner, 64.2, 5])
    people = [(f"npc_stand_{i + 1}", place, None, 0) for i, place in enumerate([(-68, 62.75, -6), (-70, 62.75, 8), (-72, 62.75, -2), (-80, 62.75, -4)])]
    glb(out / "terrace.glb", [("floor_ramp", (0, 0, 0), ramp, 0), ("floor_deck", (0, 0, 0), deck, 0), ("floor_wall", (0, 0, 0), wall, 1), ("floor_rails", (0, 0, 0), rails, 1)] + people,
        [HULL, GLOW])


if __name__ == "__main__":
    main()
