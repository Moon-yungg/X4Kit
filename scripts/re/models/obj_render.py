"""Render an OBJ (as x4kit-cli writes it) to a PNG with three orthographic views (top, side, front), flat shaded,
painter's algorithm. A sanity check for exports without a 3D viewer: are parts where they belong, is the model
mirrored, do faces point outwards (back faces are drawn red).

Usage: python obj_render.py <in.obj> <out.png> [--size 600]   (needs numpy and Pillow)
"""
import sys

import numpy as np
from PIL import Image, ImageDraw


def load(path):
    v, faces = [], []
    for line in open(path, encoding="utf-8"):
        if line.startswith("v "):
            v.append([float(x) for x in line.split()[1:4]])
        elif line.startswith("f "):
            faces.append([int(t.split("/")[0]) - 1 for t in line.split()[1:4]])
    return np.array(v, dtype=np.float64), np.array(faces, dtype=np.int64)


def view(v, f, axes, flip, size, light):
    # axes: (right, up, toward viewer) as signed axis indices of the right-handed OBJ space
    r, u, d = (np.sign(a) * v[:, abs(a) - 1] for a in axes)
    lo = np.array([r.min(), u.min()])
    span = max(r.max() - r.min(), u.max() - u.min()) or 1
    px = (r - lo[0]) / span * (size - 20) + 10
    py = size - 10 - (u - lo[1]) / span * (size - 20)
    img = Image.new("RGB", (size, size), (30, 30, 34))
    draw = ImageDraw.Draw(img)
    p = np.stack([r, u, d], axis=1)
    a, b, c = p[f[:, 0]], p[f[:, 1]], p[f[:, 2]]
    n = np.cross(b - a, c - a)
    ln = np.linalg.norm(n, axis=1)
    ln[ln == 0] = 1
    n /= ln[:, None]
    depth = (a[:, 2] + b[:, 2] + c[:, 2]) / 3
    for t in np.argsort(depth):
        shade = n[t] @ light
        if n[t][2] >= 0:  # faces the viewer (counter-clockwise on screen)
            col = tuple(int(60 + 170 * max(0.0, shade)) for _ in range(3))
        else:
            col = (150, 40, 40)
        i0, i1, i2 = f[t]
        draw.polygon([(px[i0], py[i0]), (px[i1], py[i1]), (px[i2], py[i2])], fill=col)
    return img


def main():
    v, f = load(sys.argv[1])
    size = int(sys.argv[sys.argv.index("--size") + 1]) if "--size" in sys.argv else 600
    light = np.array([0.3, 0.5, 0.8])
    light /= np.linalg.norm(light)
    # OBJ: x right, y up, z toward the viewer; X4 ships face +z in the game = -z here
    views = [view(v, f, (1, -3, 2), False, size, light),   # top: looking down -y, nose up the image
             view(v, f, (-3, 2, 1), False, size, light),   # side: from +x, nose to the right
             view(v, f, (-1, 2, -3), False, size, light)]  # front: looking at the nose
    out = Image.new("RGB", (size * 3, size))
    for i, im in enumerate(views):
        out.paste(im, (i * size, 0))
    out.save(sys.argv[2])
    print(f"{len(v)} vertices, {len(f)} faces -> {sys.argv[2]}")


main()
