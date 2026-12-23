import { expect, it } from "vitest";
import { HostError } from "./bridge";
import { setCatalog } from "./i18n";

it("says a refusal in the page's language, with whose it is when several were saved", () => {
  setCatalog({ "There is no NPC %1.": "Es gibt keinen NPC %1." });
  const text = "There is no NPC %1.", args = ["x"];
  expect(new HostError({ message: "There is no NPC x.", text, args }).message).toBe("Es gibt keinen NPC x.");
  expect(new HostError({ message: "Ore: price: ...", text, args, about: "Ore: price" })).toMatchObject({ message: "Ore: Es gibt keinen NPC x.", about: "Ore: price" });
  expect(new HostError({ message: "plain" }).message).toBe("plain");
  setCatalog({});
});
