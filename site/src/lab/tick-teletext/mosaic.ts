// Teletext block mosaics: each character cell is 2 x 3 blocks. A cell is 6 x 12 units (half as wide as a row is
// tall), so a block is 3 x 4. Separated blocks leave a gap on the left and at the bottom, as the real ones do.
export const BW = 3;
export const BH = 4;
const GAP = 0.75;

export interface Block {
  x: number;
  y: number;
  w: number;
  h: number;
  c: string;
}

/** Blocks for lit pixels at (col, row) in block units, each with a colour class. */
export function blocks(px: { col: number; row: number; c: string }[], separated: boolean): Block[] {
  return px.map(({ col, row, c }) => ({
    x: col * BW + (separated ? GAP : 0),
    y: row * BH,
    w: BW - (separated ? GAP : 0),
    h: BH - (separated ? GAP : 0),
    c,
  }));
}

/** A bitmap ("#" lit) as pixels, offset by `col` blocks, in colour class `c`. */
export function bitmap(rows: string[], col: number, c: string) {
  return rows.flatMap((line, row) => [...line].flatMap((ch, x) => (ch === "#" ? [{ col: col + x, row, c }] : [])));
}

// The COPE logo: 8 x 12 blocks a letter (4 x 4 cells).
export const LETTERS: Record<string, string[]> = {
  C: [
    "..######",
    ".#######",
    "###.....",
    "##......",
    "##......",
    "##......",
    "##......",
    "##......",
    "##......",
    "###.....",
    ".#######",
    "..######",
  ],
  O: [
    "..####..",
    ".######.",
    "###..###",
    "##....##",
    "##....##",
    "##....##",
    "##....##",
    "##....##",
    "##....##",
    "###..###",
    ".######.",
    "..####..",
  ],
  P: [
    "#######.",
    "########",
    "##....##",
    "##....##",
    "##....##",
    "########",
    "#######.",
    "##......",
    "##......",
    "##......",
    "##......",
    "##......",
  ],
  E: [
    "########",
    "########",
    "##......",
    "##......",
    "##......",
    "######..",
    "######..",
    "##......",
    "##......",
    "##......",
    "########",
    "########",
  ],
};
