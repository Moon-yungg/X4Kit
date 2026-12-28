// The galaxy's grid in map units (1 unit = 1000 km of game space, y down): flat-topped hexagons, neighbours two rows
// apart or one column and one row
export const COLUMN = 15, ROW = 8.66, RADIUS = 10;
const METRES = 1e6;

export interface Point { x: number; y: number }
export const toMap = (x: number, z: number): Point => ({ x: x / METRES, y: -z / METRES });
export const toGame = (p: Point) => ({ x: Math.round(p.x * METRES) + 0, z: Math.round(-p.y * METRES) + 0 });  // (+ 0: no -0)

// the cell a point lies in; a cell exists where column and row are both even or both odd
export function snap(p: Point): Point {
  const column = Math.round(p.x / COLUMN), row = Math.round(p.y / ROW);
  let best: Point = { x: 0, y: 0 }, distance = Infinity;
  for (let c = column - 1; c <= column + 1; c++)
    for (let r = row - 1; r <= row + 1; r++) {
      if ((c + r) % 2 !== 0) continue;
      const d = (c * COLUMN - p.x) ** 2 + (r * ROW - p.y) ** 2;
      if (d < distance) [best, distance] = [{ x: c * COLUMN, y: r * ROW }, d];
    }
  return best;
}
export const sameCell = (a: Point, b: Point) => Math.abs(a.x - b.x) < COLUMN / 2 && Math.abs(a.y - b.y) < ROW / 2;

export const hexagon = (r: number) =>
  [0, 60, 120, 180, 240, 300].map((a) => `${(r * Math.cos((a * Math.PI) / 180)).toFixed(3)},${(r * Math.sin((a * Math.PI) / 180)).toFixed(3)}`).join(" ");

// The border around cells that belong together, as an SVG path: of each cell the sides that lead to none of the others
export function border(cells: Point[]): string {
  const corner = (c: Point, k: number) => `${(c.x + RADIUS * Math.cos((k * Math.PI) / 3)).toFixed(3)} ${(c.y + RADIUS * Math.sin((k * Math.PI) / 3)).toFixed(3)}`;
  const sides = [[1, 1], [0, 2], [-1, 1], [-1, -1], [0, -2], [1, -1]];  // columns and rows to the neighbour behind each side
  return cells.flatMap((c) => sides.flatMap(([dx, dy], k) => {
    const next = { x: c.x + dx * COLUMN, y: c.y + dy * ROW };
    return cells.some((o) => sameCell(o, next)) ? [] : [`M${corner(c, k)}L${corner(c, k + 1)}`];
  })).join("");
}

// where a cluster's sectors are drawn in its cell: real distances differ by orders of magnitude, only directions matter
export function placeSectors(offsets: Point[]): { points: Point[]; radius: number } {
  const n = offsets.length;
  if (n < 2) return { points: offsets.map(() => ({ x: 0, y: 0 })), radius: RADIUS * 0.94 };
  const cx = offsets.reduce((s, p) => s + p.x, 0) / n, cy = offsets.reduce((s, p) => s + p.y, 0) / n;
  // evenly around the centre, in the order of the real directions
  const angle = offsets.map((p) => Math.atan2(p.y - cy, p.x - cx));
  const order = angle.map((_, i) => i).sort((a, b) => angle[a] - angle[b]);
  const points: Point[] = new Array(n);
  order.forEach((i, k) => {
    const a = angle[order[0]] + (k * 2 * Math.PI) / n;
    points[i] = { x: Math.cos(a) * RADIUS * 0.46, y: Math.sin(a) * RADIUS * 0.46 };
  });
  return { points, radius: RADIUS * (n <= 3 ? 0.42 : 0.3) };
}
