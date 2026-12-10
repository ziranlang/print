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

/** True once the printer system accepted the job. */
export function printPdf(path: string, title: string): boolean {
  return submitPdf(host, path, title);
}
