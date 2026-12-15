# Product Requirements Document — Tableur

Status: **Draft v2, pending owner review.** Supersedes draft v1 (2026-12-09).
Owner: project owner. Changes to this document follow the `docs(prd): ...` commit rule in [CLAUDE.md](../CLAUDE.md), with the rationale in the commit body (section 11).

## 1. Vision

Tableur is a desktop spreadsheet application inspired by LibreOffice Calc. It is written in C++ with Qt 6 and released under the MIT licence. It launches first on macOS and is designed from the start so that Linux and Windows can be added without rewriting the engine.

Tableur aims to be a **reliable** spreadsheet with **advanced** features close to LibreOffice Calc. Its documents are stored as **OpenDocument Spreadsheet (`.ods`)** files, so they open in LibreOffice and other ODF-compatible applications, and CSV interchange is supported for everything else.

## 2. Target users

| Persona | Needs |
|---|---|
| **Everyday user** — household budgets, club accounts, personal projects | Familiar grid, common functions, colours and fonts, reliable saving. |
| **Student or analyst** — teaching or research data | Full function library, sorting, filtering, charts, CSV and ODS exchange. |
| **LibreOffice Calc user** who wants a lighter, native Mac app | Familiar menus and shortcuts, formula compatibility, ODS files that open in both programs. |

## 3. Goals and success criteria

- **G1 — Correctness.** Formula results match LibreOffice Calc for every supported function. Verified by a golden test suite generated from Calc.
- **G2 — Data safety.** A saved file is never corrupted by a crash or power loss during save. Verified by fault-injection tests.
- **G3 — Interoperability.** A file saved by Tableur opens in LibreOffice Calc without repair prompts, and a file saved by LibreOffice opens in Tableur with its content, formulas, and formatting intact. Verified by a file corpus.
- **G4 — Formula breadth.** Support as much of the OpenFormula function set as possible, and every function Calc's Function Wizard offers, delivered in tracked waves (section 5.4).
- **G5 — Portability.** All engine code builds without Qt widget code, so that the Linux and Windows ports add only platform glue.
- **G6 — Maintainability.** Every business-logic module has unit tests that run in CI on every change.

## 4. Scope

### 4.1 Delivery phases

Milestones and their order are defined in [ROADMAP.md](ROADMAP.md). The phases below describe the product scope; they are not a schedule.

| Phase | Name | Outcome |
|---|---|---|
| **P1** | Foundations and MVP | A usable Mac spreadsheet: edit, formulas (core set), basic formatting with colours and fonts, ODS and CSV read and write, menus and toolbar, undo and redo. |
| **P2** | Calc parity for daily work | Full formatting (borders, number formats, styles, conditional formatting), rich text in cells, data validation, sorting, filtering, find and replace, freeze panes, extended functions, print and PDF export. |
| **P3** | Advanced | Charts, named ranges, array formulas, pivot tables, the complete function set, insert and delete with reference adjustment, Linux port, Windows port. |
| **Later** | Under evaluation | Scenarios, goal seek, data tables, sheet and cell protection, accessibility polish (VoiceOver). |

### 4.2 Out of scope

- **Excel and proprietary formats.** No XLS, no XLSX, no other proprietary binary format, for reading or writing. This is a firm product decision.
- **Scripting and macros.** No VBA, no Basic, no Python macros. Revisit after P3.
- **Real-time collaboration** and cloud sync.
- **Plugins and extensions.**
- **Telemetry or network access.** The application works fully offline.
- **Database connections** (external data sources). Possible after P3.

## 5. Functional requirements

Priority: **M** = must have for the phase, **S** = should have, **C** = could have. The phase column gives the target phase.

### 5.1 Documents and file formats

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-F01 | Create a new workbook with one sheet named `Sheet1`. | M | P1 |
| FR-F02 | Open and save ODS (`.ods`) files, ODF 1.2 or later, including sheets, cells, formulas, styles, column and row sizes, merged cells, and cached values. | M | P1 |
| FR-F03 | Save writes atomically (temporary file, then rename). An interrupted save leaves the previous file intact. | M | P1 |
| FR-F04 | Import and export CSV (RFC 4180): choice of separator, text delimiter, encoding (UTF-8, with detection for common Western encodings), and decimal mark. | M | P1 |
| FR-F05 | Import and export TSV and plain text, using the same engine as CSV. | S | P1 |
| FR-F06 | Open and save ODS templates (`.ots`). | S | P2 |
| FR-F07 | Export to PDF, using the print layout (FR-P03). | S | P2 |
| FR-F08 | Export to HTML and Markdown table (export only). | C | P2 |
| FR-F09 | Export to ODF Flat XML (`.fods`) for inspection and version control. | C | P2 |
| FR-F10 | Automatic backup copy before each save, kept in the application support folder, with a configurable number of copies. | S | P1 |
| FR-F11 | Autosave to a recovery copy at a configurable interval. After a crash, the user can recover unsaved work. | M | P1 |
| FR-F12 | Recently opened files list. | S | P1 |
| FR-F13 | Opening a file that is newer than the supported ODF version shows a clear message and opens it read-only. | M | P1 |
| FR-F14 | Files produced by LibreOffice Calc that use features not yet supported are opened with the content that is supported, and a warning lists what was skipped. | M | P1 |

### 5.2 Workbook, sheets, and windows

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-W01 | Add, rename, reorder, duplicate, hide, unhide, and delete sheets. Sheet names are unique and non-empty. | M | P1 |
| FR-W02 | Sheet tab colour. | S | P2 |
| FR-W03 | Several documents open at once, one window per document. The Window menu lists all open documents and switches between them. | M | P1 |
| FR-W04 | Document properties: title, author, subject, keywords, description, stored in the ODS file. | S | P1 |
| FR-W05 | Named ranges: define, edit, delete, and use in formulas. | M | P3 |
| FR-W06 | Sheet protection and cell protection with a password. | C | Later |
| FR-W07 | Hyperlinks in cells, opened with the default browser. | S | P2 |
| FR-W08 | Cell comments (notes): add, edit, show, and hide. | S | P2 |

### 5.3 Cells, editing, and data entry

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-E01 | Enter numbers, text, booleans, dates, and times. Input is interpreted according to the cell's number format and the system locale. | M | P1 |
| FR-E02 | Enter a formula by typing `=` in a cell or in the formula bar. | M | P1 |
| FR-E03 | Select a cell, a range, a row, a column, or the whole sheet, with the mouse and with the keyboard. | M | P1 |
| FR-E04 | Undo and redo for every edit, including formatting, sheet operations, and structural changes. | M | P1 |
| FR-E05 | Copy, cut, and paste for ranges, inside the application and as plain text to other applications. | M | P1 |
| FR-E06 | Paste special: values only, formulas only, formats only, transposed. | S | P2 |
| FR-E07 | Fill handle: drag to copy, or to extend a series of numbers, dates, and custom lists. | S | P2 |
| FR-E08 | Find and replace in cell content and formulas, with match case, whole cell, and regular expressions. | S | P2 |
| FR-E09 | Data validation: list, whole number, decimal, date, time, text length, custom formula. Invalid input shows a message. | S | P2 |
| FR-E10 | Autocomplete of text from the same column. | C | P2 |
| FR-E11 | Insert and delete rows and columns, with every reference adjusted. | S | P3 |
| FR-E12 | Hide and show rows and columns. | M | P1 |
| FR-E13 | Merge and unmerge cells. | S | P2 |
| FR-E14 | Cell and range names can be used in formulas (see FR-W05). | M | P3 |

### 5.4 Formulas and functions

Formulas follow the OpenFormula specification (the formula standard of ODF) and LibreOffice Calc's behaviour. The function set is delivered in waves, and each wave has its own golden test list.

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-M01 | Operators: arithmetic (`+ - * / ^`), percentage (`%`), text concatenation (`&`), comparison (`= <> < <= > >=`), unary `+` and `-`. Operator precedence as in Calc. | M | P1 |
| FR-M02 | References: `A1`, `$A$1`, ranges `A1:B10`, whole columns and rows (`A:A`, `1:1`), and references to other sheets (`Sheet2.A1`). | M | P1 |
| FR-M03 | Error values: `#DIV/0!`, `#VALUE!`, `#REF!`, `#NAME?`, `#N/A`, `#NUM!`, `#NULL!`, `#CIRC!`. Errors propagate as Calc does. | M | P1 |
| FR-M04 | Recalculation after an edit updates only dependent formulas. Circular references show `#CIRC!` and do not hang. | M | P1 |
| FR-M05 | Core wave (P1): `SUM`, `AVERAGE`, `MIN`, `MAX`, `COUNT`, `COUNTA`, `IF`, `AND`, `OR`, `NOT`, `ROUND`, `ROUNDUP`, `ROUNDDOWN`, `ABS`, `INT`, `MOD`, `POWER`, `SQRT`, `LEN`, `LEFT`, `RIGHT`, `MID`, `UPPER`, `LOWER`, `TRIM`, `CONCATENATE`, `TODAY`, `NOW`, `DATE`, `YEAR`, `MONTH`, `DAY`, `VLOOKUP`, `HLOOKUP`, `INDEX`, `MATCH`, `IFERROR`, `ISERROR`, `ISBLANK`, `ISNUMBER`, `ISTEXT`. | M | P1 |
| FR-M06 | Extended wave (P2): all statistical functions (`MEDIAN`, `STDEV`, `VAR`, `PERCENTILE`, `QUARTILE`, `RANK`, `CORREL`, `FORECAST`, and the rest of the statistical group), conditional aggregates (`SUMIF`, `SUMIFS`, `COUNTIF`, `COUNTIFS`, `AVERAGEIF`, `AVERAGEIFS`), text functions (`TEXTJOIN`, `SUBSTITUTE`, `REPLACE`, `FIND`, `SEARCH`, `TEXT`, `VALUE`, `REPT`, `CHAR`, `CODE`, and the rest of the text group), date and time functions (`EDATE`, `EOMONTH`, `NETWORKDAYS`, `WORKDAY`, `WEEKDAY`, `DATEDIF`, and the rest of the date group). | M | P2 |
| FR-M07 | Financial functions: `PMT`, `PV`, `FV`, `NPV`, `IRR`, `XNPV`, `XIRR`, `RATE`, `NPER`, `SLN`, `DB`, `DDB`, `MIRR`, and the rest of the financial group. | M | P2 |
| FR-M08 | Logical, information, and lookup functions not in FR-M05, including `XLOOKUP`-equivalent functions if they are part of OpenFormula or Calc. | M | P2 |
| FR-M09 | Database functions (`DSUM`, `DAVERAGE`, `DCOUNT`, and the rest of the database group). | S | P3 |
| FR-M10 | Array formulas, entered as array (`Ctrl+Shift+Enter` equivalent) and implicit array evaluation where Calc uses it. | S | P3 |
| FR-M11 | Complete function set: every function in the OpenFormula specification, and every function in Calc's Function Wizard. Coverage is published in a generated table, updated on each release. | S | P3 |
| FR-M12 | Function wizard: a dialog that lists functions by category, shows the arguments, and inserts the formula. | S | P2 |
| FR-M13 | Autocomplete for function names with a signature tooltip while typing. | S | P2 |
| FR-M14 | Clickable error explanation: the tooltip of an error value says what caused it and which cells are involved. | C | P2 |
| FR-M15 | Trace precedents and dependents for the selected cell. | C | P3 |
| FR-M16 | Formula syntax: UI accepts Calc A1 syntax with `,` or `;` as separator. Files store OpenFormula syntax. Both round-trip. | M | P1 |

### 5.5 Formatting: fonts, colours, cells, and content

Colour and font changes apply to cells, ranges, rows, columns, sheets, and to selected characters inside a cell.

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-S01 | Font family, size, bold, italic, underline (single, double, dotted), strikethrough, super- and subscript. | M | P1 |
| FR-S02 | Text colour and background colour for cells and ranges, from a colour picker with a palette, a hex input, an RGB input, recently used colours, and a theme palette. | M | P1 |
| FR-S03 | Text colour and font changes apply to selected characters inside a cell (rich text). The cell keeps its value; only the appearance of the runs changes. | M | P2 |
| FR-S04 | Horizontal and vertical alignment, wrap text, shrink to fit, indent, and text rotation. | M | P1 |
| FR-S05 | Borders: per side, styles (thin, medium, thick, dashed, dotted, double), and colours. | M | P2 |
| FR-S06 | Number formats: general, number with fixed decimals, thousands separator, percentage, currency with symbol and locale, date, time, date and time, scientific, text, custom format codes. | M | P2 |
| FR-S07 | Cell styles: named styles stored in the ODS file, applied to cells, edited in one place. | S | P2 |
| FR-S08 | Format painter: copy the format of a cell or range to another. | S | P2 |
| FR-S09 | Conditional formatting: rules by value, by formula, colour scales, data bars, icon sets. | S | P2 |
| FR-S10 | Clear formats and clear contents, separately. | M | P1 |
| FR-S11 | Column width and row height, by dragging headers or by typing a value, with auto-fit on double-click. | M | P1 |
| FR-S12 | Format changes are undoable (FR-E04). | M | P1 |
| FR-S13 | Theme: light and dark application appearance, following the system setting by default. | S | P2 |
| FR-S14 | Grid colour and default cell colours can be changed for a sheet. | C | P2 |

### 5.6 Menus, toolbar, and interface

The window has a **menu bar** and an **icon toolbar**. Every toolbar button is also a menu item, and every menu item has a keyboard shortcut where a standard one exists.

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-U01 | Menu bar with **File**, **Edit**, **View**, and **Window** menus. These four are required. | M | P1 |
| FR-U02 | **File** menu: New, Open, Open Recent, Close, Save, Save As, Save a Copy, Export (CSV, TSV, PDF, HTML, Markdown, Flat ODS), Import CSV, Document Properties, Print, Page Setup, Quit. | M | P1 |
| FR-U03 | **Edit** menu: Undo, Redo, Cut, Copy, Paste, Paste Special, Delete, Select All, Find, Find and Replace, Fill, Clear Contents, Clear Formats. | M | P1 |
| FR-U04 | **View** menu: Zoom, Freeze Panes, Split Window, Show Gridlines, Show Formulas, Show Headers, Full Screen, Formula Bar, Status Bar, Toolbar, Dark appearance. | M | P1 |
| FR-U05 | **Window** menu: Minimise, Zoom, New Window, Bring All to Front, and the list of open documents. | M | P1 |
| FR-U06 | Recommended additional menus: **Insert** (rows, columns, sheets, function, chart, comment, hyperlink), **Format** (cells, font, colours, borders, number, conditional, styles), **Sheet** (add, rename, move, hide, tab colour, protect), **Data** (sort, filter, validation, subtotal, pivot), **Tools** (function wizard, recalculate, options), **Help**. | S | P1 (Insert, Format, Sheet) / P2 (Data, Tools, Help) |
| FR-U07 | **Toolbar** with icons for the most used commands: New, Open, Save, Export PDF, Print, Undo, Redo, Cut, Copy, Paste, Bold, Italic, Underline, Font family, Font size, Text colour, Background colour, Borders, Alignment, Wrap, Number format, Insert function, Sort, Filter, Insert chart (P3). | M | P1 |
| FR-U08 | Toolbar icons have a tooltip with the command name and shortcut, and are available in light and dark appearance. | M | P1 |
| FR-U09 | The toolbar and the formula bar can be shown, hidden, and customised (add or remove buttons). | S | P2 |
| FR-U10 | Every command works with the keyboard, and the shortcuts follow macOS conventions (Cmd instead of Ctrl). | M | P1 |
| FR-U11 | Command palette (Cmd+Shift+P) listing every command by name. | C | P2 |
| FR-U12 | Status bar: sheet name, selection sum, average, count, zoom level. | S | P1 |
| FR-U13 | Native macOS integration: standard menu bar, full screen, window tabs, Services menu entries. | S | P1 |

### 5.7 Data tools

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-D01 | Sort a range by one or more columns, ascending or descending, with and without a header row. | M | P2 |
| FR-D02 | AutoFilter on a range header: filter by value, by condition, and by colour. | M | P2 |
| FR-D03 | Standard filter with multiple conditions. | S | P2 |
| FR-D04 | Subtotals: group rows by a column and apply a function to each group. | S | P2 |
| FR-D05 | Pivot tables: create from a range, choose rows, columns, values, and aggregation, refresh on demand. | S | P3 |
| FR-D06 | Consolidate ranges from several sheets into one. | C | P3 |
| FR-D07 | Goal seek: find the input value that gives a target result for a formula. | C | Later |
| FR-D08 | Scenarios and data tables (what-if analysis). | C | Later |

### 5.8 Charts and objects

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-C01 | Charts: column, bar, line, area, pie, scatter. Created from a range, placed on a sheet, edited, and stored in ODS. | M | P3 |
| FR-C02 | Chart styling: title, axis titles, legend position, series colours, data labels. | S | P3 |
| FR-C03 | Chart types: stacked, percent-stacked, donut, bubble, stock, combined column and line. | C | P3 |
| FR-C04 | Images inserted into a sheet (PNG, JPEG, SVG), stored in the ODS file. | S | P2 |
| FR-C05 | Basic shapes and text boxes. | C | Later |

### 5.9 Printing and display

| ID | Requirement | Pri | Phase |
|---|---|---|---|
| FR-P01 | Freeze panes: top rows and left columns. | M | P2 |
| FR-P02 | Split window into four panes. | C | P2 |
| FR-P03 | Print setup: paper size, orientation, margins, scale, print area, print titles (repeated rows and columns). | S | P2 |
| FR-P04 | Page headers and footers with page numbers, sheet name, date, and custom text. | S | P2 |
| FR-P05 | Zoom from 10% to 400%. | M | P1 |
| FR-P06 | Find and replace (FR-E08) and go-to-cell (Cmd+G). | M | P1 |

## 6. Non-functional requirements

| ID | Requirement |
|---|---|
| NFR-01 | **Platforms.** macOS 13 or later, Apple Silicon and Intel (minimum version to be confirmed, Q6). Linux and Windows in P3. |
| NFR-02 | **Capacity.** A sheet supports 1,048,576 rows and 16,384 columns, the same limits as current LibreOffice Calc. Storage is sparse. |
| NFR-03 | **Data integrity.** Save is atomic. No silent data loss on crash. Recovery copies are written during editing (FR-F11). |
| NFR-04 | **Offline and privacy.** No network calls and no telemetry in the application. |
| NFR-05 | **Accessibility.** Every command is reachable by keyboard. The UI respects the system font size and light and dark appearance. VoiceOver support is planned after P3. |
| NFR-06 | **Localisation.** All UI strings go through Qt's translation system from P1. English is the first language. Function names are stored in English in the file, as OpenFormula requires. |
| NFR-07 | **Licence.** The project is released under the **MIT licence**. Dependencies must be compatible with MIT. Qt (LGPL-3.0) is linked dynamically. Every dependency is listed in the architecture document, section 3. |
| NFR-08 | **Interoperability.** ODS files conform to ODF 1.2 and open in LibreOffice without repair prompts. Verified by a file corpus in CI (architecture section 9.2). |
| NFR-09 | **Quality gates.** Unit tests for all engine code. CI passes before a change is merged. Code is formatted with `clang-format`. |
| NFR-10 | **Icons.** Every toolbar icon comes from an icon set whose licence is compatible with MIT, or is created for this project. Each set is recorded with its licence. |

## 7. Use of formats and proprietary standards

- **Native format:** ODS, the OpenDocument standard (ISO/IEC 26300). Read and write.
- **Interchange:** CSV, TSV, plain text, ODF Flat XML, HTML, Markdown, PDF (export).
- **Not supported:** XLS, XLSX, and other proprietary binary spreadsheet formats, for reading or writing.

## 8. Constraints and assumptions

- The team is small: one developer with AI assistance. Every feature must be justified by a requirement in this document.
- Qt 6 is the only UI framework (architecture D2, D4).
- The engine is written from scratch. LibreOffice and other spreadsheet engines are not embedded or linked.
- ODS support is written by us. Only a small, permissive ZIP library and an XML parser are used (architecture section 3).
- Development happens on macOS first. Linux and Windows code paths are kept portable but are tested on those platforms only in P3.
- Functions are implemented from the OpenFormula specification and from observed Calc behaviour, not by copying LibreOffice source code, to keep the MIT licence clean.

## 9. Key user flows (P1)

1. **Create a budget.** Open the app → a blank `Sheet1` appears → type labels and numbers → type `=SUM(B2:B10)` → the total updates when a value changes → save with Cmd+S as an `.ods` file.
2. **Reopen in LibreOffice.** Save a file in Tableur → open it in LibreOffice Calc → the sheet, formulas, colours, and column widths are the same.
3. **Import a CSV.** File → Import CSV → choose separator and encoding → preview → import into a new sheet.
4. **Format a header.** Select `A1:D1` → click Bold on the toolbar → pick a background colour → change the font size → the header is styled, undoable, and saved.
5. **Fix a mistake.** Edit a value → Cmd+Z → the previous value returns and dependent formulas recalculate.
6. **Recover work.** The app crashes during editing → on the next start, a recovery dialog offers the autosaved copy.

## 10. Open questions

| ID | Question | Needed before |
|---|---|---|
| Q1 | ~~Project licence~~ **Resolved:** MIT. | — |
| Q2 | Formula separator in the UI. Proposed: accept `,` and `;`, store OpenFormula. | P1 |
| Q3 | ~~Native file format~~ **Resolved:** ODS. Product name "Tableur" is still provisional. Is it final? | P1 |
| Q4 | Apple Developer account for code signing and notarisation. Available? | P1 release |
| Q5 | ~~XLSX~~ **Resolved:** excluded. | — |
| Q6 | Minimum macOS version. Proposed: macOS 13. | P1 |
| Q7 | Chart priority inside P3: should charts come before pivot tables? | P3 planning |
| Q8 | Pivot tables: in P3 as proposed, or later? | P3 planning |
| Q9 | ~~Icon set~~ **Resolved:** the platform icons with letter buttons are kept. Lucide and Tabler were compared and not adopted. | — |
| Q10 | Should P2 include the full function set, or should it be split across P2 and P3 as proposed (FR-M11 in P3)? | P2 planning |

## 11. Change log

| Date | Change | Rationale |
|---|---|---|
| 2026-12-11 | Icon set resolved (Q9): the current toolbar icons are kept. | Owner chose them after comparing Lucide and Tabler renders. |
| 2026-12-09 | Initial draft (v1). | Project kick-off. |
| 2026-12-11 | Performance targets removed from the PRD. Benchmarks are not gating; they are tracked as measurements only. | Owner decision: a milestone must not fail on a benchmark. |
| 2026-12-10 | Draft v2. Native format changed from SQLite to ODS. XLSX excluded. MIT licence. Formulas expanded to the full OpenFormula and Calc function set in waves. Full formatting (fonts, colours, borders, number formats, rich text) moved into P1–P2. Menus File, Edit, View, Window required; toolbar with icons specified. Phases P1–P3 replace the M0–M11 scope lists. | Owner requirements for interoperability, formula breadth, and interface. |
