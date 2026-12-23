"""Talks to `x4kit-cli mcp` as an AI program does: a check of the protocol and of every reading tool.

    python scripts/mcp_try.py <x4kit-cli.exe> [--data <folder>] [--write <new folder>]

--write makes a mod in that new folder and tries the writing tools on it; without it nothing is written. --data as for
X4Kit.exe: with the folder of an editor started for a test, the calls go into its window.
"""
import argparse
import json
import os
import subprocess
import sys
import time


class Client:
    def __init__(self, exe, args):
        self.p = subprocess.Popen([os.path.abspath(exe), "mcp", *args], stdin=subprocess.PIPE, stdout=subprocess.PIPE, encoding="utf-8")
        self.n = 0

    def ask(self, method, params=None):
        self.n += 1
        self.p.stdin.write(json.dumps({"jsonrpc": "2.0", "id": self.n, "method": method, "params": params or {}}) + "\n")
        self.p.stdin.flush()
        reply = json.loads(self.p.stdout.readline())
        assert reply["id"] == self.n, reply
        return reply

    def tool(self, name, /, fails=False, **args):
        start = time.time()
        reply = self.ask("tools/call", {"name": name, "arguments": args})
        r = reply["result"]
        text = r["content"][0].get("text", "(picture)")
        ok = bool(r.get("isError")) == fails
        print(f"{'ok  ' if ok else 'BAD '} {name:18} {time.time() - start:5.2f} s  {len(text):6}  {text[:150]!r}")
        self.bad += not ok
        try:
            return json.loads(text)
        except ValueError:
            return text

    bad = 0


def main():
    a = argparse.ArgumentParser()
    a.add_argument("exe")
    a.add_argument("--data")
    a.add_argument("--write")
    a = a.parse_args()
    c = Client(a.exe, ["--data", a.data] if a.data else ["--alone"])
    hello = c.ask("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}, "clientInfo": {"name": "try", "version": "1"}})["result"]
    c.p.stdin.write('{"jsonrpc":"2.0","method":"notifications/initialized"}\n')
    tools = c.ask("tools/list")["result"]["tools"]
    print(hello["serverInfo"], hello["protocolVersion"], len(tools), "tools,", len(json.dumps(tools)), "characters")
    assert c.ask("nonsense")["error"]["code"] == -32601

    c.tool("x4_status")
    c.tool("find", text="Hull Parts")
    c.tool("entity_kinds")
    c.tool("entity_kinds", kind="ware")
    c.tool("entity_list", kind="ship", find="Elite", lang=49)
    c.tool("entity_get", kind="ware", id="hullparts")
    c.tool("entity_get", kind="ware", id="nonsense", fails=True)
    c.tool("entity_table", kind="ware", fields=["price_average", "volume"], sort="-price_average", limit=5)
    missions = c.tool("mission_list", limit=5)
    c.tool("mission_get", id=missions["rows"][0]["id"])
    c.tool("mission_blocks")
    c.tool("script_list", find="setup", limit=5)
    c.tool("script_read", id="md/setup.xml", lines=10)
    c.tool("script_elements", path=["mdscript", "cues", "cue", "conditions"], find="research")
    c.tool("used_in_scripts", kind="ware", id="energycells")
    c.tool("model_templates", kind="module", limit=3)
    c.tool("text_search", text="Kha'ak", limit=3)
    c.tool("file_search", text="libraries/wares", limit=3)
    c.tool("file_read", path="libraries/wares.xml", find='id="hullparts"')
    c.tool("game_picture", name="ware_hullparts")
    c.tool("x4_methods", find="map")
    c.tool("x4_query", method="map.get", part="clusters", find="Argon", limit=1)
    c.tool("x4_query", method="map.addGate", fails=True)
    c.tool("x4_call", method="dialog.pickFile", fails=True)
    if a.write:
        c.tool("mod_new", folder=a.write, id="mcp_try", name="MCP try", author="x4kit")
        c.tool("entity_save", kind="ware", id="hullparts", changes={"price_average": 250}, preview=True)
        c.tool("entity_save", kind="ware", id="hullparts", changes={"price_average": 250})
        c.tool("entity_get", kind="ware", id="hullparts")
        c.tool("entity_duplicate", kind="research", id="research_module_defence", new_id="research_mcp_try", name="Tried by MCP")
        c.tool("entity_save", kind="research", id="research_mcp_try", changes={"needs": [{"ware": "research_seta"}], "cost": [{"ware": "energycells", "amount": 10}], "time": 60})
        c.tool("entity_get", kind="research", id="research_mcp_try")
        c.tool("mission_create", file="mcp_mission", values={}, steps=[], fails=True)
        script = c.tool("script_create", file="mcp_script", start="start")["id"]
        c.tool("script_read", id=script)
        c.tool("script_write", id=script, old="<actions>", new="<actions><no_such_thing/>", fails=True)
        c.tool("script_write", id=script, old="<actions>", new='<actions><show_help custom="\'Hello\'"/>')
        c.tool("file_write", path="libraries/wares.xml", old='id="energycells"', new='id="energycells"', preview=True)
        c.tool("mod_changes")
        c.tool("mod_check")
        c.tool("entity_revert", kind="ware", id="hullparts")
        c.tool("mod_changes")
    if a.data:
        c.tool("editor_open", kind="ware", id="hullparts")
        time.sleep(2)
        c.tool("editor_look")
        c.tool("editor_open", page="nonsense:1", fails=True)
    c.p.stdin.close()
    c.p.wait(20)
    print("all good" if not c.bad else f"{c.bad} BAD")
    return bool(c.bad)


if __name__ == "__main__":
    sys.exit(main())
