"""Merges translations into i18n/locales/<language>.json: keeps every other entry, so several sessions can add texts.

    python scripts/add_translations.py de additions.txt

One text per line, "English<TAB>translation". English sentences are their own key (frontend/src/i18n.ts).
"""
import json
import sys
from pathlib import Path


def main():
    language, source = sys.argv[1], Path(sys.argv[2])
    path = Path(__file__).resolve().parent.parent / "i18n" / "locales" / f"{language}.json"
    added = {}
    for number, line in enumerate(source.read_text(encoding="utf-8").splitlines(), 1):
        if not line.strip():
            continue
        parts = line.split("\t")
        if len(parts) != 2 or not parts[1].strip():
            sys.exit(f"{source}:{number}: expected English<TAB>translation")
        added[parts[0]] = parts[1]
    catalog = json.loads(path.read_text(encoding="utf-8"))  # read right before writing: others add texts too
    catalog.update(added)
    path.write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"{language}: {len(added)} texts")


if __name__ == "__main__":
    main()
