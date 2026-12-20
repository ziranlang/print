/**
 * Arrange a folded booklet, from the outside sheet to the centre.
 * Each pair is [left, right] in reading orientation, alternating front and
 * back. Page numbers start at 1. A zero marks an unprinted slot at the end
 * of the booklet. Turn landscape sheets over their short edge.
 */
export function bookletSides(pages: number): number[][] {
  const sides: number[][] = [];
  if (!(pages > 0 && pages <= 2048 && pages % 1 === 0)) return sides;
  const padded = pages + ((4 - (pages % 4)) % 4);
  for (let first = 1; first <= padded / 2; first += 2) {
    const last = padded + 1 - first;
    sides.push([last <= pages ? last : 0, first <= pages ? first : 0]);
    sides.push([first + 1 <= pages ? first + 1 : 0, last - 1 <= pages ? last - 1 : 0]);
  }
  return sides;
}
