"""Uploads the two packages (Windows, Linux) of `deploy.py --nexus` to X4Kit's page on Nexus Mods (docs/RELEASING.md).

    python scripts/nexus_upload.py --key-file <file> --mod <number>           what is there, and what would go up
    python scripts/nexus_upload.py --key-file <file> --mod <number> --send    uploads it, with its section of the changelog
      [--page <text.bbcode>]                                                  also replaces the page's text
    python scripts/nexus_upload.py --find X4Kit                               the numbers of published pages by that name

--mod: the number in the page's address, nexusmods.com/x4foundations/mods/<number>. The key file holds nothing but the
personal API key (nexusmods.com/settings/api-keys). The key is read here, goes to api.nexusmods.com only, and is never printed.

The requests are those of Nexus Mods' own upload action (github.com/Nexus-Mods/upload-action, its openapi.schema.ts).
"""
import argparse
import json
import re
import sys
import time
import urllib.error
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
API = "https://api.nexusmods.com/v3"
GAME = "x4foundations"
SYSTEMS = {  # its file on the page -> its text there (255 characters at most)
    "Windows": "Unpack it into a folder of its own and start X4Kit.exe. For Windows 10 and 11, X4 8.00 and 9.00.",
    "Linux": "Unpack it and start X4Kit.AppImage (if it does not start: allow it to run as a program, chmod +x). For 64-bit Linux with glibc 2.35 or newer (Ubuntu 22.04, SteamOS 3.5, Fedora 36 ...), X4 8.00 and 9.00, also under Proton.",
}


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a):  # (it would take the key along to wherever that is)
        return None


OPENER = urllib.request.build_opener(NoRedirect)


def send(method, url, data=None, headers=None):
    req = urllib.request.Request(url, data=data, method=method, headers={"User-Agent": "X4Kit-release", **(headers or {})})
    with OPENER.open(req, timeout=300) as r:
        return r.read(), r.headers


class Nexus:
    def __init__(self, key):
        self.__key = key

    def __call__(self, method, path, body=None, missing=False):
        headers = {"Content-Type": "application/json", "Accept": "application/json"}
        if self.__key:
            headers["apikey"] = self.__key
        try:
            text, _ = send(method, API + path, None if body is None else json.dumps(body).encode(), headers)
        except urllib.error.HTTPError as e:
            if missing and e.code == 404:
                return None
            sys.exit(f"{method} {path}: {e.code} {e.read().decode(errors='replace')[:1000]}")
        return json.loads(text)["data"] if text else None


def read_key(path):
    key = Path(path).read_text(encoding="utf-8-sig").strip()
    if not key or re.search(r"\s", key) or not key.isascii():
        sys.exit("the key file should hold the API key and nothing else")
    return key


def notes_of(version):
    """the version's section of CHANGELOG.md, one line per entry, those of a list below it as well; the page shows text as it is, so without
    Markdown's marks"""
    found = re.search(rf"^## \[{re.escape(version)}\][^\n]*\n(.*?)(?=^## \[|\Z)", (ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), re.M | re.S)
    if not found:
        sys.exit(f"CHANGELOG.md says nothing about {version}")
    text = found[1]
    for marked in (r"\*\*(.+?)\*\*", r"`([^`]+)`", r"\[([^\]]+)\]\(https?:[^)]+\)"):
        text = re.sub(marked, r"\1", text, flags=re.S)
    return "\n".join(" ".join(e.split()) for e in re.split(r"^ *- ", text, flags=re.M) if e.strip())


def upload(api, archive):
    size = archive.stat().st_size
    up = api("POST", "/uploads/multipart", {"filename": archive.name, "size_bytes": size})
    step, urls, tags = int(up["part_size_bytes"]), up["part_presigned_urls"], []
    if step <= 0 or -(-size // step) != len(urls):
        sys.exit(f"{len(urls)} parts of {step} bytes do not make {size}")
    with archive.open("rb") as f:
        for i, url in enumerate(urls, 1):  # (the addresses are signed: no key goes there)
            part = f.read(step)
            for attempt in range(1, 5):
                try:
                    _, headers = send("PUT", url, part, {"Content-Type": "application/octet-stream"})
                    break
                except (urllib.error.URLError, TimeoutError) as e:
                    if attempt == 4:
                        sys.exit(f"part {i} did not go up: {getattr(e, 'code', '') or type(e).__name__}")
                    time.sleep(5 * attempt)
            tags.append(headers["ETag"].strip('"'))
            print(f"  part {i} of {len(urls)}", flush=True)
    parts = "".join(f"<Part><PartNumber>{i}</PartNumber><ETag>{t}</ETag></Part>" for i, t in enumerate(tags, 1))
    try:
        send("POST", up["complete_presigned_url"], f"<CompleteMultipartUpload>{parts}</CompleteMultipartUpload>".encode(), {"Content-Type": "application/xml"})
    except urllib.error.HTTPError as e:
        sys.exit(f"the parts were not put together: {e.code}")
    api("POST", f"/uploads/{up['id']}/finalise")
    for attempt in range(60):
        if api("GET", f"/uploads/{up['id']}")["state"] == "available":
            return up["id"]
        time.sleep(min(2 * 1.5**attempt, 30))
    sys.exit("Nexus Mods is still working on the upload: nothing was published")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--key-file")
    ap.add_argument("--mod", type=int)
    ap.add_argument("--find")
    ap.add_argument("--page")
    ap.add_argument("--send", action="store_true")
    args = ap.parse_args()
    api = Nexus(read_key(args.key_file) if args.key_file else "")
    if args.find:
        r = api("POST", "/mods/search", {"query": args.find, "filters": {}, "sort": {}, "pagination": {}})
        for m in r.get("mods", []):
            print(f"  {m.get('game_scoped_id')}  {m.get('name')}  ({m.get('game', {}).get('domain_name', m.get('game_id'))}, by {(m.get("author") or {}).get("name")})")
        return
    if not args.key_file or not args.mod:
        ap.error("--key-file and --mod are needed")

    version = re.search(r"project\(X4Kit VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8"))[1]
    archives = {s: ROOT / "build" / "deploy" / "nexus" / f"X4Kit {version} ({s}).zip" for s in SYSTEMS}
    for system, archive in archives.items():
        if not archive.exists():
            sys.exit(f"{archive} is not there: python scripts/deploy.py --nexus")
        with zipfile.ZipFile(archive) as z:
            if z.testzip() or {"Windows": "X4Kit.exe", "Linux": "X4Kit.AppImage"}[system] not in z.namelist():
                sys.exit(f"{archive} is damaged")
    notes = notes_of(version)

    mod = api("GET", f"/games/{GAME}/mods/{args.mod}")
    print(f"page: {mod['name']} (version {mod['version']}, {mod['status']}, by {(mod.get('uploader') or {}).get('name')})")
    if "x4kit" not in mod["name"].lower():
        sys.exit("that is not X4Kit's page")
    # versions that never came to the page: what they brought comes with this one
    number = lambda v: [int(n) for n in re.findall(r"\d+", v or "")]
    for skipped in re.findall(r"^## \[([\d.]+)\]", (ROOT / "CHANGELOG.md").read_text(encoding="utf-8"), re.M):
        if number(mod["version"]) and number(mod["version"]) < number(skipped) < number(version):
            notes += "\n" + notes_of(skipped)
    files = [f for f in (api("GET", f"/mods/{mod['id']}/files") or {}).get("mod_files", []) if f.get("is_active", True)]
    versions = {f["id"]: api("GET", f"/mod-files/{f['id']}/versions")["versions"] for f in files}
    for f in files:
        print(f"file: {f['name']}: " + ", ".join(f"{v['version']} ({v['category']}, scan {v['security_scan_status']})" for v in versions[f["id"]]))
    # each system has a main file of its own on the page. The one from before there were two is Windows'
    system_of = lambda f: "Linux" if any("(Linux)" in n for n in [f["name"], *(v.get("name") or "" for v in versions[f["id"]])]) else "Windows"
    mains = {s: [f for f in files if system_of(f) == s and any(v["category"] == "main" for v in versions[f["id"]])] for s in SYSTEMS}
    there = {s: any(v["version"] == version for f in files if system_of(f) == s for v in versions[f["id"]]) for s in SYSTEMS}
    for system, archive in archives.items():
        if len(mains[system]) > 1:
            sys.exit(f"more than one main file for {system}: which one is the new version of?")
        print(f"here: {archive.name}, {archive.stat().st_size / 1048576:.1f} MB: " + (f"{version} is there already" if there[system] else f"a new version of {mains[system][0]['name']}" if mains[system] else "a new file"))
    print(f"\n{notes}\n")
    if not args.send:
        print("nothing sent (--send)")
        return

    for system, archive in archives.items():
        if there[system]:
            continue
        old = mains[system][0] if mains[system] else None
        # (whether mod managers may load it stays as it was set on the page)
        managers = bool(old) and any(v["category"] == "main" and v["supports_mod_managers"] for v in versions[old["id"]])
        about = {"upload_id": upload(api, archive), "name": f"X4Kit {version} ({system})", "version": version, "description": SYSTEMS[system], "file_category": "main",
                 "update_mod_version": True, "primary_mod_manager_download": False, "allow_mod_manager_download": managers, "show_requirements_pop_up": False}
        if old:
            api("POST", f"/mod-files/{old['id']}/versions", {**about, "archive_existing_file": True})
        else:
            api("POST", "/mod-files", {**about, "mod_id": mod["id"]})
        print(f"published: X4Kit {version} ({system})", flush=True)
        if not any(there.values()):  # (adds, never replaces: with the first file only)
            api("POST", f"/mods/{mod['id']}/changelogs", {"version": version, "changelog": notes})
            there[system] = True
            print("changelog added")
    if args.page:
        api("PATCH", f"/mods/{mod['id']}", {"description": Path(args.page).read_text(encoding="utf-8")})
        print("page text replaced")
    print(f"  https://www.nexusmods.com/{GAME}/mods/{args.mod}?tab=files")


if __name__ == "__main__":
    main()
