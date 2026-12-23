"""Runs the Lua X4Kit writes for a mod's own menus against the game's helper.lua, outside the game.

    python scripts/re/ui/run_menus.py <x4kit-cli.exe> <project> [<project> ...]

The engine's functions (widgets, texts, player data) are stand-ins; the helper's own checks are real: it reports every
property a widget does not have, and a colour name libraries/colors.xml lacks is an error here. Each menu is opened, laid
out, and every button pressed. helper.lua is read from the installed game and never written anywhere. Needs lupa.
"""
import re
import subprocess
import sys
from pathlib import Path

from lupa.luajit21 import LuaRuntime

STUBS = r"""
local texts, colours, real = ...
errors, calls, handlers, opened = {}, {}, {}, {}
player = { money = 10000, blackboard = {} }
local function log(name, ...) calls[#calls + 1] = { name, ... } end
local cfun = {
    GetMappedInputName = function (id) return "" end,
    GetPlayerID = function () return 77 end,
    GetPlayerName = function () return "Val Selton" end,
    GetComponentName = function () return "Argon Prime" end,
    GetContextByClass = function () return 5 end,
    IsGameOver = function () return false end,
    GetPlayerOccupiedShipID = function () return 0 end,
    IsComponentClass = function () return true end,
    IsStoryFeatureUnlocked = function () return true end,
    CanResearch = function () return true end, IsDemoVersion = function () return false end,
    AreVenturesCompatible = function () return false end, IsTimelinesScenario = function () return false end,
    GetGameStartName = function () return "" end, IsVentureSeasonSupported = function () return false end,
    WasSessionOnline = function () return false end, GetUIScale = function () return 1 end, IsVRMode = function () return false end,
    IsStartmenu = function () return false end,
    GetTextHeight = function (text, font, size, width) return size * 1.5 end, GetTextWidth = function (t) return #t * 7 end,
}
-- the engine's object classes the helper sorts by
local classes = {}
for i, name in ipairs({ "station", "ship_xl", "ship_l", "ship_m", "ship_s", "ship_xs", "spacesuit" }) do
    classes[i - 1] = { class1name = name, class2name = name, class1id = i, class2id = i, isclass = true }
end
cfun.GetNumComponentClasses = function () return 7 end
cfun.GetComponentClassMatrix = function () return 7 end
local C = setmetatable({}, { __index = function (_, name)
    return cfun[name] or function (...) log("C." .. name, ...) return 0 end
end })
local ffi = setmetatable({ C = C, new = function (kind, ...) return kind == "ComponentClassPair[?]" and classes or real.new(kind, ...) end, cdef = real.cdef, string = function (s) return type(s) == "string" and s or "" end }, { __index = real })
function require(name)  -- (Protected UI Mode lets these two through)
    if name == "utf8" then return {} end
    assert(name == "ffi", "protected mode refuses the module " .. name)
    return ffi
end
local function strict(set, what) return setmetatable({}, { __index = function (_, id)
    if not set[id] then error("no " .. what .. " " .. tostring(id), 2) end
    return { r = 255, g = 255, b = 255, a = 100, glow = 0 }
end }) end
local env = {}
env.Color = strict(colours, "colour")
env.ColorText = setmetatable({}, { __index = function () return "" end })
env.DebugError = function (s) errors[#errors + 1] = s end
env.MakeGlobalAvailable = function () end
env.ReadText = function (page, id) local t = texts(page, id); if not t then errors[#errors + 1] = "no text " .. page .. "," .. id end return t or "" end
env.GetWidgetSystemSize = function () return 1920, 1080 end
env.GetControllerInfo = function () return "mouseCursor" end
env.ConvertStringTo64Bit = function (s) return tonumber(s) end
env.ConvertMoneyString = function (n) return tostring(n) end
env.TruncateText = function (s) return s end
env.GetPlayerMoney = function () return player.money end
env.GetNPCBlackboard = function (_, key) return player.blackboard[key] end
env.GetUIRelation = function (faction) assert(type(faction) == "string") return 7 end
env.GetComponentData = function () return false end
env.GetCurRealTime = function () return 1 end
env.RegisterEvent = function (name, f) handlers[name] = f end
env.OpenMenu = function (name, param) opened[#opened + 1] = name; env.asked = { name, param } end
env.GetMenuParameters2 = function () return env.asked[1], env.asked[2] end
env.AddUITriggeredEvent = function (screen, control) log("event", screen, control) end
env.View = { hasMenu = function () return false end, registerMenu = function (_, _, cb, descriptor) return descriptor end, unregisterMenu = function () end, reregisterMenu = function () end }
env.getElement = function () return {} end
env.IsValidWidgetElement = function () return false end
-- what the engine creates is only counted; a name no engine function has is a mistake
setmetatable(env, { __index = function (_, name)
    if _G[name] ~= nil then return _G[name] end
    if name:match("^Create") or name:match("^[Ss]et") or name:match("^[Rr]egister") or name:match("^[Uu]nregister") or name:match("^Remove")
        or name:match("^Play") or name:match("^Display") or name:match("^Close") or name:match("^Get") or name:match("^Is") or name:match("^Clear") or name:match("^Hide") or name:match("^Return") or name:match("^Abort") then
        return function (...) log(name, ...) return {} end
    end
end })
function run(name, code) return setfenv(assert(loadstring(code, "@" .. name)), env)() end
function environment() return env end
"""

DRIVE = r"""
local env = environment()
local said = {}
local function say(s) said[#said + 1] = s end
local function show(name)
    env.asked = { name, { 0, 0 } }
    local menu
    for _, m in ipairs(env.Menus) do if m.name == name then menu = m end end
    assert(menu, "not registered: " .. name)
    menu.param = { 0, 0 }
    menu.onShowMenu()
    menu.onUpdate()
    return menu
end
for _, m in ipairs(env.Menus) do
    if m.x4kit then
        local menu = show(m.name)
        local buttons, rows = 0, 0
        for _, content in ipairs(menu.frame.content) do
            for _, row in ipairs(content.rows or {}) do
                rows = rows + 1
                for col = 1, #row do
                    if row[col].type == "button" and row[col].handlers.onClick then buttons = buttons + 1 end
                end
            end
        end
        say(m.name .. ": " .. #menu.frame.content .. " tables, " .. rows .. " rows, " .. buttons .. " buttons")
        for i = 1, #m.x4kit.rows do
            local def = m.x4kit.rows[i]
            if def.type == "button" then
                menu = show(m.name)
                local main = menu.frame.content[#menu.frame.content]
                local cell = main.rows[i + 1][1]
                local active = cell.properties.active
                if type(active) == "function" then active = active(cell) end
                local before, went = #calls, #opened
                cell.handlers.onClick()
                local did = opened[went + 1] and ("opens " .. opened[went + 1]) or "closes"
                for k = before + 1, #calls do
                    if calls[k][1] == "event" and calls[k][3] ~= "menu_close" then did = "event " .. calls[k][2] .. " / " .. calls[k][3] end
                end
                say("  " .. (def.id or "?") .. " active=" .. tostring(active) .. " -> " .. did)
            end
        end
    end
end
for _, e in ipairs(env.Helper.topLevelMenus) do if e.id == "x4kit_menus" then say("bar: " .. e.name .. " [" .. e.icon .. "] -> " .. e.menu) end end
say("entries in the bar: " .. #env.Helper.topLevelMenus)
return table.concat(said, "\n")
"""


def main():
    cli, projects = str(Path(sys.argv[1]).resolve()), [Path(p) for p in sys.argv[2:]]
    args = [cli] + [a for p in projects for a in ("--project", str(p))]

    def cat(path, *how):
        return subprocess.run(args + ["cat", path, *how], capture_output=True, check=True).stdout

    colours = set(re.findall(r'<mapping id="([^"]+)"', cat("libraries/colors.xml").decode("utf-8")))
    pages = {}
    for page, body in re.findall(r'<page id="(\d+)"[^>]*>(.*?)</page>', cat("t/0001-l044.xml").decode("utf-8"), re.S):
        for tid, words in re.findall(r'<t id="(\d+)"[^>]*>(.*?)</t>', body, re.S):
            pages[int(page), int(tid)] = words
    lua = LuaRuntime(unpack_returned_tuples=True)
    lua.execute(STUBS, lambda page, tid: pages.get((int(page), int(tid))), lua.table_from({c: True for c in colours}), lua.eval('require("ffi")'))
    run = lua.globals().run
    run("helper.lua", cat("ui/addons/ego_detailmonitorhelper/helper.lua", "--raw").decode("utf-8-sig").replace("\r\n", "\n"))
    known = len(lua.globals().errors)
    for p in projects:
        run(p.name, (p / "ui/x4kit_menus.lua").read_text(encoding="utf-8"))
    print(lua.execute(DRIVE))
    errors = list(lua.globals().errors.values())[known:]
    for e in errors:
        print("ERROR", e)
    if errors:
        sys.exit(1)
    print("all good")


if __name__ == "__main__":
    main()
