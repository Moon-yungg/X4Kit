"""Releases X4Kit: builds, tests, packs and publishes the version in CMakeLists.txt (docs/RELEASING.md).

    python scripts/deploy.py --dry-run     everything but the publishing: build/deploy/vX.Y.Z/
    python scripts/deploy.py               also publishes it in Moon-yungg/X4Kit-Releases
      [--no-verify]                        without checking the installed game
    python scripts/deploy.py --nexus       the package for Nexus Mods, which takes no program that updates itself:
                                           build/deploy/nexus/X4Kit-X.Y.Z.zip, to be uploaded by hand

After CDKit's scripts/deploy.py. A release has a folder of its own for the build, so the X4Kit one works with stays.
"""
import argparse
import datetime
import hashlib
import json
import re
import shutil
import subprocess
import sys
import time
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
REPO = "Moon-yungg/X4Kit-Releases"
PAGE = f"https://github.com/{REPO}/releases"
VCVARS = r"C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
BUILD = ROOT / "build" / "deploy" / "build"
PROGRAMS = ["X4Kit.exe", "x4kit-cli.exe"]  # and web/: nothing else of bin/ belongs to a release
DLCS = "ego_dlc_boron,ego_dlc_mini_01,ego_dlc_pirate,ego_dlc_split,ego_dlc_terran,ego_dlc_timelines,ego_dlc_ventures"


def out_of(*cmd, ok=(0,)):
    r = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, encoding="utf-8")
    if r.returncode not in ok:
        sys.exit(f"{' '.join(map(str, cmd))} failed:\n{r.stdout[-2000:]}{r.stderr[-2000:]}")
    return r.stdout.strip() if r.returncode == 0 else ""


def step(text):
    print(f"\n== {text}", flush=True)


def releases():
    """every release, drafts too, newest first. No answer ends the script: it must not pass for 'none yet'"""
    return [r for page in json.loads(out_of("gh", "api", "--paginate", "--slurp", f"repos/{REPO}/releases?per_page=100")) for r in page]


def release_of(tag):
    return next((r for r in releases() if r["tag_name"] == tag), None)


def sha256(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def is_up(release, path):
    """whether GitHub has exactly this file (its own SHA-256 of it; without one the file goes up again)"""
    return any(a["name"] == path.name and a["state"] == "uploaded" and a.get("digest") == f"sha256:{sha256(path)}" for a in release["assets"])


def number_of_next(there):
    """one more than the newest published release's: X4Kit compares its own with the feed's. A draft does not count, so a
    broken upload keeps its number"""
    feeds = [r["tag_name"] for r in there if not r["draft"] and any(a["name"] == "latest.json" for a in r["assets"])]
    return json.loads(out_of("gh", "release", "download", feeds[0], "-R", REPO, "-p", "latest.json", "-O", "-"))["build"] + 1 if feeds else 1


def kept(out, tag, number, commit):
    """the package of an upload that broke off, if it is this very commit's: published as it is, not built again"""
    archive, feed, notes, made = (out / n for n in ("X4Kit.zip", "latest.json", "notes.md", "made.json"))
    if not all(p.exists() for p in (archive, feed, notes, made)):
        return None
    said = json.loads(feed.read_text(encoding="utf-8"))
    same = json.loads(made.read_text(encoding="utf-8")) == {"tag": tag, "build": number, "commit": commit}
    return (archive, feed, notes) if same and said["build"] == number and said["sha256"] == sha256(archive) else None


def identity(dry):
    version = re.search(r"project\(X4Kit VERSION (\d+\.\d+\.\d+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))[1]
    tag = f"v{version}"
    notes = re.search(rf"^## \[{re.escape(version)}\][^\n]*\n(.*?)(?=^## \[|\Z)", (ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), re.M | re.S)
    if not notes or not notes[1].strip():
        sys.exit(f"CHANGELOG.md says nothing about {version}")
    if len(notes[1].encode()) > 15 * 1024:
        sys.exit("the notes are too long for the feed (host/update_feed.cpp: 16 KB)")
    if not dry:
        if out_of("git", "status", "--porcelain"):
            sys.exit("there are uncommitted changes: a release is a commit")
        out_of("git", "fetch", "-q", "origin", "main")
        if out_of("git", "rev-parse", "HEAD") != out_of("git", "rev-parse", "origin/main"):
            sys.exit("HEAD is not origin/main: push first")
    there = releases()
    if not dry and any(r["tag_name"] == tag and not r["draft"] for r in there):
        sys.exit(f"{tag} is released already: raise the version in CMakeLists.txt")
    return version, tag, number_of_next(there), notes[1].strip()


def build(number, out, updates=True):
    script = out / "build.bat"
    script.write_text(f'@echo off\r\ncall "{VCVARS}" >nul || exit /b 1\r\ncd /d "{ROOT}"\r\n'
                      f'cmake -S . -B "{BUILD}" -G Ninja -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release -DX4KIT_BUILD_NUMBER={number} -DX4KIT_UPDATES={"ON" if updates else "OFF"} || exit /b 1\r\n'
                      f'cmake --build "{BUILD}" || exit /b 1\r\nctest --test-dir "{BUILD}" --output-on-failure || exit /b 1\r\n', encoding="ascii")
    log = out / "build.log"
    checks = [subprocess.Popen(["cmd", "/c", "npm", "run", "-s", c], cwd=ROOT / "frontend", stdout=subprocess.PIPE, stderr=subprocess.STDOUT) for c in ("typecheck", "test")] if (ROOT / "frontend/node_modules").exists() else []
    if not checks:
        sys.exit("run npm ci in frontend/ first")
    texts = [c.communicate()[0].decode(errors="replace") for c in checks]  # (before the build, whose npm ci would replace the packages under them)
    for c, text in zip(checks, texts):
        if c.returncode:
            sys.exit("the UI's checks failed:\n" + text[-3000:])
    with log.open("wb") as f:
        if subprocess.run(["cmd", "/c", str(script)], cwd=ROOT, stdout=f, stderr=subprocess.STDOUT).returncode:
            sys.exit(f"the build or its tests failed: {log}\n" + log.read_text(encoding="utf-8", errors="replace")[-3000:])


def pack(out, name="X4Kit.zip"):
    where = BUILD / "bin"
    files = [where / p for p in PROGRAMS] + sorted(f for f in (where / "web").rglob("*") if f.is_file())
    for needed in PROGRAMS + ["web/index.html", "web/licenses.json", "web/locales/de.json"]:
        if not (where / needed).exists():
            sys.exit(f"the build has no {needed}")
    archive = out / name
    with zipfile.ZipFile(archive, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for f in files:
            z.write(f, f.relative_to(where).as_posix())
        said = (ROOT / "CHANGELOG.md").read_text(encoding="utf-8")
        if BUILD.name == "build-nexus":  # (says nothing of an updater this one does not have)
            said = "".join(l for l in said.splitlines(True) if "looks for its own new versions" not in l and "deploy.py" not in l and "the release notes, and X4Kit" not in l)
        z.writestr("CHANGELOG.md", said)
    # nobody's own paths in what is given away: MSVC writes the source folder into __FILE__ and the .pdb's name
    for f in files:
        if f.suffix in (".exe", ".js", ".json", ".html", ".css") and re.search(rb"(?i)[a-z]:[\\/]+users[\\/]", f.read_bytes()):
            sys.exit(f"{f} holds a path of this computer's user")
    print(f"  {archive.name}: {archive.stat().st_size / 1048576:.1f} MB, {len(files) + 1} files")
    return archive


def publish(tag, version, files, notes):
    # a draft until every file is up: nobody sees half a release, and no X4Kit is sent to a file that is not there. A broken
    # upload is continued by running this again
    if release_of(tag) is None:
        out_of("gh", "release", "create", tag, "-R", REPO, "--draft", "--title", f"X4Kit {version}", "--notes-file", str(notes))
        for wait in (1, 2, 4, 8, 15, 30):  # (GitHub lists a new draft a moment later)
            time.sleep(wait)
            if release_of(tag):
                break
        else:
            sys.exit("GitHub does not list the new draft yet: run this again")
    for f in files:
        for attempt in range(1, 7):
            if is_up(release_of(tag), f):
                break
            if attempt > 1:
                time.sleep(10 * (attempt - 1))
            subprocess.run(["gh", "release", "upload", tag, str(f), "-R", REPO, "--clobber"], cwd=ROOT)
        else:
            if not is_up(release_of(tag), f):
                sys.exit(f"{f.name} did not go up: run this again, what is there stays")
    out_of("gh", "release", "edit", tag, "-R", REPO, "--draft=false", "--latest", "--title", f"X4Kit {version}", "--notes-file", str(notes))
    for wait in (0, 5, 15, 30):  # (the address of the newest release follows a moment later)
        time.sleep(wait)
        text = out_of("gh", "release", "download", "-R", REPO, "-p", "latest.json", "-O", "-", ok=(0, 1))
        if text and json.loads(text)["version"] == version:
            break
    else:
        sys.exit("published, but the newest release's feed does not name it: look at " + PAGE)
    print(f"  {PAGE}/tag/{tag}")


def nexus():
    global BUILD
    BUILD = ROOT / "build" / "deploy" / "build-nexus"
    version = re.search(r"project\(X4Kit VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))[1]
    out = ROOT / "build" / "deploy" / "nexus"
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    step("build and tests, without the updater")
    build(0, out, updates=False)
    for p in PROGRAMS:
        data = (BUILD / "bin" / p).read_bytes().lower()
        if b"winhttp" in data or b"latest.json" in data:
            sys.exit(f"{p} still holds the updater")
    step("package")
    pack(out, f"X4Kit-{version}.zip")
    print(f"  {out}")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dry-run", action="store_true")
    ap.add_argument("--no-verify", action="store_true")
    ap.add_argument("--nexus", action="store_true")
    args = ap.parse_args()
    if args.nexus:
        return nexus()
    step("identity")
    version, tag, number, notes = identity(args.dry_run)
    print(f"  {tag}, number {number}")
    out = ROOT / "build" / "deploy" / tag
    commit = out_of("git", "rev-parse", "HEAD")
    if not args.dry_run and (again := kept(out, tag, number, commit)):
        step("publish (what this commit's last run has built)")
        return publish(tag, version, list(again[:2]), again[2])
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    step("build and tests")
    build(number, out)
    if not args.no_verify:
        step("the installed game")
        last = out_of(str(BUILD / "bin" / "x4kit-cli.exe"), "verify", "--roundtrip", "--ext", DLCS).splitlines()[-1]
        print(f"  {last}")
        if not last.startswith("all good"):
            sys.exit("verify is not all good")
    step("package")
    archive = pack(out)
    notes_file = out / "notes.md"
    notes_file.write_text(notes + "\n", encoding="utf-8", newline="\n")
    feed = out / "latest.json"
    feed.write_text(json.dumps({
        "version": version, "build": number, "published": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "url": f"{PAGE}/download/{tag}/X4Kit.zip", "page": f"{PAGE}/tag/{tag}", "sha256": sha256(archive),
        "size": archive.stat().st_size, "notes": notes}, indent=2, ensure_ascii=False) + "\n", encoding="utf-8", newline="\n")
    if not args.dry_run and not args.no_verify:  # (only what went through every check is taken up again)
        (out / "made.json").write_text(json.dumps({"tag": tag, "build": number, "commit": commit}), encoding="utf-8")
    if args.dry_run:
        step(f"not published (--dry-run): {out}")
    else:
        step("publish")
        publish(tag, version, [archive, feed], notes_file)


if __name__ == "__main__":
    main()
