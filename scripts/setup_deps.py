"""Fetches the third-party sources (not in the repo) into third_party/, each pinned to a tag and its commit (or a commit).

    python scripts/setup_deps.py
"""
import hashlib
import io
import subprocess
import sys
import tarfile
import urllib.request
from pathlib import Path

# (folder under third_party, repository, tag, the commit the tag must be: for an annotated tag its ^{} commit)
SOURCES = [
    ("pugixml", "https://github.com/zeux/pugixml.git", "v1.16", "c8033ce9d039e7f9d134877c363397b3cfe20816"),
    # inflate for the zlib buffers in *.xmf
    ("zlib", "https://github.com/madler/zlib.git", "v1.3.2", "da607da739fa6047df13e66a2af6b8bec7c2a498"),
    # BC1-7 texture blocks (header-only; the repository has no tags)
    ("bcdec", "https://github.com/iOrange/bcdec.git", None, "80859ed3b7afb1c527a2a99d70c61457bea72d0c"),
    # the editor host's JSON messages (header-only)
    ("json", "https://github.com/nlohmann/json.git", "v3.12.0", "55f93686c01528224f448c19128836e7df245f72"),
    # PNG/JPEG reading (stb_image) and BC1/3/4/5 encoding (stb_dxt) for imported models' textures (header-only, public
    # domain or MIT; the repository has no tags)
    ("stb", "https://github.com/nothings/stb.git", None, "21866938dc8288aec83f31bb02e655a0d3847cd7"),
    # simpler versions of imported models (levels of detail)
    ("meshoptimizer", "https://github.com/zeux/meshoptimizer.git", "v1.3", "9e1f07b159d3cb777f1c67ed31fc11fd117986f4"),
    # FBX and OBJ reading (one C file, MIT or public domain); why this and not Assimp: docs/formats/models_in.md
    ("ufbx", "https://github.com/ufbx/ufbx.git", "v0.25.0", "29903ab594e6c569e41ec1bf683aff23a5356116"),
    # collision shapes: the game's *.jcs files are Jolt 5.0.0's own (docs/formats/jcs.md); MIT. Not a newer version:
    # the files' layout changed with 5.1
    # the game's spoken lines are Ogg Vorbis: read and written by core/src/sound_file.cpp
    ("libogg", "https://github.com/xiph/ogg.git", "v1.3.5", "e1774cd77f471443541596e09078e78fdc342e4f"),
    ("libvorbis", "https://github.com/xiph/vorbis.git", "v1.3.7", "0657aee69dec8508a0011f47f3b69d7538e9d262"),
    ("jolt", "https://github.com/jrouwe/JoltPhysics.git", "v5.0.0", "f2d1175432f8225450dea252322ba2dbaa83a370"),
]

# Files that are no git source: (folder, version, [(url, sha256, {member of a .tgz: name there} or the file's name)]).
# mediapipe: the webcam's face tracking (frontend/src/capture), WebAssembly and model, served from the app's own folder.
# 0.10.35 is the last version that sends nothing: from 1.0.0 on the library reports usage to Google (its README,
# "Privacy Notice"; odml.pa.googleapis.com in vision_bundle.mjs). Do not raise it without looking for that.
# NOTICE: the licences of what the WebAssembly contains; Google adds that file only to later packages, so it lists more
# than 0.10.35 has.
FILES = [
    ("mediapipe", "0.10.35", [
        ("https://registry.npmjs.org/@mediapipe/tasks-vision/-/tasks-vision-0.10.35.tgz",
         "84597a25e13d123b5f4cbe768bb72e97a2c28c7a465f0ace287d8cbe5246bff0",
         {"package/vision_bundle.mjs": "vision_bundle.mjs", "package/vision.d.ts": "vision_bundle.d.mts",
          "package/wasm/vision_wasm_module_internal.js": "vision_wasm_module_internal.js",
          "package/wasm/vision_wasm_module_internal.wasm": "vision_wasm_module_internal.wasm"}),
        ("https://storage.googleapis.com/mediapipe-models/face_landmarker/face_landmarker/float16/1/face_landmarker.task",
         "64184e229b263107bc2b804c6625db1341ff2bb731874b0bcc2fe6544e0bc9ff", "face_landmarker.task"),
        ("https://raw.githubusercontent.com/google-ai-edge/mediapipe/v0.10.35/LICENSE",
         "8707eef0533987efc5b155d64761eeb6e20793f50b9bd1a68dad1cf4719d0ed8", "LICENSE"),
        ("https://cdn.jsdelivr.net/npm/@mediapipe/tasks-vision@1.5.0/NOTICE",
         "44210917e6f97ec62d50fdf5910325779fa61b3007cbeaf688476ebeffd043db", "NOTICE"),
    ]),
]

ROOT = Path(__file__).resolve().parent.parent


def run(*cmd, cwd=None):
    print(">", " ".join(map(str, cmd)))
    subprocess.check_call([str(c) for c in cmd], cwd=cwd)


def head(cwd):
    return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=cwd, text=True).strip()


def fetch(folder, version, parts):
    dest = ROOT / "third_party" / folder
    stamp = dest / "VERSION"  # what is there, by its checksums: a changed pin is fetched again
    want = version + "\n" + "\n".join(sha for _, sha, _ in parts) + "\n"
    if stamp.exists() and stamp.read_text() == want:
        print(f"{folder}: {version} ok")
        return
    dest.mkdir(parents=True, exist_ok=True)
    for url, sha, members in parts:
        print(">", url)
        with urllib.request.urlopen(url) as r:
            data = r.read()
        got = hashlib.sha256(data).hexdigest()
        if got != sha:
            sys.exit(f"{folder}: {url} has the checksum {got}, expected {sha}")
        if isinstance(members, str):
            (dest / members).write_bytes(data)
            continue
        with tarfile.open(fileobj=io.BytesIO(data)) as tar:
            for member, name in members.items():
                (dest / name).write_bytes(tar.extractfile(member).read())
    stamp.write_text(want, newline="\n")
    print(f"{folder}: {version} fetched")


def main():
    for entry in FILES:
        fetch(*entry)
    for folder, url, tag, commit in SOURCES:
        dest = ROOT / "third_party" / folder
        if not dest.exists():
            run("git", "clone", "--depth", "1", *(["--branch", tag] if tag else []), url, dest)
        if head(dest) != commit:
            run("git", "fetch", "--depth", "1", "origin", *(["tag", tag] if tag else [commit]), cwd=dest)
            run("git", "checkout", "--detach", commit, cwd=dest)
        if head(dest) != commit:
            sys.exit(f"{folder}: expected {commit}, got {head(dest)}")
        print(f"{folder}: {tag or commit[:12]} ok")


if __name__ == "__main__":
    main()
