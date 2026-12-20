#!/usr/bin/env python3
"""Place vector A5 PDF pages onto duplex A4 sheets using the portable planner."""
import argparse
import json
from pathlib import Path
import subprocess

from pypdf import PdfReader, PdfWriter, Transformation

MODULE = Path(__file__).resolve().parents[1] / 'booklet.ts'
MM = 72 / 25.4


def plan(count):
    js = "import {bookletSides} from './booklet.ts'; console.log(JSON.stringify(bookletSides(Number(process.argv[1]))))"
    result = subprocess.run(['node', '--experimental-strip-types', '--input-type=module', '-e', js, str(count)],
                            cwd=MODULE.parent, check=True, stdout=subprocess.PIPE, text=True)
    sides = json.loads(result.stdout)
    if not sides:
        raise ValueError('Choose a document with 1 to 2048 pages')
    return {'pages': count, 'sheets': len(sides) // 2, 'blanks': 2 * len(sides) - count,
            'sides': [[n or None for n in pair] for pair in sides]}


def impose(source, target, mapping=None):
    paths = [p.resolve() for p in (source, target, mapping) if p is not None]
    if len(set(paths)) != len(paths):
        raise ValueError('Use different files for the source, output and sheet map')
    reader = PdfReader(source)
    order = plan(len(reader.pages))
    writer = PdfWriter()
    width, height = 297 * MM, 210 * MM
    for pair in order['sides']:
        side = writer.add_blank_page(width, height)
        for column, number in enumerate(pair):
            if number is None:
                continue
            leaf = reader.pages[number - 1]
            if leaf.rotation:
                leaf.transfer_rotation_to_content()
            box = leaf.cropbox
            w, h = float(box.width), float(box.height)
            if abs(w / MM - 148.5) > 1.5 or abs(h / MM - 210) > 1.5 or leaf.user_unit != 1:
                raise ValueError(f'Page {number} must be portrait A5')
            scale = min(width / (2 * w), height / h)
            x = column * width / 2 + (width / 2 - w * scale) / 2
            y = (height - h * scale) / 2
            # Print marks stay as vector content. Link hotspots belong only to the reader PDF.
            leaf.pop('/Annots', None)
            move = Transformation().translate(-float(box.left), -float(box.bottom)).scale(scale).translate(x, y)
            side.merge_transformed_page(leaf, move)
        side.compress_content_streams()
    writer.write(target)
    if mapping is not None:
        mapping.write_text(json.dumps(order, indent=2) + '\n', encoding='utf-8')
    return order


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--map', type=Path, dest='mapping')
    args = parser.parse_args()
    try:
        impose(args.source, args.output, args.mapping)
    except (ValueError, OSError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
