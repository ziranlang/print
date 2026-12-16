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

export interface BookItem {
  picture: Resource;
  caption: string;
}

/** A centred text box with a soft white background. All dimensions are in mm. */
export interface BookLabel {
  caption: string;
  x: number;
  y: number;
  width: number;
  height: number;
  size: number;
}

export interface BookPage {
  /** Fill the printable area with picture. Fit layers and labels in sheet mm. */
  poster?: { margin: number; labels: BookLabel[] };
  /** A two-column illustration grid with the page caption as its heading. */
  items?: BookItem[];
  picture?: Resource;
  caption: string;
  /** Fraction of the image height occupied by the illustration. */
  crop?: number;
  layers?: BookLayer[];
  /** Start a chapter on a right-hand page for duplex binding. */
  rightHand?: boolean;
  /** Optional logical page label for a prearranged print run. */
  folio?: number;
  /** Omit the printed number without changing page order or binding margins. */
  hideFolio?: boolean;
  /** Explicit cover typography; omitted preserves legacy first-page detection. */
  cover?: boolean;
  blank?: boolean;
}

/** A booklet arranges two A5 leaves per A4 side. Pages are supplied in print order. */
export interface BookLayout {
  paper: "A4" | "A5";
  landscape: boolean;
  booklet: boolean;
  staples: boolean;
  /** Clockwise quarter turns of the complete imposed sheet. */
  turns?: number;
  /** Manual multi-pass printing: one copy, one side, normal order, no n-up. */
  simplex?: boolean;
}

/** The original three-argument call preserves the bound A4 edition. */
export function exportBookPdf(
  pages: BookPage[],
  title: string,
  font: Resource,
  layout?: BookLayout
): string | undefined {
  return print_export_book(host, pages, title, font, layout, false) as
    string | undefined;
}

/** Rasterize only one physical side through the PDF painter, without creating a PDF. */
export function previewBookSide(
  pages: BookPage[],
  font: Resource,
  layout: BookLayout
): Resource | undefined {
  return print_export_book(host, pages, "", font, layout, true) as Resource | undefined;
}

/** Print at actual size. Booklet backs turn over the short edge of the sheet. */
export function printBookPdf(path: string, title: string, layout: BookLayout): boolean {
  return print_pdf_result(host, path, title, layout) === "submitted";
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
  return print_pdf_result(host, path, title, undefined) as
    "submitted" | "preview" | undefined;
}
