"""Dump an X4 .xmf file: header, buffer descriptors, vertex elements, materials; optionally decode a few vertices.

Research aid for docs/formats/xmf.md. Usage: python -I xmf_dump.py <file.xmf> [--verts N] [--normals]
--normals prints how unit-length the NORMAL element is under the candidate decodings (byte/127.5-1 vs byte/255*2-1
signed, per channel order), to pick the right one from data.
"""
import math
import struct
import sys
import zlib

DECLTYPE = {0: "FLOAT1", 1: "FLOAT2", 2: "FLOAT3", 3: "FLOAT4", 4: "D3DCOLOR", 5: "UBYTE4", 6: "SHORT2", 7: "SHORT4",
            8: "UBYTE4N", 9: "SHORT2N", 10: "SHORT4N", 11: "USHORT2N", 12: "USHORT4N", 13: "UDEC3", 14: "DEC3N",
            15: "FLOAT16_2", 16: "FLOAT16_4"}
USAGE = {0: "POSITION", 1: "BLENDWEIGHT", 2: "BLENDINDICES", 3: "NORMAL", 4: "PSIZE", 5: "TEXCOORD", 6: "TANGENT",
         7: "BINORMAL", 8: "TESSFACTOR", 9: "POSITIONT", 10: "COLOR"}
SIZE = {0: 4, 1: 8, 2: 12, 3: 16, 4: 4, 5: 4, 6: 4, 7: 8, 8: 4, 9: 4, 10: 8, 11: 4, 12: 8, 13: 4, 14: 4, 15: 4, 16: 8}


def main():
    path = sys.argv[1]
    data = open(path, "rb").read()
    (magic, ver, be, desc_off, _r, nbuf, desc_size, nmat, mat_size, cull, rh, nvert, nidx, prim, opt) = struct.unpack_from(
        "<4sBBBBBBBBBBIIII", data, 0)
    bbox = struct.unpack_from("<6f", data, 0x1E)
    print(f"{magic} v{ver} be={be} descoff={desc_off} buffers={nbuf}x{desc_size} materials={nmat}x{mat_size} "
          f"cull={cull} rh={rh} verts={nvert} indices={nidx} prim={prim} opt={opt} bbox={bbox}")
    descs = []
    for i in range(nbuf):
        o = desc_off + i * desc_size
        f = struct.unpack_from("<10I", data, o)
        rsv = data[o + 0x28:o + 0x38].hex()
        nel = struct.unpack_from("<I", data, o + 0x38)[0]
        els = []
        for e in range(min(nel, 16)):
            t, u, ui = struct.unpack_from("<IBB", data, o + 0x3C + e * 8)
            els.append((t, u, ui))
        descs.append((f, els))
        print(f" buf{i}: type={f[0]} usage={f[1]} off={f[2]} compressed={f[3]} f10={f[4]} format={f[5]} csize={f[6]} "
              f"items={f[7]} itemsize={f[8]} sections={f[9]} rsv={rsv} elements=" +
              ", ".join(f"{DECLTYPE.get(t, t)}:{USAGE.get(u, u)}{ui}" for t, u, ui in els))
    mo = desc_off + nbuf * desc_size
    for i in range(nmat):
        first, count = struct.unpack_from("<II", data, mo + i * mat_size)
        name = data[mo + i * mat_size + 8:mo + (i + 1) * mat_size].split(b"\0")[0].decode("latin-1")
        print(f" mat{i}: first={first} count={count} {name}")
    base = mo + nmat * mat_size
    print(f" data starts at {base}, file {len(data)}")
    bufs = []
    for f, els in descs:
        raw = data[base + f[2]:base + f[2] + (f[6] if f[3] else f[7] * f[8])]
        if f[3]:
            raw = zlib.decompress(raw)
        print(f"  buffer bytes {len(raw)} expected {f[7] * f[8]}")
        bufs.append((f, els, raw))
    nverts = int(sys.argv[sys.argv.index("--verts") + 1]) if "--verts" in sys.argv else 0
    for f, els, raw in bufs:
        if not els:
            continue
        for v in range(min(nverts, f[7])):
            off, parts = v * f[8], []
            for t, u, ui in els:
                b = raw[off:off + SIZE[t]]
                if t in (0, 1, 2, 3):
                    parts.append(f"{USAGE.get(u)}={struct.unpack('<%df' % (SIZE[t] // 4), b)}")
                elif t == 15 or t == 16:
                    parts.append(f"{USAGE.get(u)}={struct.unpack('<%de' % (SIZE[t] // 2), b)}")
                else:
                    parts.append(f"{USAGE.get(u)}={b.hex()}")
                off += SIZE[t]
            print("   ", " ".join(parts))
    if "--normals" in sys.argv:
        for f, els, raw in bufs:
            off = 0
            for t, u, ui in els:
                if u == 3 and t == 4:
                    for name, fn in (("b/127.5-1", lambda b: b / 127.5 - 1), ("(b-128)/127", lambda b: (b - 128) / 127)):
                        err = 0
                        for v in range(f[7]):
                            b = raw[v * f[8] + off:v * f[8] + off + 4]
                            x, y, z = fn(b[0]), fn(b[1]), fn(b[2])
                            err += abs(math.sqrt(x * x + y * y + z * z) - 1)
                        print(f"   normal {name}: mean | |n|-1 | = {err / max(1, f[7]):.4f}; w bytes sample "
                              f"{sorted(set(raw[v * f[8] + off + 3] for v in range(min(f[7], 2000))))[:8]}")
                off += SIZE[t]


main()
