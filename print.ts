import type { Resource } from "ziran";
import { service } from "ziran";
import { print_export_book, print_pdf, print_pdf_result } from "./client.c";

/*
 * Printing: sends a PDF the app made (an absolute path ending in .pdf) to
 * the system's default printer, under TITLE.
 *
 *   if (!printPdf(path, "My picture")) { showNotice("No printer"); }
 */

const host = service("print");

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

/** Creates an A4 PDF with binding margins and editable, Unicode captions. */
export function exportBookPdf(
  pages: BookPage[],
  title: string,
  font: Resource
): string | undefined {
  return print_export_book(host, pages, title, font) as string | undefined;
}

/** True if a printer accepted the job or the browser queued a print preview. */
export function printPdf(path: string, title: string): boolean {
  return print_pdf(host, path, title) as boolean;
}

/** Reports a printer submission or a queued browser print preview. */
export function printPdfResult(
  path: string,
  title: string
): "submitted" | "preview" | undefined {
  return print_pdf_result(host, path, title) as "submitted" | "preview" | undefined;
}
