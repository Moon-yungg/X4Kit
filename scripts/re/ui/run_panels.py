"""Runs the Lua X4Kit writes for own panels and a moved HUD against the game's own interface scripts, outside the game.

    python scripts/re/ui/run_panels.py <x4kit-cli.exe> <project> [--game <folder>] [--picture <out.png>]

The scene engine is a stand-in built from the scene tree the game ships beside its presentations (free_layout/scene.py):
an unknown element or attribute is an error, and as in the running game a slide change is dropped for an element whose
scene is off or that was cloned in the same frame. Checked: what each panel shows in flight, on foot, over a menu, with no
window, after a reload of the interface; and where the HUD's monitors end up. Nothing of the game is kept. Needs lupa.
"""
import json
import math
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path

here = Path(__file__).parent
sys.path.insert(0, str(here / "free_layout"))
import scene  # noqa: E402
from lupa.luajit21 import LuaRuntime  # noqa: E402

args = sys.argv[1:]
options = {}
for name in ("--game", "--picture"):
    if name in args:
        i = args.index(name)
        options[name] = args[i + 1]
        del args[i:i + 2]
cli, project = str(Path(args[0]).resolve()), Path(args[1])
game = ["--game", options["--game"]] if "--game" in options else []
WIDGETS = ("ui/widget/lua/widget_fullscreen.lua", "ui/widget/presentations/widget_fullscreen/widget_fullscreen.dae")
MONITORS = ("ui/core/lua/monitors.lua", "ui/core/presentations/monitors/monitors.dae")
bad = []


def check(ok, what):
    if not ok:
        bad.append(what)
        print("  WRONG:", what)


def cat(path):
    return subprocess.run([cli, *game, "--no-extensions", "cat", path, "--raw"], check=True, capture_output=True).stdout


def start(folder, script, dae, w, h):
    s = scene.Scene(folder / Path(dae).name)
    s.icons = {}

    def icon(e, name, r, g, b, w, h):
        assert e is not None and name
        s.icons[e.eid] = (name, w, h)
    s.setIcon = icon
    lua = LuaRuntime(unpack_returned_tuples=True)
    colours = lua.table()
    root = ET.parse(folder / "colors.xml").getroot()
    by_id = {c.get("id"): c for c in root.iter("color")}
    for i, m in enumerate(root.iter("mapping"), 1):
        c = by_id[m.get("ref")]
        colour = {"red": int(c.get("r")), "green": int(c.get("g")), "blue": int(c.get("b")), "alpha": int(c.get("a") or 255)}
        colours[i] = lua.table_from({"id": m.get("id"), "glowfactor": float(c.get("glow") or 0), "color": lua.table_from(colour)})
    lua.execute((here / "free_layout/engine.lua").read_text(), s, lua.eval('require("ffi")'), colours, w, h)
    lua.globals()["src"] = script
    lua.execute('local f, e = loadstring(src, "@script") if not f then error(e) end f()')
    return s, lua


PLAYER = '''
hooks = {}; now = 10; frame = 1; small = true; ship = 5; valid = true; aim = 6
SetScript = function (n, f) hooks[#hooks + 1] = f end; getElapsedTime = function () return now end
GetActiveFrame = function () return frame end; ConvertStringTo64Bit = function (s) return s end; ConvertIDTo64Bit = function (s) return s end
ConvertMoneyString = function () return "1,250,000" end; GetPlayerMoney = function () return 1250000 end
ConvertTimeString = function (t, f) return "12:34:56" end; GetPlayerTarget = function () return aim end
GetPlayerSpeed = function () return 0.5, 0.5, 144.4 end; GetUIRelation = function () return 7 end
ReadText = function (p, t) return (t == 101) and "Cr" or (t == 113) and "m/s" or ("Text " .. p .. "/" .. t) end
GetComponentData = function (id, k) return (k == "name") and "Schiff " .. id or (k == "hullpercent") and 87 or 40 end
local C = require("ffi").C
for name, f in pairs({ GetPlayerOccupiedShipID = function () return ship end, GetPlayerID = function () return 7 end, GetPlayerName = function () return "Val Selton" end,
	GetContextByClass = function () return 9 end, GetComponentName = function () return "Argon Prime" end, GetCurrentGameTime = function () return 45296 end,
	IsMiniWidgetSystemUsed = function () return small end, IsPlayerValid = function () return valid end }) do rawset(C, name, f) end
'''


class Slides:
    def __init__(self, s):
        self.s, self.queue, self.dropped, self.fresh = s, [], [], set()
        clone = s.clone
        s.slide = lambda e, n: self.queue.append((e, n, self.on(e)))
        s.clone = lambda e, n: self.new(clone(e, n))

    def new(self, e):
        self.fresh.add(e.eid)
        return e

    def on(self, e):
        w = e
        while w and w.name not in ("widgetsystem", "miniwidgetsystem"):
            w = w.parent
        now = self.s.root.slide
        return (not w or now == ("widgets" if w.name == "widgetsystem" else "miniwidgets")) and e.eid not in self.fresh

    def end(self):
        for e, n, ok in self.queue:
            if ok:
                e.slide = n
            elif e.name.startswith("x4kit") and n != "inactive":  # (hiding in a scene that is off: nothing is seen, sent again once it is on)
                self.dropped.append((e.name, n))
        self.queue, self.fresh = [], set()


def picture(s, scene_name, w, h, out):
    from PIL import Image, ImageDraw, ImageFont
    im = Image.new("RGB", (w, h), (30, 34, 60))
    own = [k for k in s.get("Scene.Layer.ui_anchor." + scene_name).kids if k.name.startswith("x4kit_")]
    for e in sorted(own, key=lambda e: -e.a["position.z"]):
        if e.slide in (None, "inactive"):
            continue
        layer = Image.new("RGBA", (w, h))
        d = ImageDraw.Draw(layer)
        x, y = w / 2 + e.a["position.x"], h / 2 - e.a["position.y"]
        if e.slide == "text":
            t = next(k for k in e.kids if k.name == "Text").a
            fill = tuple(int(t["textcolor." + c]) for c in "rgb") + (int(t["opacity"] * 2.55),)
            d.text((x, y), t["textstring"], font=ImageFont.truetype("arial.ttf", int(t["size"] * 1.33)), anchor="lmr"[t["horzalign"]] + "a", fill=fill)
        else:
            body = next(k for k in e.kids if k.name in ("middle", "backgroundTexture"))
            m = body.kids[0]
            if e.slide == "active":
                _, bw, bh = s.icons[m.kids[0].eid]
                fill = (255, 255, 255, 120)
            else:
                bw, bh, fill = body.a["scale.x"] * 100, body.a["scale.y"] * 100, tuple(int(m.a["diffuse." + c]) for c in "rgb") + (int(m.a["opacity"] * 2.55),)
            d.rectangle((x - bw / 2, y - bh / 2, x + bw / 2, y + bh / 2), fill=fill)
            layer = layer.rotate(math.degrees(e.a["rotation.z"]), center=(x, y))
        im.paste(layer, (0, 0), layer)
    im.save(out)


def panels(folder):
    notes = [json.loads(p.read_text("utf-8")) for p in sorted((project / ".x4kit/panels").glob("*.json"))]
    made = (project / "ui/x4kit_panels.lua").read_text("utf-8")
    parts = lambda *when: sum(1 + (i["type"] == "bar" and "back" in i) for n in notes if any(n[w] for w in when) for i in n["items"])
    game_script = cat(WIDGETS[0]).decode("utf-8-sig")
    for w, h in ((1920, 1080), (3440, 1440)):
        s, lua = start(folder, game_script, WIDGETS[1], w, h)
        lua.execute("self:onInitialize()")
        lua.execute(PLAYER)
        missing, unknown, errors = len(s.missing), set(s.unknown), len(lua.globals().errors)
        slides, clock = Slides(s), [20.0]
        load = lua.eval('function (s) return assert(loadstring(s, "@panels")) end')(made)
        load()

        def run(seconds, hook=1):
            for _ in range(int(seconds * 30)):
                clock[0] += 1 / 30
                lua.execute(f"now = {clock[0]} hooks[{hook}]()")
                slides.end()
        own = lambda name: [k for k in s.get("Scene.Layer.ui_anchor." + name).kids if k.name.startswith("x4kit_")]
        seen = lambda name: sum(k.slide not in (None, "inactive") for k in own(name))
        s.root.slide = None
        lua.execute("valid = false")
        run(0.5)
        lua.execute("valid = true")
        s.root.slide = "miniwidgets"
        run(3)
        check(seen("miniwidgetsystem") == parts("flight"), f"{w}: in flight {seen('miniwidgetsystem')} of {parts('flight')}")
        if "--picture" in options and w == 1920:
            picture(s, "miniwidgetsystem", w, h, options["--picture"])
        lua.execute("small = false; frame = 62")
        s.root.slide = "widgets"
        run(3)
        check(seen("widgetsystem") == parts("menus"), f"{w}: over a menu {seen('widgetsystem')} of {parts('menus')}")
        lua.execute("frame = 0; ship = 0")
        s.root.slide = "inactive"
        run(3)
        check((s.root.slide == "miniwidgets") == (parts("foot") > 0), f"{w}: no window, on foot: the scene is {s.root.slide}")
        lua.execute("small = true; frame = 1")
        s.root.slide = "miniwidgets"
        run(3)
        check(seen("miniwidgetsystem") == parts("foot"), f"{w}: on foot {seen('miniwidgetsystem')} of {parts('foot')}")
        count = len(own("widgetsystem")) + len(own("miniwidgetsystem"))
        clock[0] = 3.0  # a loaded game, and a reload of the interface
        load()
        lua.execute("ship = 5; aim = nil")
        run(3, 2)
        check(count == len(own("widgetsystem")) + len(own("miniwidgetsystem")), f"{w}: a reload made more elements")
        check(seen("miniwidgetsystem") == parts("flight"), f"{w}: after a reload {seen('miniwidgetsystem')} of {parts('flight')}")
        before = len(s.log)
        run(5, 2)
        check(len(s.log) == before, f"{w}: {len(s.log) - before} writes though nothing changed")
        check(not slides.dropped, f"{w}: slide changes the game would drop: {slides.dropped[:3]}")
        # the last window goes and another comes, whatever the game says of the small scene meanwhile: nothing of the flight stays
        for small in ("false", "true"):
            lua.execute("ship = 5; small = true; frame = 1")
            s.root.slide = "miniwidgets"
            run(3, 2)
            lua.execute(f"frame = 0; ship = 0; small = {small}")
            s.root.slide = "inactive"
            run(3, 2)
            lua.execute("frame = 1; small = true")
            s.root.slide = "miniwidgets"
            run(0.3, 2)
            check(seen("miniwidgetsystem") == parts("foot"), f"{w}: {seen('miniwidgetsystem')} of {parts('foot')} on foot after no window (small: {small})")
        check(len(s.missing) == missing, f"{w}: missing {s.missing[missing:][:3]}")
        check(not s.unknown - unknown, f"{w}: unknown {s.unknown - unknown}")
        said = list(lua.globals().errors.values())[errors:]
        check(not said, f"{w}: {said[:3]}")
        print(f"panels {w}x{h}: {len(notes)} panels, {count} elements")


def hud(folder):
    note = json.loads((project / ".x4kit/hud.json").read_text("utf-8"))
    result = {}
    for label, script in (("game", cat(MONITORS[0]).decode("utf-8-sig")), ("mod", (project / "subst/ui/core/lua/monitors.xpl").read_text("utf-8"))):
        s, lua = start(folder, script, MONITORS[1], 1920, 1080)
        areas = {}
        lua.globals().area = lambda name, *a: areas.__setitem__(name, a) if a[2] else None  # (0: switched off for now)
        lua.execute('rawset(require("ffi").C, "SetMonitorExtents", function (...) area(...) end)')
        lua.execute("self:onInitialize()")
        result[label] = areas, len(s.missing), list(lua.globals().errors.values())
    (a, m0, e0), (b, m1, e1) = result["game"], result["mod"]
    check(m1 == m0 and e1 == e0, f"the HUD's script says {e1[len(e0):]}")
    ids = {"radar": "radar", "ticker": "messageticker", "target": "targetmonitor"}
    parts = {p["id"]: p for p in note["parts"]}
    for id, name in ids.items():
        p = parts.get(id, {"x": 0, "y": 0, "scale": 1})
        pixel = (0.486 if id == "radar" else 0.58) / 0.0002
        moved = [(b[name][0] - a[name][0]) * pixel, -(b[name][1] - a[name][1]) * pixel, b[name][2] / a[name][2]]
        check(abs(moved[0] - p["x"]) < 0.1 and abs(moved[1] - p["y"]) < 0.1 and abs(moved[2] - p["scale"]) < 0.001, f"{id}: {moved} instead of {p}")
        print(f"hud {id}: moved by {moved[0]:.1f}, {moved[1]:.1f}, scale {moved[2]:.2f}")


with tempfile.TemporaryDirectory() as t:
    folder = Path(t)
    for path in (WIDGETS[1], MONITORS[1], "libraries/colors.xml"):
        (folder / Path(path).name).write_bytes(cat(path))
    if (project / "ui/x4kit_panels.lua").exists():
        panels(folder)
    if (project / ".x4kit/hud.json").exists():
        hud(folder)
print("wrong: " + str(len(bad)) if bad else "all good")
sys.exit(bool(bad))
