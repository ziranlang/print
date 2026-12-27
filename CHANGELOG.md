# Changes

## Unreleased

- Preview and print tables through system dialogs on Linux, Android and web.

- Read and write service JSON with the raw `ziran/json` host codec instead of
  the runner's JavaScript `JSON`. Malformed requests fail as before; a reply
  value with no JSON form is now a named error rather than silently omitted.

- Add `--parts` to export a vector cover and paired inner fronts and backs
  alongside the complete booklet PDF.

- Share one booklet page planner across portable apps and PDF builds. Fold
  portrait A5 pages into duplex A4 sheets and inspect the optional page map.

- Use `ziran/pdf` f51c55a: chapter openers whose heading and translations
  outgrow the art box scale the art down instead of failing the page.

- Delegate book export and sheet preview to `ziran/pdf`. Keep the existing
  print functions and types, Android print dialog and Linux export paths.

- Keep Linux book PDFs and collected folders under Documents/Ziran/Print.
  Give each export a unique private name and remove incomplete output on failure.

- Write `body` text onto a ruled section's rows, wrapped at measured UTF-8
  boundaries, so apps can print existing entries on their own pages.

- Open the PDF viewer and print dialog through the host's bounded main-thread
  rendezvous, so a ZX runtime thread never times out against a waiting UI.

- Preserve full checklist names and multiline notes with measured UTF-8 wrapping.
  Report overflow explicitly instead of silently truncating tasks or labels.

- Paint Android illustrated PDF/preview pages through the same portable C99
  book, crop, overlay, grid, poster, caption and ornament geometry as Cairo.
  Load packaged resources and camera image providers; bound encoded storage
  and decode one bitmap at a time. Preserve explicit image/font failures.
- Verify book artwork and sheet rotations against the prior Cairo exporter
  with real PDF raster comparisons.
- Render native ruled writing sections with separate ISO date headings,
  icon-only Southern moon phases, localized notes/tasks columns, 3 mm
  checkboxes and bounded row counts.
- Use a 148.5 × 210 mm logical A5 leaf in both previews and PDF exports.
- Share C99 ruled layout and moon geometry between Cairo and Android Canvas.
- Add Android ruled PDF/preview export with supplied-font validation, portable
  PDF collection/open operations, and preview-only paper stock colors.
