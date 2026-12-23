"""Makes the two test mods for a freely designed interface (docs/formats/ui.md, "Free layout").

    python scripts/re/ui/free_layout/make_mods.py <x4kit-cli.exe> <out folder> [--game <folder>]

x4kit_uitest_panel: a panel of its own, drawn from clones of the game's scene elements.
x4kit_uitest_radar: the radar moved, by the installed game's monitors.lua with radar.lua appended. That file holds
Egosoft's code: it is made from the player's own game, for this test only, and never goes into the repository.
"""
import subprocess
import sys
from pathlib import Path

here = Path(__file__).parent
args = sys.argv[1:]
game = []
if "--game" in args:
    i = args.index("--game")
    game = ["--game", args[i + 1]]
    del args[i:i + 2]
cli, out = str(Path(args[0]).resolve()), Path(args[1])
source = out / "source"


def run(*a):
    return subprocess.run([cli, *game, *map(str, a)], check=True, capture_output=True).stdout


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def content(mod, name, text):
    write(source / mod / "content.xml", f'''<?xml version="1.0" encoding="utf-8"?>
<content id="{mod}" version="100" name="{name}" description="{text}" author="X4Kit" enabled="1" save="0">
  <dependency version="800" />
</content>
'''.encode())


panel, radar = "x4kit_uitest_panel", "x4kit_uitest_radar"
content(panel, "X4Kit UI-Test: Fenster", "Test: ein frei gestaltetes Fenster im Flug.")
write(source / panel / "ui.xml", b'''<?xml version="1.0" encoding="utf-8"?>
<addon name="x4kit_uitest_panel" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:noNamespaceSchemaLocation="../../ui/core/addon.xsd">
  <environment type="menus">
    <file name="ui/x4kit_uitest_panel.lua" />
    <dependency name="ego_detailmonitorHelper" />
  </environment>
</addon>
''')
write(source / panel / "ui" / "x4kit_uitest_panel.lua", (here / "panel.lua").read_bytes())

content(radar, "X4Kit UI-Test: Radar", "Test: das Radar an anderer Stelle und kleiner.")
script = run("cat", "ui/core/lua/monitors.lua", "--raw").removeprefix(b"\xef\xbb\xbf")
if script.count(b"\nfunction initScale(") != 1:
    sys.exit("monitors.lua of this game is not what the test expects")
script += (here / "radar.lua").read_bytes()
for ending in ("xpl", "lua"):  # (the game loads the .xpl, here as plain Lua)
    write(source / radar / "subst" / "ui" / "core" / "lua" / f"monitors.{ending}", script)

for mod in (panel, radar):
    run("pack", source / mod, out / "mods")
    print(out / "mods" / mod)
