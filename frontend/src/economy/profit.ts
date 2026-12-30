// What one unit of a ware is made of and what it brings (ProfitCard.tsx), at average prices
export interface Recipe { time: number; amount: number; workforce: number /* 0.37: so much more with all of it */; needs: { ware: string; amount: number }[] }
export interface Cost { ware: string; cost: number }  // for one unit made
export const costs = (r: Recipe, price: (ware: string) => number): Cost[] =>
  r.amount > 0 ? r.needs.map((n) => ({ ware: n.ware, cost: (n.amount * price(n.ware)) / r.amount })).filter((c) => c.cost > 0) : [];
// (the game cuts off the parts of a unit once per run: docs/ENTITIES.md)
export const perHour = (r: Recipe, workforce = 0) => (r.time > 0 ? (Math.trunc(r.amount * (1 + r.workforce * workforce) + 1e-6) * 3600) / r.time : 0);
export const hourly = (r: Recipe, price: number, cost: number) => (price - cost) * perHour(r);
// the average price that brings so much an hour, between the lowest and the highest
export const priceFor = (r: Recipe, cost: number, wanted: number, min: number, max: number) => Math.round(Math.max(min, Math.min(max, cost + wanted / (perHour(r) || 1))));
