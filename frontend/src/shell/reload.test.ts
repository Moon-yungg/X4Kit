import { beforeEach, describe, expect, it, vi } from "vitest";

const host = vi.hoisted(() => ({ begun: 0, tell: (_: unknown) => {} }));
vi.mock("../bridge", () => ({ on: (_: string, l: (g: unknown) => void) => ((host.tell = l), () => {}), begunLoad: () => host.begun }));
import { isWorking, reading, untilReloaded } from "./reload";
const pause = () => new Promise((r) => setTimeout(r, 5));

describe("a change the host writes at once", () => {
  beforeEach(() => host.tell({ state: "ready", generation: host.begun }));
  it("is done when the page has read the load it began", async () => {
    let done = false, answer: () => void = () => {};
    const load = host.begun + 2;
    const all = untilReloaded("a", async () => ((host.begun = load), "x")).then((r) => ((done = true), r));
    await pause();
    expect([done, isWorking("a")]).toEqual([false, true]);
    host.tell({ state: "ready", generation: load - 1 });  // (an older load)
    host.tell({ state: "loading", generation: load });
    await pause();
    expect(done).toBe(false);
    host.tell({ state: "ready", generation: load });
    void reading("a", new Promise<void>((r) => (answer = r)));
    await pause();
    expect(done).toBe(false);
    answer();
    expect(await all).toBe("x");
    expect(isWorking("a")).toBe(false);
  });
  it("does not wait when nothing was written", async () => {
    expect(await untilReloaded("a", async () => 1)).toBe(1);
  });
  it("ends with the host's refusal, after the load it may have begun", async () => {
    let over = false;
    const all = untilReloaded("a", () => ((host.begun += 1), Promise.reject(new Error("no")))).finally(() => (over = true));
    all.catch(() => {});
    await pause();
    expect(over).toBe(false);
    host.tell({ state: "error", generation: host.begun });
    await expect(all).rejects.toThrow("no");
    expect(isWorking("a")).toBe(false);
  });
});
