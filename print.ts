import { parseJson } from "ziran";
import { service } from "ziran/host";

/*
 * Printing: sends a PDF the app made (an absolute path ending in .pdf) to
 * the system's default printer, under TITLE.
 *
 *   if (!printPdf(path, "My picture")) { showNotice("No printer"); }
 */

const host = service("print");

/** True once the printer system accepted the job. */
export function printPdf(path: string, title: string): boolean {
  const reply = host(JSON.stringify({ op: "print", path: path, title: title }));
  if (reply === undefined) {
    return false;
  }
  const parsed = parseJson(reply);
  return (
    parsed.ok &&
    typeof parsed.value === "object" &&
    parsed.value !== null &&
    (parsed.value as Record<string, unknown>).printed === true
  );
}
