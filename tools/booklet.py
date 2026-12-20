#!/usr/bin/env python3
"""Place vector A5 PDF pages onto duplex A4 sheets using the portable planner."""
import argparse
import json
from pathlib import Path
import subprocess

from pypdf import PdfReader, PdfWriter, Transformation

MODULE = Path(__file__).resolve().parents[1] / 'booklet.ts'
MM = 72 / 25.4


def _layout(count):
    js = """
        import { bookletSides, bookletPartIndices } from './booklet.ts';
        const sides = bookletSides(Number(process.argv[1]));
        console.log(JSON.stringify([sides, bookletPartIndices(sides)]));
    """
    result = subprocess.run(['node', '--experimental-strip-types', '--input-type=module', '-e', js, str(count)],
                            cwd=MODULE.parent, check=True, stdout=subprocess.PIPE, text=True)
    sides, indices = json.loads(result.stdout)
    if not sides:
        raise ValueError('Choose a document with 1 to 2048 pages')
    return {'pages': count, 'sheets': len(sides) // 2, 'blanks': 2 * len(sides) - count,
            'sides': [[n or None for n in pair] for pair in sides]}, indices


def plan(count):
    return _layout(count)[0]


def impose(source, target, mapping=None, *, parts=False):
    outputs = {}
    if parts:
        for name in ('cover', 'fronts', 'backs'):
            outputs[name] = target.with_name(f'{target.stem}-{name}.pdf')
    paths = [p.resolve() for p in (source, target, mapping, *outputs.values()) if p is not None]
    existing = [p.stat() for p in paths if p.exists()]
    if len(set(paths)) != len(paths) or len({(s.st_dev, s.st_ino) for s in existing}) != len(existing):
        raise ValueError('Use different files for the source, output, parts and sheet map')
    reader = PdfReader(source)
    order, indices = _layout(len(reader.pages))
    for name, path in outputs.items():
        if not indices[name] and path.exists():
            raise ValueError(f'One sheet needs only a cover. Move the existing {path} first')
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
    for name, path in outputs.items():
        if indices[name]:
            part = PdfWriter()
            for index in indices[name]:
                part.add_page(writer.pages[index])
            part.write(path)
    if mapping is not None:
        mapping.write_text(json.dumps(order, indent=2) + '\n', encoding='utf-8')
    return order


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--map', type=Path, dest='mapping')
    parser.add_argument('--parts', action='store_true',
                        help='also write the cover and, for inner sheets, paired fronts and backs')
    args = parser.parse_args()
    try:
        impose(args.source, args.output, args.mapping, parts=args.parts)
    except (ValueError, OSError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
