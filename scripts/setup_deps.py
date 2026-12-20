"""Fetches the third-party sources (not in the repo) into third_party/, each pinned to a tag and its commit.

    python scripts/setup_deps.py
"""
import subprocess
import sys
from pathlib import Path

# (folder under third_party, repository, tag, the commit the tag must be)
SOURCES = [
    ("pugixml", "https://github.com/zeux/pugixml.git", "v1.16", "c8033ce9d039e7f9d134877c363397b3cfe20816"),
]

ROOT = Path(__file__).resolve().parent.parent


def run(*cmd, cwd=None):
    print(">", " ".join(map(str, cmd)))
    subprocess.check_call([str(c) for c in cmd], cwd=cwd)


def head(cwd):
    return subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=cwd, text=True).strip()


def main():
    for folder, url, tag, commit in SOURCES:
        dest = ROOT / "third_party" / folder
        if not dest.exists():
            run("git", "clone", "--depth", "1", "--branch", tag, url, dest)
        if head(dest) != commit:
            run("git", "fetch", "--depth", "1", "origin", "tag", tag, cwd=dest)
            run("git", "checkout", "--detach", commit, cwd=dest)
        if head(dest) != commit:
            sys.exit(f"{folder}: expected {commit}, got {head(dest)}")
        print(f"{folder}: {tag} ok")


if __name__ == "__main__":
    main()
