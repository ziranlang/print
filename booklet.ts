/**
 * Arrange a folded booklet, from the outside sheet to the centre.
 * Each pair is [left, right] in reading orientation, alternating front and
 * back. Page numbers start at 1. A zero marks an unprinted slot at the end
 * of the booklet. Turn landscape sheets over their short edge.
 */
export function bookletSides(pages: number): number[][] {
  const sides: number[][] = [];
  if (!(pages > 0 && pages <= 2048 && pages % 1 === 0)) {
    return sides;
  }
  const padded = pages + ((4 - (pages % 4)) % 4);
  for (let first = 1; first <= padded / 2; first += 2) {
    const last = padded + 1 - first;
    sides.push([last <= pages ? last : 0, first <= pages ? first : 0]);
    sides.push([first + 1 <= pages ? first + 1 : 0, last - 1 <= pages ? last - 1 : 0]);
  }
  return sides;
}

/** Zero-based indices into bookletSides. Each front pairs with the back at the same index. */
export function bookletPartIndices(sides: number[][]) {
  const cover = sides.length ? [0, 1] : [];
  const fronts: number[] = [];
  const backs: number[] = [];
  for (let i = 2; i < sides.length; i += 2) {
    fronts.push(i);
    backs.push(i + 1);
  }
  return { cover, fronts, backs };
}
