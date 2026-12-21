// "a b" or, bracketed, "[a, b]" (a single word stays plain there)
export const splitTags = (text: string) => text.replace(/^\s*\[|\]\s*$/g, "").split(/[\s,]+/).filter(Boolean);
export const joinTags = (tags: string[], bracketed?: boolean) => (bracketed && tags.length > 1 ? `[${tags.join(", ")}]` : tags.join(" "));
