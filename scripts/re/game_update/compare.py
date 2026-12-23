"""What a game update changes for X4Kit: two installs side by side, read only.

    python scripts/re/game_update/compare.py <old X4 folder> <new X4 folder> <x4kit-cli.exe> <out folder>

1. files: added, gone and changed, by the MD5 the catalogs hold (no body is read)
2. schemas: elements and attributes that came or went (*.xsd: what forms, missions and scripts stand on)
3. checks: X4Kit's own read-only sweeps over both; what is good in the old one and not in the new is the work to do
"""
import collections
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

DLCS = "ego_dlc_boron,ego_dlc_mini_01,ego_dlc_pirate,ego_dlc_split,ego_dlc_terran,ego_dlc_timelines,ego_dlc_ventures"
CHECKS = [["verify", "--roundtrip"], ["macro", "--check", "--deep"], ["mission", "--check"], ["mission", "--schema"], ["script", "--check"], ["entity", "--coverage"],
          ["mesh", "--check"], ["motion", "check"], ["character", "--check"], ["icon", "--check"], ["texture", "--check"], ["voice", "--check"]]


def files(game: Path):
    """virtual path -> (md5, size); a later catalog wins, a DLC's files stand under extensions/<id>/"""
    out = {}
    places = [(game, "", re.compile(r"\d\d\.cat"))]
    for ext in sorted((game / "extensions").glob("ego_dlc_*")):
        places.append((ext, f"extensions/{ext.name}/", re.compile(r"(ext|subst)_\d\d\.cat")))
    for folder, prefix, name in places:
        for cat in sorted(c for c in folder.glob("*.cat") if name.fullmatch(c.name)):
            for line in cat.read_text(encoding="utf-8", errors="replace").splitlines():
                path, size, _, md5 = line.rsplit(" ", 3)
                out[prefix + path.lower()] = (md5, int(size))
    return out


def names(folder: Path):
    """schema file -> its elements, attributes and enumeration values"""
    out = {}
    for f in folder.rglob("*.xsd"):
        text = f.read_text(encoding="utf-8", errors="replace")
        out[f.relative_to(folder).as_posix()] = {f"{kind} {name}" for kind, name in re.findall(r'<xs:(element|attribute|enumeration)\b[^>]*?\b(?:name|value)="([^"]+)"', text)}
    return out


def main():
    old, new, cli, out = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3], Path(sys.argv[4])
    out.mkdir(parents=True, exist_ok=True)
    version = [(g / "version.dat").read_text().strip() for g in (old, new)]
    print(f"{version[0]} -> {version[1]}")

    a, b = files(old), files(new)
    lists = {"added": sorted(b.keys() - a.keys()), "gone": sorted(a.keys() - b.keys()), "changed": sorted(p for p in a.keys() & b.keys() if a[p][0] != b[p][0])}
    for name, paths in lists.items():
        (out / f"{name}.txt").write_text("\n".join(paths) + "\n", encoding="utf-8")
        kinds = collections.Counter(p.rsplit(".", 1)[-1] for p in paths)
        print(f"{name}: {len(paths)} files ({', '.join(f'{n} {k}' for k, n in kinds.most_common(8))})")

    def run(game, *args):
        r = subprocess.run([cli, *args, "--game", str(game), "--ext", DLCS], capture_output=True, text=True, encoding="utf-8", errors="replace")
        return r.returncode, r.stdout + r.stderr

    with tempfile.TemporaryDirectory() as t:
        where = [Path(t) / "old", Path(t) / "new"]
        for game, to in zip((old, new), where):
            run(game, "extract", ".xsd", str(to))
        s, u = (names(w) for w in where)
    lines = []
    for f in sorted(s.keys() | u.keys()):
        came, went = u.get(f, set()) - s.get(f, set()), s.get(f, set()) - u.get(f, set())
        lines += [f"+ {f}: {x}" for x in sorted(came)] + [f"- {f}: {x}" for x in sorted(went)]
    (out / "schemas.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"schemas: {len(s)} -> {len(u)} files, {sum(x[0] == '+' for x in lines)} names came, {sum(x[0] == '-' for x in lines)} went")

    def check(job):
        side, game, args = job
        code, text = run(game, *args)
        (out / f"{side}_{'_'.join(args).replace('-', '')}.txt").write_text(text, encoding="utf-8")
        return code, (text.strip().splitlines() or [""])[-1][:110]

    same = version[0] == version[1]
    jobs = [(side, game, c) for c in CHECKS for side, game in (("old", old), ("new", new)) if not (same and side == "new")]
    with ThreadPoolExecutor(3) as pool:  # (each is itself parallel or heavy on the disk)
        results = dict(zip(((j[0], " ".join(j[2])) for j in jobs), pool.map(check, jobs)))
    for c in CHECKS:
        for side in ("old", "new"):
            if (r := results.get((side, " ".join(c)))):
                print(f"{'ok ' if r[0] == 0 else 'BAD'} {side} {' '.join(c)}: {r[1]}")


if __name__ == "__main__":
    main()
