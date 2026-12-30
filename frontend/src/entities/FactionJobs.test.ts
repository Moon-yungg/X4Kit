import { expect, test } from "vitest";
import { jobsOf } from "./FactionJobs";

test("a faction's page shows its own jobs only, by name", () => {
  const row = (id: string, name: string, faction: string | null, count: string | null = null) => ({ summary: { id, name }, values: [faction && { text: faction }, "Patrol", "ship_s", count] });
  const table = { rows: [row("b", "Watch", "argon", "7"), row("c", "Trader", "teladi"), row("a", "Guard", "argon"), row("d", "None", null)] };
  expect(jobsOf(table, "argon")).toEqual([{ id: "a", name: "Guard", order: "Patrol", size: "ship_s", count: "" }, { id: "b", name: "Watch", order: "Patrol", size: "ship_s", count: "7" }]);
  expect(jobsOf(table, "xenon")).toEqual([]);
});
