import type { BookLayout } from "../pdf/pdf";

export type {
  BookItem,
  BookLabel,
  BookLayer,
  BookLayout,
  BookPage,
  BookRuleSection,
  BookRuleTask
} from "../pdf/pdf";
export { exportBookPdf, previewBookSide } from "../pdf/pdf";
import { service } from "ziran";
import {
  print_collect,
  print_open,
  print_pdf,
  print_pdf_result,
  print_table
} from "./client.c";

/*
 * Printing: sends a PDF the app made (an absolute path ending in .pdf) to
 * the system's default printer, under TITLE.
 *
 *   if (!printPdf(path, "My picture")) { showNotice("No printer"); }
 */

const host = service("print");

/** Print at actual size. Booklet backs turn over the short edge of the sheet. */
export function printBookPdf(path: string, title: string, layout: BookLayout): boolean {
  return print_pdf_result(host, path, title, layout) === "submitted";
}

/** True if a printer accepted the job or the browser queued a print preview. */
export function printPdf(path: string, title: string): boolean {
  return print_pdf(host, path, title) as boolean;
}

/** Collect PDFs into one native directory, preserving the originals. */
export function collectPrintFiles(
  files: { path: string; name: string }[],
  title: string
): string | undefined {
  return print_collect(host, files, title) as string | undefined;
}

export function openPrintPdf(path: string): boolean {
  return print_open(host, path) as boolean;
}

/** Reports a printer submission or a queued browser print preview. */
export function printPdfResult(
  path: string,
  title: string
): "submitted" | "preview" | undefined {
  return print_pdf_result(host, path, title, undefined) as
    "submitted" | "preview" | undefined;
}

/** Open a system preview or interactive print dialog for visible cell text. */
export function printTable(
  title: string,
  lines: string[][],
  preview: boolean
): boolean {
  return print_table(host, title, lines, preview);
}
