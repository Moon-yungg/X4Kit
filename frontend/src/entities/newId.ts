// An id for something new from what it is called: letters, digits and _, and none that is there already
export function idFrom(name: string, there: { id: string }[]): string {
  const plain = name.normalize("NFKD").replace(/[\u0300-\u036f]/g, "").toLowerCase().replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "") || "new";
  const taken = new Set(there.map((r) => r.id.toLowerCase()));
  let id = plain;
  for (let i = 2; taken.has(id); i++) id = `${plain}_${i}`;
  return id;
}

// Scripts write a faction as faction.<id>: it begins with a letter
export const factionId = (name: string, there: { id: string }[]) => {
  const id = idFrom(name, there);
  return /^[a-z]/.test(id) ? id : idFrom(`f ${name}`, there);
};

// What stands before the names of a faction's ships, three letters like the game's: the first of its words, else of the name
export function prefixFrom(name: string): string {
  const words = name.normalize("NFKD").replace(/[\u0300-\u036f]/g, "").toUpperCase().match(/[\p{L}\p{N}]+/gu) ?? [];
  const first = words.map((w) => w[0]).join("");
  return (words.length > 2 ? first : words.length === 2 ? words[0].slice(0, 2) + words[1][0] : (words[0] ?? "")).slice(0, 3);
}
