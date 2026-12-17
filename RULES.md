# Ruled sections

`BookPage.rules` uses millimetres from the top-left of the logical leaf.
The native PDF and preview use the same C99/Cairo renderer and the caller's
supplied font. A5 is 148.5 × 210 mm. Quarter-turn imposition applies to the
whole sheet, including rules and dates.

Each section has `x`, `y`, `width`, `height`, and `lines`. Optional `heading`
and `date` occupy separate bands without a divider under the date. `moon`
is a 0–1 phase fraction; only its icon is printed. Southern orientation is the
default and can be configured with `BookLayout.moonSouthern`.

`tasks` contains `{text, checked}` rows with 3 mm checkboxes. Use
`columns: "notes_tasks"`, `notesShare` (clamped to 0.2–0.8), `notesLabel` and
`tasksLabel` for split columns. `spacing` limits row pitch in mm. A section
must fit the leaf; more than 64 sections or 1000 lines/tasks fails export.
Task names and notes wrap at measured UTF-8 boundaries within their row,
using 3.3–2.4 mm text. Content that cannot fit fails export explicitly;
task text and column labels are never silently truncated. Increase the row
spacing or available checklist width for longer entries.

`body` is written text placed on the section's ruled rows (the notes column
when split), wrapped at measured UTF-8 boundaries in text up to 3.3 mm. Text
that needs more rows than `lines` fails export; split long text across
sections.

Run `python3 modules/print/test-rules.py` from the SDK root to check actual
PDF text, dimensions, preview, invalid bounds and ruling. It uses the existing
Printing font resource and requires Cairo, FreeType, GdkPixbuf, AVIF, Poppler
and Pillow. This check covers the native renderer; Android checks are separate.
