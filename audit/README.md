# Print source review

Internal source review dated 2026-12-10 at `d97ff56`.

The Linux provider checks the PDF header, passes path and title as separate
arguments to `lp`, and checks the exit status. The browser provider requires
user activation, loads at most 64 MiB from the WebAssembly filesystem, and opens
print preview for the PDF in an iframe. The client reports the requested action.

The current Chromium check exported a real PDF and opened the browser print
preview from a click. The previous Linux source review covered seven requests
using a private `lp` executable.

## Open findings

### PRINT-1 Print submission trusts the executable environment

Medium severity. `native.c`.

The service launches lp through posix_spawnp with the embedding process environment.
The program selected depends on the configured executable search path.

Use an application process environment with the expected printer command and trusted
executable search directories.

### PRINT-2 Validation and spooler use refer to the file by path

Low severity. `native.c`.

The service checks the PDF header, closes that file, and then gives the path to the
printer command. The application directory determines whether the same file is
available for submission.

Keep generated print files in an application-owned directory through submission.

### PRINT-3 The browser acknowledges a queued preview

Low severity. `web.js`, `native.c`.

The browser accepts the preview request before the iframe finishes loading. The
browser controls whether the preview opens and whether the user prints.

Report preview and spooler submission as distinct events.

## Scope limits

The review covers the client, Linux spooler invocation and Chromium preview
adapter. The browser PDF renderer, CUPS policy and physical output are separate
scopes.

[Native service source](https://git.waozi.xyz/ziran/print/src/commit/d97ff564995f990e3af51ba0188c6b2f1961bd28/native.c)
[Browser adapter](https://git.waozi.xyz/ziran/print/src/commit/d97ff564995f990e3af51ba0188c6b2f1961bd28/web.js)
