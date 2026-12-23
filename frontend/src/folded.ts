// A text as searches compare it: lower case, and every Turkish i as one (plain lower case turns \u0130 into two characters and
// keeps \u0131 apart, so that "istasyon" would not find "\u0130stasyon"); soft hyphens go, too. The core: x4::folded
export const folded = (text: string): string => text.toLowerCase().replace(/[\u0307\u00AD]/g, "").replace(/\u0131/g, "i");
