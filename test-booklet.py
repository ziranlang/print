"""Exercise the CLI with distinct vector marks on real A5 pages."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from pypdf import PdfReader, PdfWriter
from pypdf.generic import DecodedStreamObject

from tools.booklet import MM, impose, plan


def source_pdf(path, count):
    writer = PdfWriter()
    for number in range(1, count + 1):
        page = writer.add_blank_page(148.5 * MM, 210 * MM)
        stream = DecodedStreamObject()
        stream.set_data(f'{number} 20 30 40 re f\n'.encode())
        page.replace_contents(stream)
    writer.write(path)


def sides(path):
    result = []
    for page in PdfReader(path).pages:
        stream = page.get_contents()
        result.append((tuple(page.mediabox), stream.get_data() if stream is not None else b''))
    return result


class BookletParts(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.source = self.root / 'input.pdf'
        self.target = self.root / 'zx01-booklet.pdf'
        self.mapping = self.root / 'map.json'

    def check_parts(self, count, fronts, backs):
        source_pdf(self.source, count)
        order = impose(self.source, self.target, self.mapping)
        self.assertEqual(order, plan(count))
        original = sides(self.target)
        sheet_map = self.mapping.read_bytes()
        self.assertEqual(json.loads(sheet_map), order)
        self.assertFalse(list(self.root.glob('zx01-booklet-*.pdf')))
        subprocess.run([sys.executable, Path(__file__).parent / 'tools/booklet.py', self.source,
                        self.target, '--map', self.mapping, '--parts'], check=True)
        self.assertEqual(sides(self.target), original)
        self.assertEqual(self.mapping.read_bytes(), sheet_map)
        self.assertIn(b'1 20 30 40 re', original[0][1])
        for name, indices in [('cover', [0, 1]), ('fronts', fronts), ('backs', backs)]:
            path = self.root / f'zx01-booklet-{name}.pdf'
            if indices:
                self.assertEqual(sides(path), [original[i] for i in indices])
            else:
                self.assertFalse(path.exists())

    def test_multiple(self):
        self.check_parts(16, [2, 4, 6], [3, 5, 7])

    def test_padded(self):
        self.check_parts(9, [2, 4], [3, 5])

    def test_single_with_blank_back(self):
        self.check_parts(1, [], [])
        self.assertEqual(sides(self.target)[1][1], b'')

    def test_stale_inner_file(self):
        source_pdf(self.source, 4)
        stale = self.root / 'zx01-booklet-backs.pdf'
        stale.write_bytes(b'previous run')
        with self.assertRaises(ValueError):
            impose(self.source, self.target, parts=True)
        self.assertFalse(self.target.exists())
        self.assertEqual(stale.read_bytes(), b'previous run')

    def test_collisions_before_writing(self):
        source_pdf(self.source, 8)
        cover = self.root / 'zx01-booklet-cover.pdf'
        with self.assertRaises(ValueError):
            impose(self.source, self.target, cover, parts=True)
        cover.hardlink_to(self.source)
        with self.assertRaises(ValueError):
            impose(self.source, self.target, parts=True)
        self.assertFalse(self.target.exists())
        self.assertEqual(len(PdfReader(self.source).pages), 8)


if __name__ == '__main__':
    unittest.main()
