# Print

Use `bookletSides` to order pages for folding. It works offline and does not
load a printer. For an eight-page booklet, the first A4 sheet has pages 8 and
1 on its front, with 2 and 7 on its back. Print both sides at actual size,
turn on the short edge, nest the sheets, then fold them down the middle.

```ts
import { bookletSides } from "ziran/print/booklet";

const sides = bookletSides(8); // [[8, 1], [2, 7], [6, 3], [4, 5]]
```

Each pair lists the left and right pages, starting at 1. Zero marks a blank
slot. The final folded booklet has up to three blank pages at the end. The
planner accepts 1 to 2,048 whole pages and returns an empty list otherwise.

### Prepare an existing A5 PDF

For a document build, use Python 3 with `pypdf` and Node.js 22.18 or newer.
The command calls the same TypeScript planner and places the original page
content on landscape A4 sheets. It leaves the source alone, omits interactive
link annotations and does not submit a print job. The optional map records
blank slots as `null`.

```sh
python3 tools/booklet.py guide-a5.pdf guide-booklet.pdf --map sheets.json --parts
node --experimental-strip-types test-booklet.mjs
python3 test-booklet.py
```

`--parts` keeps the complete PDF and map unchanged. It copies both sides of
the outer sheet to `guide-booklet-cover.pdf`, then the remaining sides to
`guide-booklet-fronts.pdf` and `guide-booklet-backs.pdf` without rasterizing.
Page N in each stack belongs to the same sheet, ordered from outside in.
For one sheet, only the cover is added. Move any old fronts or backs first.
Source, map and output paths must be distinct. Apps can use
`bookletPartIndices(sides)` for the same zero-based `cover`, `fronts` and
`backs` selections from `bookletSides`.

### Preview or print a table

```ts
import { printTable } from "ziran/print/print";

const opened = printTable("Stock", [["Item", "Count"], ["Pens", "12"]], true);
```

Pass `true` for the GTK preview or `false` for the GTK print dialog. Android
and web use the system print preview for either mode. Call from a user gesture
on web. A true result means the host accepted the request. Cancelling the dialog
is fine. The table operation never selects a printer or submits a default job.

Supply a nonempty rectangular array of display strings and a title of 1–200
UTF-16 units without controls. The shared A4 layout repeats the title, tiles
up to 42 rows by six columns per page, replaces line breaks with spaces and
clips long text at cell edges. Limits are 100,000 cells, one million cell text
units, 512 pages and 4,194,304 UTF-16 units of JSON. Invalid inputs
return false before opening a dialog.

Run `../../build/ziran-compile run test-table.ts` and `python3 test-table.py`
from this module with the checkout's compiler and `build/libzx.a` available.
Both checks use synthetic data and run without a printer.

### Render and print from an app

`ziran/print` re-exports the book types, `exportBookPdf` and `previewBookSide`
from `ziran/pdf`. Import `ziran/pdf/pdf` directly for document rendering without
printer submission, file collection or a system viewer.

Printing. `printPdf(path, title)` sends a PDF the app
made to the system's default printer and returns whether the printer system
accepted the job:

```ts
import { printPdf } from "../../modules/print/print";

const sent = printPdf("/home/me/.local/share/ziran/app/exports/page.pdf", "My page");
```

The path must be absolute, end in `.pdf` and hold a PDF; the title may not
contain control characters. On Linux the native `print` service hands the
file to CUPS with `lp -t TITLE -- PATH`, so it prints wherever the desktop's
default printer is. The browser service can queue a PDF print preview during
user activation. Android exports ruled PDFs and previews using the supplied
font and the same C99 rule geometry as Linux, and opens the Android print
dialog. Illustrated books, grids, crops, overlays and posters share the C99
layout painter across Linux and Android. Android loads packaged resources and
image providers, then decodes one bitmap at a time with the platform codec.
An unavailable image codec reports an export error; artwork is never skipped.
The portable C99 client uses
the same request format across hosts.

`exportBookPdf(pages, title, font)` creates a native A4 PDF from image resources
and Unicode captions, using the supplied OpenType/TrueType font resource.
Images keep their aspect ratio. Pages have alternating binding margins and
continuous folios; `rightHand` starts a chapter on an odd page. Optional image
layers use coordinates in the base illustration's pixels, and `crop` clips a
painted caption panel from the base image. The returned PDF can be
passed to `printPdfResult`. An unsupported host or a failed image/font export
returns `undefined`; it never substitutes an incomplete document.

## Linux exports

`exportBookPdf` returns the absolute path to a new
`<Documents>/Ziran/Print/ziran-book-XXXXXX.pdf`. `collectPrintFiles` preserves
its inputs and returns a new `<Documents>/Ziran/Print/ziran-print-XXXXXX`
directory containing the named copies. Each `XXXXXX` is six random characters.
New files are private (0600) and new directories are private (0700).

The native provider uses GLib's XDG Documents directory from `user-dirs.dirs`
with `$HOME/Documents` as the default. An inaccessible destination fails the
export. Failed renders and collections remove partial output. Previewing a side
needs no export directory. Neither export operation submits a print job.

## Page setup and preview

Pass a `BookLayout` as the fourth argument to `exportBookPdf` to lay out pages
without binding margins. `paper` selects `"A4"` or `"A5"`. For single pages, `landscape` sets the leaf orientation.
Set `booklet` with `paper: "A5"` for two upright A5 pages on each landscape A4
side with a dashed center line. In this mode `turns` rotates the complete sheet
clockwise by zero to three quarter turns, preserving the typesetting and artwork.
`staples` adds two small crosses and fold ticks along the center, and
`foldLine: false` leaves out the dashed line. `stapleLines` marks the staples on
a cover with two short grey lines that a 12 mm staple hides. For a chapter
opener, set `rightHand` and put the title on the first line of `caption`. The
PDF outline links that title to the physical sheet containing the chapter.
For illustrated booklets, put each translation on its own line. The renderer
reserves space for wrapped captions and keeps chapter headings with their prose.
Set `hideFolio: true` on an unnumbered leaf such as a back cover. Its position
and binding margin stay the same.
Set `cover: true` for cover typography, or `cover: false` on an illustrated
first body leaf. When omitted, the existing first-page cover detection applies.

With an explicit layout the caller supplies the final print order, including
any blank leaves (`{ blank: true, caption: "" }`) and logical `folio` labels.
For example, an eight-page booklet uses the pairs 8/1, 2/7, 6/3 and 4/5.
`previewBookSide(pages, font, layout)` takes just one side (one leaf or two
booklet leaves) and returns a PNG resource drawn by the same C99 renderer.
No PDF or print job is created by previewing. `printBookPdf(path, title,
layout)` submits a prepared PDF at actual size to the default Linux printer
and requests short-edge duplex for booklets. The printer must support the
selected paper and finishing options.
For separate cover/front/back passes, set `simplex: true` on the layout. This
explicitly requests one copy, single-sided output, normal order, one page per
side, actual size and printing of blank pages. Keep the booklet layout and
use `turns: 1` for clockwise-rotated spreads on portrait A4. Export each pass
separately; reverse back sheet pairs only when a two-sheet physical proof
establishes that the last sheet feeds first after whole-stack reloading.

For an illustrated sheet with positioned text, set `poster` to `{ margin, labels }`,
provide a background `picture`, and supply `layers` (an empty array is valid).
The printable rectangle clips a centered, aspect-preserving cover image.
Set `poster.fit: "contain"` to show the complete image inside that rectangle.
Each layer fits its rectangle without cropping. Labels have a soft white backing,
centered Unicode `caption` and `size` at 1.4 line spacing. Set a label's
`background: false` to omit the backing and `color: "#503824"` to set its text color.
The margin, layer and label rectangles (`x`, `y`, `width`, `height`) and font size use millimetres from
the top left of the unrotated page. Supply an explicit layout and the final page
order. Quarter turns rotate the whole sheet in both preview and export.

See [ruled sections](RULES.md) for date headings, Southern moon icons,
notes/tasks columns and the native verification command. `previewPaperColor`
on `BookLayout` colors paper stock in previews only. `collectPrintFiles`
collects `{path, name}` PDF entries into a native directory while preserving
their originals. Names are relative PDF paths; `openPrintPdf` uses the platform
viewer. Android PDF opening requires the module's declared `PdfProvider` in
the generated application manifest.

Run `python3 modules/pdf/test-art.py` from the SDK checkout for headless
illustration PDF and preview regression fixtures. `--baseline PATH` additionally
compares rendered PDF pixels against a prior `book.c` outside the repository.
