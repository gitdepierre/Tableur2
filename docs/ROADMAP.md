# Roadmap — Tableur (fresh start)

Status: **draft, pending owner approval.** This plan replaces the previous roadmap (milestones M0 to M11), which
is in the git history before the `chore/fresh-start` branch.

Scope comes from [PRD.md](PRD.md) (phases P1 to P3, ADR-0017). The engine is built first, behind the public API
in [docs/engine/API.md](engine/API.md) (ADR-0018). The UI is built after the engine and uses only that API.

Rules that apply to every milestone:

- A milestone is done when its exit criteria are met and tests pass locally (ADR-0014: no CI for now).
- Any change to the public API updates `docs/engine/API.md` and its changelog in the same change, and follows the
  API review rule (section 9 of that file).
- Any architecture change has an ADR in `docs/decisions/README.md`.
- Engine code never depends on Qt (ADR-0008).

## 1. Milestones

| ID | Milestone | Exit criteria | Status |
|---|---|---|---|
| F0 | Foundations | Configure works with the pinned libraries. Empty `tableur_core` library builds. Test target runs. | Done |
| F1 | Value model | `CellAddress`, `RangeAddress`, `CellValue`, `CellView`, `EngineError`, `Result<T>` implemented and tested. | Done |
| F2 | Workbook and cells | `Workbook::create`, sheets, `setCell`, `cell`, `range`. Display text formatting for numbers and text. Contract tests pass. | Done |
| F3 | Formulas | Lexer, parser, evaluator, A1 and OpenFormula syntax, error values, dependency tracking, `#CIRC!`. Core function set (PRD FR-M05). | Done |
| F4 | Recalculation and change events | Recalculation after edits, `ChangeSet` listeners, incremental updates. | Done |
| F5 | Undo, redo and structure | Undo and redo owned by the engine (ADR-0018). Insert and delete rows and columns with reference adjustment. | Done |
| F6 | ODS file format | `save` (atomic), `open`, unknown parts preserved (ADR-0011), recovery copies (FR-F11). Opens in LibreOffice Calc. | Done (LibreOffice check pending: not installed) |
| F7 | CSV | Import and export, separator, encoding and decimal mark (FR-F04). | Done |
| F8 | Styles | `StylePool`, number formats, fonts, colours, alignment (ADR-0016). | Done |
| F9 | Fake engine and UI shell | `tests/fakes` fake workbook passing the same contract tests. Qt Widgets window, grid, and menus built on the public API only. Note: UI tests run on the real engine offscreen; the fake passes the same contract tests. | Done |
| F10 | Editing UI | Grid selection, cell and formula bar editing, copy and paste, undo and redo from the UI. | Done |
| F11 | MVP check | Key flows in [PRD section 9](PRD.md) checked on screen. Tag `v0.1.0`. In progress: flows 1, 3, 4, 5 and 6 run in tests and on screen. Flow 2 needs LibreOffice. The v0.1.0 tag waits for it. | In progress |
| F12 | P1 interface and workbook gaps | The PRD P1 requirements F11 did not cover. Listed in section 3. | In progress |

Phase P2 (Calc parity for daily work) and P3 (advanced features) follow after F11, one milestone list per phase, and
are planned when P1 is done.

## 2. Open decisions

| ID | Question | Needed before |
|---|---|---|
| OD-1 | Milestone order: is F9 (UI shell) allowed before F6 (file format), so the UI can be tried earlier? | F9 |
| OD-2 | Apple Developer account for signing and notarisation (PRD Q4). | First release |
| OD-3 | Minimum macOS version (PRD Q6, proposed macOS 13). | F9 |
| OD-4 | Whether to restore CI (ADR-0014) once the engine has tests. | F11 |

## 3. F12: P1 gaps still open

Done in F12 so far: toolbar (FR-U07, FR-U08); View, Window and Sheet menus with sheet add, rename and delete; Select
All; insert and delete rows and columns; Go to Cell; status bar summary (FR-U12); one window per document with the
Window list (FR-W03, FR-U05); Open Recent (FR-F12); Close; Save a Copy; Full Screen; Find and Find Next; Show
Gridlines and Show Formulas; Fill Down and Fill Right; Clear Formats; backup copies before a save (FR-F10, the last
five kept); font family and size, underline, strikethrough and wrap text (FR-S01, FR-S04, partly); column widths and
row heights set by value and by dragging the header edge (FR-S11, partly); thin borders on the cell edges (FR-S01, partly); hidden rows and columns,
which the cursor skips (FR-E12); zoom from 10% to 400% (FR-P05); sheet move, duplicate, hide and show, and rename by double-click on a tab (FR-W01); Paste Special values, formulas and formats (FR-E06, partly); export Markdown, HTML and PDF, and print (FR-U02, partly); document properties (FR-W04); dates (FR-E01, partly); Preferences for the backup count (1 to 50) and the recovery interval (1 to 60 minutes) (FR-F10, FR-F11); find and replace (FR-E08, partly); vertical alignment (FR-S04); double-click on a header edge fits the column or row to its contents (FR-S11).

Still open. Items marked *engine* need new engine API first.

| Area | Missing (PRD ref) | Notes |
|---|---|---|
| Borders and alignment | Border width, style and colour. Shrink to fit, indent, text rotation, super- and subscript (FR-S01, FR-S04). | *engine*: CellStyle has none of these. Borders are fixed thin black lines. |
| View | Freeze Panes. Split Window. | Freeze panes needs the grid to paint and hit-test panes with separate scroll offsets. |
| Sheets | Tab colour (FR-W01). | |
| Edit | Delete as a command separate from Clear Contents (FR-U03). Paste Special transposed (FR-E06). | Paste Special values, formulas and formats, and find and replace with match case and whole cell, are done. Fill and sizes over a range are one undo step per row or column. |
| Export and print | Page headers and footers, and print options other than the system dialog. | PDF, HTML, Markdown and Flat ODS are done. Print and Page Setup are done, one sheet at a time for text exports; the flat ODS export covers the whole workbook. |
| Input | Times, and locale-aware number input (FR-E01). | Dates are done: typed yyyy-mm-dd dates are stored as day serials, and Format > Date shows them. Other date patterns are not read. |
| Files | Warning that lists the content skipped from a LibreOffice file (FR-F14). Unknown parts are kept, but nothing is listed yet. | A newer file opens read-only with a message (FR-F13). |
| Formulas | The full core function set (FR-M05) is not confirmed in the UI. | Check |
| Checks | Flow 2 (LibreOffice) and the `v0.1.0` tag. Font names are not declared in the ODS file, so LibreOffice may substitute them. | |

## 4. Change log

| Date | Change |
|---|---|
| 2026-12-15 | F12 progress: toolbar colour swatches show the active cell's text and fill colours.
| 2026-12-15 | F12 progress: gridline colour (View), automatic text colour (Format).
| 2026-12-15 | F12 progress: View > Dark Appearance (grid colours only; the menus and toolbar keep the system look).
| 2026-12-15 | F12 progress: View > Show Headers.
| 2026-12-15 | F12 progress: newer files open read-only (FR-F13).
| 2026-12-15 | F12 progress: regular expressions in find and replace; flat ODS export.
| 2026-12-15 | F12 progress: Preferences for backup count and recovery interval.
| 2026-12-15 | F12 progress: dates (typed yyyy-mm-dd input and Date format).
| 2026-12-15 | F12 progress: document properties (title, author, description).
| 2026-12-15 | F12 progress: export Markdown, HTML and PDF; print and page setup.
| 2026-12-15 | F12 progress: Paste Special (values, formulas, formats) and find and replace.
| 2026-12-15 | F12 progress: sheet move, duplicate, hide, rename by tab double-click. |
| 2026-12-15 | F12 progress: zoom 10% to 400%, vertical alignment, auto-fit on header double-click.
| 2026-12-15 | F12 progress: text properties, column widths and row heights, borders, hidden rows and columns, find, windows, backups. |
| 2026-12-15 | F12 added: P1 requirements not covered by F0 to F11 (section 3). The toolbar, View, Window and Sheet menus, and Select All were added. |
| 2026-12-15 | Fresh start. Old code and roadmap removed (kept in git history). Libraries and build configuration kept. Draft roadmap written. |
