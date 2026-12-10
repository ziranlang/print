# Print source review

Internal source review dated 2026-12-10 at `8343ff5`.

The typed client submits a path and title and checks for an explicit boolean
acknowledgement. The Linux service verifies a PDF header, passes path and title as
separate arguments to lp, and reports the child exit status as acceptance.

Local checks covered seven Linux requests using a private lp executable, Lua, seven
Chromium protocol cases and both Android ARM builds with a test-only printer
service.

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

## Scope limits

The review covers the client and Linux service invocation. CUPS, printers, spooler
policy and PDF parser behavior are separate scopes.

[Native service source](https://git.waozi.xyz/ziran/print/src/commit/8343ff5b62a30af984811ca8d5e7051e59e7622c/native.c)
[Typed client source](https://git.waozi.xyz/ziran/print/src/commit/8343ff5b62a30af984811ca8d5e7051e59e7622c/client.c)

The manifest follow-up at `fd9fc4f146c1` verified the description edit.
All other manifest fields and reviewed source fingerprints matched.
