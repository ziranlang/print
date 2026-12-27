type Transport = (request: string) => string | undefined;

export function print_collect(
  transport: Transport,
  files: unknown,
  title: string
): unknown;

export function print_open(transport: Transport, path: string): unknown;

export function print_pdf(transport: Transport, path: string, title: string): unknown;

export function print_pdf_result(
  transport: Transport,
  path: string,
  title: string,
  layout: unknown
): unknown;

export function print_table(
  transport: Transport,
  title: string,
  lines: string[][],
  preview: boolean
): boolean;
