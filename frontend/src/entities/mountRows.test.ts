import { describe, expect, it, test } from "vitest";
import { byLabel, gunOf, slotLabels, type Slots } from "../equipment";
import { fittedAsOne, alignedWith, broughtBack, canGo, goneRows, groupsFor, grouped, likePlaces, mountKind, offersFor, oversized, partnerOf, placed, placedTogether, placesAt, sizesFor, tagsFor, takes, taking, without } from "./mountRows";
import { readAngles, rotate, rotationOf, standingOn } from "../angles";
import { textValue, type Row } from "./model";

const row = (name: string, tags: string, x: string, y = "2", z = "30"): Row => ({ name: { text: name }, tags: { text: tags }, x: { text: x }, y: { text: y }, z: { text: z } });

test("a place's twin stands on the other side", () => {
  const rows = [row("a", "turret medium", "10"), row("b", "turret medium", "-10.05"), row("c", "shield medium", "-10"), row("d", "turret large", "0"), row("e", "weapon", "4")];
  expect(partnerOf(rows[0], rows)).toBe(rows[1]);
  expect(partnerOf(rows[1], rows)).toBe(rows[0]);
  expect(partnerOf(rows[2], rows)).toBeUndefined();
  expect(partnerOf(rows[3], rows)).toBeUndefined();
  expect(partnerOf(rows[4], rows)).toBeUndefined();
  expect(mountKind(rows[2])).toBe("shield");
});

test("an empty place shows the range of the first gun on sale that fits", () => {
  const range = { turns: true, tilts: true };
  const item = (macro: string, sold: boolean, r: typeof range | null) => ({ macro, name: macro, icon: "", sold, range: r });
  const slot = (name: string, macro: string) => ({ name, kind: "turret" as const, size: "medium", group: "", macro, fits: 0 });
  const data: Slots = { macro: "s", loadout: "", slots: [slot("con_1", ""), slot("con_2", "Story")], fits: [[0, 1, 2]], items: [item("story", false, range), item("dumb", true, null), item("beam", true, range)] };
  expect(gunOf(data, "CON_1", {})?.macro).toBe("beam");
  expect(gunOf(data, "con_2", {})?.macro).toBe("story");
  expect(gunOf(data, "con_1", { con_1: "dumb" })?.macro).toBe("dumb");
  expect(gunOf(data, "con_9", {})).toBeNull();
});

test("slots are named as a person says them", () => {
  const slot = (name: string, kind: string, size: string) => ({ name, kind, size });
  const slots = [
    slot("con_turret_laser_l_10", "turret", "large"), slot("con_turret_laser_l_02", "turret", "large"), slot("con_turret_L02", "turret", "medium"), slot("con_turret_tf", "turret", "medium"),
    slot("con_shieldgenerator_l_01", "shield", "large"), slot("con_shield", "shield", "small"), slot("con_missilelauncher_01", "weapon", "medium"), slot("connection_turret_large_xe01", "turret", "large"),
    slot("con_engine_01", "engine", "small"), slot("con_engine_1", "engine", "small"),
  ];
  const labels = slotLabels(slots);
  expect([...labels.values()]).toEqual(["Turret L 10", "Turret L 2", "Turret M left 2", "Turret M top front", "Shield L 1", "Shield S", "Missile launcher M 1", "Turret L 1", "Engine S 1 (con_engine_01)", "Engine S 1 (con_engine_1)"]);
  expect(byLabel(slots.slice(0, 2), labels).map((s) => s.name)).toEqual(["con_turret_laser_l_02", "con_turret_laser_l_10"]);
});

describe("a new place", () => {
  const cell = (text: string) => ({ text });
  const row = (name: string, tags: string, group: string, x: number, y: number, z: number) => ({ name: cell(name), tags: cell(tags), group: cell(group), x: cell(String(x)), y: cell(String(y)), z: cell(String(z)), turn: cell("0 0 0") });
  const medium = "turret medium standard missile hittable  combat ";
  const large = [row("con_turret_01", medium, "group_l ", -50, 10, 0), row("con_turret_02", medium, "group_r ", 50, 10, 0), row("con_weapon_01", "weapon large arg_destroyer_01", "", 0, 0, 90), row("con_engine_01", "engine large standard", "group_engines", 0, 0, -90)];
  it("stands on the hull and looks ahead", () => {
    for (const n of [[0, 1, 0], [1, 0, 0], [-1, 0, 0], [0, -1, 0], [0.6, 0.64, 0.48], [0, 0, 1], [0, 0, -1]] as const) {
      const q = rotationOf(standingOn(n)), up = rotate(q, [0, 1, 0]), front = rotate(q, [0, 0, 1]);
      up.forEach((v, i) => expect(v).toBeCloseTo(n[i], 3));
      if (Math.abs(n[2]) < 0.9) expect(front[2]).toBeGreaterThan(0.5);
    }
  });
  it("takes what fits from its neighbours, and joins the nearest group on each side", () => {
    const made = placesAt("turret", "medium", large, { at: [-40, 12, 30], normal: [-0.6, 0.8, 0] }, true);
    expect(made.map((r) => r.name.text)).toEqual(["con_x4kit_turret_01", "con_x4kit_turret_02"]);
    expect(made.map((r) => r.group.text)).toEqual(["group_l", "group_r"]);
    expect(made.map((r) => r.x.text)).toEqual(["-40", "40"]);
    expect(made[0].tags.text).toBe("turret medium standard missile hittable combat");
    expect(rotate(rotationOf(readAngles(made[1].turn.text)), [0, 1, 0])[0]).toBeCloseTo(0.6, 2);
    expect(partnerOf(made[0], made)).toBe(made[1]);
  });
  it("is one in the middle, and gets a group of its own where none is like it", () => {
    const made = placesAt("turret", "large", large, { at: [0.1, 20, 40], normal: [0, 1, 0] }, true);
    expect(made).toHaveLength(1);
    expect([made[0].x.text, made[0].group.text]).toEqual(["0", "group_x4kit_01"]);
    expect(groupsFor(made[0], [...large, made[0]])).toEqual([]);
    expect(tagsFor("weapon", "large", large, [0, 0, 0])).toBe("weapon large arg_destroyer_01");
  });
  it("goes with a shield of its own", () => {
    const shielded = [...large, row("con_shield_01", "shield medium standard hittable", "group_l", -45, 10, 0)];
    const turret = placesAt("turret", "large", shielded, { at: [0, 20, 40], normal: [0, 1, 0] }, false)[0], rows = [...shielded, turret];
    // set down beside it, the shield is the new turret's; beside the game's own turrets it joins the shields there
    const beside = placesAt("shield", "medium", rows, { at: [2, 20, 40], normal: [0, 1, 0] }, false)[0];
    expect(beside.group.text).toBe("group_x4kit_01");
    expect(placesAt("shield", "medium", rows, { at: [-49, 10, 0], normal: [0, 1, 0] }, false)[0].group.text).toBe("group_l");
    // it may join turrets and engines without a shield, a turret only like turrets or shields alone
    expect(groupsFor(beside, [...rows, beside])).toEqual(["group_l", "group_x4kit_01", "group_r", "group_engines"]);
    expect(groupsFor(turret, [...rows, beside])).toEqual(["group_x4kit_01"]);
    // what the turret takes is changed: the shield stays with it
    expect(taking([...rows, beside], turret, "turret large advanced", false).find((r) => r.name?.text === turret.name?.text)?.group?.text).toBe("group_x4kit_01");
  });
  it("changes its group on both sides", () => {
    const two = placesAt("shield", "medium", large, { at: [-40, 12, 30], normal: [0, 1, 0] }, true), rows = [...large, ...two];
    const of = (list: Row[]) => list.slice(-2).map((r) => r.group?.text);
    const joined = grouped(rows, two[0], "group_l", true);
    expect(of(joined)).toEqual(["group_l", "group_r"]);
    expect(of(grouped(joined, joined.at(-2)!, "", true))).toEqual(["group_x4kit_01", "group_x4kit_02"]);
    expect(of(grouped(joined, joined.at(-2)!, "", false))).toEqual(["group_x4kit_01", "group_r"]);
  });
  it("has no group on a small ship", () => {
    const small = [row("con_weapon_01", "weapon small combat advanced symmetry symmetry_1 symmetry_left platformcollision", "", -2, 0, 1), row("con_shield_01", "shield small advanced", "", 0, 1, 0)];
    const [r] = placesAt("weapon", "small", small, { at: [-1, 0, 2], normal: [0, 1, 0] }, true);
    expect([r.tags.text, r.group.text]).toEqual(["weapon small combat advanced", ""]);
    // its gun reaches below the point it is fixed at, so that stands off the hull
    expect(r.y.text).toBe("0.3");
    expect(placesAt("turret", "medium", small, { at: [2, 1, 0], normal: [1, 0, 0] }, false)[0].x.text).toBe("4.7");
    expect(tagsFor("turret", "medium", small, [0, 0, 0]).split(" ").sort()).toEqual(["advanced", "combat", "medium", "turret", "unhittable"]);
    expect(sizesFor("engine", small)).toEqual([]);
  });
  it("moves and turns with its twin", () => {
    const [a, b] = placesAt("turret", "medium", large, { at: [-40, 12, 30], normal: [0, 1, 0] }, true), rows = [...large, a, b];
    const next = placed(rows, a, { at: [-42, 13, 31], turn: [10, 0, 5] }, true);
    expect(["x", "y", "z", "turn"].map((k) => next.at(-1)![k].text)).toEqual(["42", "13", "31", "-10 0 -5"]);
    expect(placed(rows, a, { at: [-42, 13, 31] }, false).at(-1)).toBe(b);
    // so do the game's own
    const game = placed(rows, large[0], { at: [-51, 0, 0], turn: [90, 0, 0] }, true);
    expect([game[0].x.text, game[1].x.text, game[0].turn.text, game[1].turn.text]).toEqual(["-51", "51", "90 0 0", "-90 0 0"]);
  });
});

describe("what a new place takes", () => {
  // as the Star Wars mod has it: every gun asks for a tag of its own, and the ship's places say "component"
  const gear = [
    { macro: "rg9", name: "RG9", tags: "component weapon small rg9" }, { macro: "hm6", name: "HM-6", tags: "component weapon small hm6" },
    { macro: "odd", name: "Odd", tags: "component turret medium quad symmetry_1" },  // (one of the mod's asks for that, too)
    { macro: "torpedo", name: "Torpedo", tags: "component weapon small missile" }, { macro: "quad", name: "Quad", tags: "component turret medium quad " }, { macro: "dual", name: "Dual", tags: "component turret medium dual" },
  ];
  const at = (name: string, tags: string, x: number): Row => ({ ...row(name, tags, String(x), "0", "2"), group: { text: "" } });
  const ship = [at("con_weapon_01", "component weapon small rg9 symmetry_1 symmetry_right", 2), at("con_weapon_02", "component weapon small rg9 symmetry_1 symmetry_left", -2), at("con_weapon_03", "component weapon small hm6 symmetry_2", 1)];
  const names = (tags: string) => takes(tags, gear).map((g) => g.name);
  it("follows the nearest place, and takes all that is sold where no usual words fit", () => {
    expect(names(tagsFor("weapon", "small", ship, [2.2, 0, 2], gear))).toEqual(["RG9"]);
    expect(names(tagsFor("weapon", "small", ship, [0.9, 0, 2], gear))).toEqual(["HM-6"]);
    expect(names(tagsFor("turret", "medium", ship, [0, 1, 0], gear))).toEqual(["Odd", "Quad", "Dual"]);
    expect(placesAt("turret", "medium", ship, { at: [2, 1, 0], normal: [0, 1, 0] }, true, gear).map((r) => names(r.tags.text).length)).toEqual([3, 3]);
    expect(sizesFor("turret", ship, gear)).toEqual(["medium"]);
  });
  it("takes launchers only when that is chosen: the game fits all places that do as one", () => {
    const sold = [{ macro: "pulse", name: "Pulse", tags: "component weapon small combat advanced" }, { macro: "beam", name: "Beam", tags: "component weapon small mining advanced" },
      { macro: "pod", name: "Pod", tags: "component weapon small missile advanced" }];
    const may = (rows: Row[]) => takes(tagsFor("weapon", "small", rows, [0, 0, 0], sold), sold).map((g) => g.macro);
    const launcher = at("con_weapon_01", "weapon small missile advanced", 0), gun = at("con_weapon_02", "weapon small combat advanced", 9);
    expect(may([])).toEqual(["pulse"]);
    expect(may([launcher])).toEqual(["pulse"]);  // (next to a launcher of the ship's, too)
    expect(may([launcher, gun])).toEqual(["pulse"]);
    expect(may([at("con_x4kit_weapon_01", "weapon small missile combat advanced", 0)])).toEqual(["pulse"]);
    const offers = offersFor("weapon", "small", sold);
    expect([offers.all, offers.guns].map((o) => o!.gear.map((g) => g.macro))).toEqual([["pulse", "beam", "pod"], ["pulse", "beam"]]);
    expect(offersFor("weapon", "small", sold.slice(0, 2)).guns).toBeNull();
    expect(fittedAsOne([launcher, gun]).length).toBe(1);
  });
  it("takes any main gun, whichever ship it was made for", () => {
    const guns = [
      { macro: "arg", name: "Argon main gun", tags: "arg_destroyer_01 component large weapon " }, { macro: "bor", name: "Boron main gun", tags: "advanced component large weapon " },
      { macro: "kha", name: "Kha'ak beam", tags: "combat component large mandatory ship_kha_l_destroyer_01 weapon" },
    ];
    const hull = [at("con_turret_01", "turret medium standard", 9)], both = placesAt("weapon", "large", hull, { at: [5, 0, 40], normal: [0, 1, 0] }, true, guns);
    expect(sizesFor("weapon", hull, guns)).toEqual(["large"]);
    expect(sizesFor("weapon", hull)).toEqual(["small", "medium"]);  // (nothing known yet of what is sold)
    expect(both.map((r) => takes(r.tags.text, guns).map((g) => g.macro))).toEqual([["arg", "bor"], ["arg", "bor"]]);
    expect(both.map((r) => r.group.text)).toEqual(["", ""]);
    expect([both[0].x.text, both[0].y.text]).toEqual(["5", "7.5"]);  // (they reach that far below their fixing point)
    // beside a gun of the ship's own it follows that, and can be opened to the others
    const own = [...hull, at("con_weapon_01", "weapon large arg_destroyer_01 symmetry_1", 5)], rows = [...own, ...placesAt("weapon", "large", own, { at: [5, 0, 40], normal: [0, 1, 0] }, false, guns)];
    expect(takes(rows[2].tags.text, guns).map((g) => g.macro)).toEqual(["arg"]);
    expect(taking(rows, rows[2], offersFor("weapon", "large", guns).all!.tags, false)[2].tags.text.split(" ").sort()).toEqual(["advanced", "arg_destroyer_01", "large", "weapon"]);
  });
  it("says which sizes are made for larger ships", () => {
    const small = [at("con_weapon_01", "weapon small", 2)], big = (group: string, rows = small) => ["small", "medium", "large", "extralarge"].filter((s) => oversized("weapon", s, rows, group));
    expect(big("Small (S)")).toEqual(["medium", "large", "extralarge"]);
    expect(big("Large (L)")).toEqual(["extralarge"]);
    expect([big("Very large (XL)"), big("Other"), big("")]).toEqual([[], [], []]);
    // what the ship has by itself fits, what was added to it proves nothing
    expect(big("Small (S)", [...small, at("con_weapon_02", "weapon large", 0)])).toEqual(["extralarge"]);
    expect(big("Large (L)", [...small, at("con_x4kit_weapon_01", "weapon extralarge", 0)])).toEqual(["extralarge"]);
    expect(sizesFor("weapon", small, [{ macro: "xl", name: "XL", tags: "component weapon extralarge mine" }])).toEqual(["small", "extralarge"]);
  });
  it("can be made to take other things, with its twin", () => {
    const rows = [...ship, ...placesAt("weapon", "small", ship, { at: [2.2, 0, 3], normal: [0, 1, 0] }, true, gear)];
    const { all, each } = offersFor("weapon", "small", gear);
    expect(each.map((o) => o.gear.map((g) => g.name))).toEqual([["RG9"], ["HM-6"], ["Torpedo"]]);
    const next = taking(rows, rows[3], all!.tags, true);
    expect(next.slice(3).map((r) => names(r.tags.text))).toEqual([["RG9", "HM-6", "Torpedo"], ["RG9", "HM-6", "Torpedo"]]);
    expect(taking(rows, rows[0], all!.tags, true)).toEqual(rows);  // the ship's own stay
    expect(names(taking(rows, rows[3], each[1].tags, false)[4].tags.text)).toEqual(["RG9"]);
  });
});

describe("several places at once", () => {
  const turret = (name: string, x: string, turn: string, z = "30"): Row => ({ ...row(name, "turret medium", x, "2", z), turn: { text: turn } });
  const turned = (rows: Row[]) => rows.map((r) => r.turn?.text);
  const ship = [turret("a", "10", "0 0 0"), turret("b", "-10", "0 0 0"), turret("c", "12", "90 0 0", "60"), turret("d", "-12", "-90 0 0", "60"), turret("e", "0", "0 0 180", "0")];
  it("turn by the same angle, each from where it stood", () => {
    expect(turned(placedTogether(ship, ship[0], new Set(["c", "e"]), { turn: [30, 0, 0] }, false))).toEqual(["30 0 0", "0 0 0", "120 0 0", "-90 0 0", "30 0 180"]);
    expect(turned(placedTogether(ship, ship[0], new Set(["b"]), { turn: [30, 0, 0] }, false)).slice(0, 2)).toEqual(["30 0 0", "30 0 0"]);
  });
  it("turn mirrored on the other side, twins included", () => {
    const want = ["30 0 0", "-30 0 0", "120 0 0", "-120 0 0", "0 0 180"];
    for (const also of [["c"], ["d"], ["b", "c", "d"]]) expect(turned(placedTogether(ship, ship[0], new Set(also), { turn: [30, 0, 0] }, true)), also.join()).toEqual(want);
  });
  it("face alike, and move together", () => {
    expect(turned(alignedWith(ship, ship[2], new Set(["a", "e"]), true))).toEqual(["90 0 0", "-90 0 0", "90 0 0", "-90 0 0", "90 0 0"]);
    const own = [...ship, turret("con_x4kit_turret_01", "4", "0 0 0"), turret("con_x4kit_turret_02", "-7", "0 0 0", "9")];
    const next = placedTogether(own, own[5], new Set(["a", "con_x4kit_turret_02"]), { at: [5, 3, 30] }, true);
    expect(next.map((r) => r.x.text)).toEqual(["11", "-11", "12", "-12", "0", "5", "-8"]);
    expect(likePlaces(own, own[0])).toHaveLength(7);
  });
});

test("the game's places go with their twin and come back in the game's order", () => {
  const row = (name: string, tags: string, x: number): Row => ({ name: textValue(name), tags: textValue(tags), x: textValue(String(x)), y: textValue("0"), z: textValue("5") });
  const game = [row("a", "turret medium", -4), row("e", "engine medium", 0), row("b", "turret medium", 4)], own = row("con_x4kit_c", "turret medium", 9);
  const left = without([...game, own], game[0], true);
  expect(left.map((r) => r.name.text)).toEqual(["e", "con_x4kit_c"]);
  expect(goneRows(left, game).map((r) => r.name.text)).toEqual(["a", "b"]);
  expect(broughtBack(left, game, game[2], false).map((r) => r.name.text)).toEqual(["e", "b", "con_x4kit_c"]);
  expect(broughtBack(left, game, game[2], true)).toEqual([...game, own]);
  expect(goneRows(left, undefined)).toEqual([]);
  expect(canGo(game[1], game, true)).toBe(false);
  expect(canGo(game[0], game, true)).toBe(true);
});
