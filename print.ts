import type { Resource } from "ziran";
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

export interface BookLayer {
  picture: Resource;
  x: number;
  y: number;
  width: number;
  height: number;
}

export interface BookPage {
  picture?: Resource;
  caption: string;
  /** Fraction of the image height occupied by the illustration. */
  crop?: number;
  layers?: BookLayer[];
  /** Start a chapter on a right-hand page for duplex binding. */
  rightHand?: boolean;
}

const exportBook: (
  transport: (request: string) => string | undefined,
  pages: BookPage[],
  title: string,
  font: Resource
) => string | undefined = native("print.exportBook");

/** Creates an A4 PDF with binding margins and editable, Unicode captions. */
export function exportBookPdf(
  pages: BookPage[],
  title: string,
  font: Resource
): string | undefined {
  return exportBook(host, pages, title, font);
}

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
