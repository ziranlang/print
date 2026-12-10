# Print

Printing for Ziran applications. `printPdf(path, title)` sends a PDF the app
made to the system's default printer and returns whether the printer system
accepted the job:

```ts
import { printPdf } from "../../modules/print/print";

const sent = printPdf("/home/me/.local/share/ziran/app/exports/page.pdf", "My page");
```

The path must be absolute, end in `.pdf` and hold a PDF; the title may not
contain control characters. On Linux the native `print` service hands the
file to CUPS with `lp -t TITLE -- PATH`, so it prints wherever the desktop's
default printer is. Browser and Android hosts are not implemented yet.
