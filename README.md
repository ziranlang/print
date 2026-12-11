# Print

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
user activation. Android has no print service. The portable C99 client uses
the same request format across hosts.

`exportBookPdf(pages, title, font)` creates a native A4 PDF from image resources
and Unicode captions, using the supplied OpenType/TrueType font resource.
Images keep their aspect ratio. Pages have alternating binding margins and
continuous folios; `rightHand` starts a chapter on an odd page. Optional image
layers use coordinates in the base illustration's pixels, and `crop` clips a
painted caption panel from the base image. The returned temporary PDF can be
passed to `printPdfResult`. An unsupported host or a failed image/font export
returns `undefined`; it never substitutes an incomplete document.
