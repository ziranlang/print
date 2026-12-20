import assert from 'node:assert/strict';
import { bookletSides } from './booklet.ts';

for (const bad of [0, -1, 1.5, Number.NaN, Infinity, 2049]) {
  assert.deepEqual(bookletSides(bad), []);
}
assert.deepEqual(bookletSides(1), [[0, 1], [0, 0]]);
assert.deepEqual(bookletSides(5), [[0, 1], [2, 0], [0, 3], [4, 5]]);
assert.deepEqual(bookletSides(8), [[8, 1], [2, 7], [6, 3], [4, 5]]);
for (let pages = 1; pages <= 2048; pages++) {
  const sides = bookletSides(pages);
  assert.equal(sides.length, 2 * Math.ceil(pages / 4));
  // Unfold each sheet. Its right front and left back precede the inner
  // sheets. Its right back and left front close them in reverse sheet order.
  const bound = [];
  for (let i = 0; i < sides.length; i += 2) bound.push(sides[i][1], sides[i+1][0]);
  for (let i = sides.length - 2; i >= 0; i -= 2) bound.push(sides[i+1][1], sides[i][0]);
  for (let i = 0; i < bound.length; i++) assert.equal(bound[i], i < pages ? i + 1 : 0);
}
console.log('All 2,048 booklet lengths fold into reading order with blanks only at the end.');
