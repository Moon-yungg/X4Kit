import { expect, it } from "vitest";
import { sectorOf } from "./sectorOf";

it("finds the sector of a zone by its name", () => {
  expect(sectorOf("zone001_cluster_47_sector001_macro")).toBe("Cluster_47_Sector001_macro");
  expect(sectorOf("dg_ZO_c001_s002_z001_macro")).toBe("dg_SE_c001_s002_macro");
  expect(sectorOf("dg_se_cluster_01_s001_macro")).toBe("dg_se_cluster_01_s001_macro");
});
