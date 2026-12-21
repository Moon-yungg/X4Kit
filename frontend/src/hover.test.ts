import { describe, expect, it } from "vitest";
import { wordAt } from "./CodeEditor";

// the word the code editor's hover asks the host about
describe("wordAt", () => {
  const line = '<ware id="energycells" name="{20201, 701}" macro="ship_arg_s_fighter_01_a_macro"/>';
  it("finds a text reference anywhere inside it", () => {
    expect(wordAt(line, line.indexOf("{20201") + 3)?.text).toBe("{20201, 701}");
  });
  it("finds a name", () => {
    expect(wordAt(line, line.indexOf("fighter"))?.text).toBe("ship_arg_s_fighter_01_a_macro");
  });
  it("ignores short words and punctuation", () => {
    expect(wordAt("<a b=\"x\"/>", 4)).toBeNull();
  });
});
