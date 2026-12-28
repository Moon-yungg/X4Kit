// An id for something new from what it is called: letters, digits and _, and none that is there already
export function idFrom(name: string, there: { id: string }[]): string {
  const plain = name.normalize("NFKD").replace(/[\u0300-\u036f]/g, "").toLowerCase().replace(/[^a-z0-9]+/g, "_").replace(/^_+|_+$/g, "") || "new";
  const taken = new Set(there.map((r) => r.id.toLowerCase()));
  let id = plain;
  for (let i = 2; taken.has(id); i++) id = `${plain}_${i}`;
  return id;
}
