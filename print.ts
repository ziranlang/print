import { native, service } from "ziran";

/*
 * Printing: sends a PDF the app made (an absolute path ending in .pdf) to
 * the system's default printer, under TITLE.
 *
 *   if (!printPdf(path, "My picture")) { showNotice("No printer"); }
 */

const host = service("print");
const submitPdf: (
  transport: (request: string) => string | undefined,
  path: string,
  title: string
) => boolean = native("print.printPdf");
const requestPdf: (
  transport: (request: string) => string | undefined,
  path: string,
  title: string
) => "submitted" | "preview" | undefined = native("print.result");

/** True if a printer accepted the job or the browser queued a print preview. */
export function printPdf(path: string, title: string): boolean {
  return submitPdf(host, path, title);
}

/** Reports a printer submission or a queued browser print preview. */
export function printPdfResult(
  path: string,
  title: string
): "submitted" | "preview" | undefined {
  return requestPdf(host, path, title);
}
