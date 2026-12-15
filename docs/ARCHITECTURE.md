# Architecture — Tableur

Status: **Draft, fresh start.** This document holds the rules that apply to Tableur specifically. The decisions
behind them are in [decisions/README.md](decisions/README.md) (ADR numbers are cited below). The product
requirements are in [PRD.md](PRD.md), the plan in [ROADMAP.md](ROADMAP.md), and the engine contract in
[engine/API.md](engine/API.md).

## 1. Overview

Tableur is a desktop spreadsheet application inspired by LibreOffice Calc. It has three parts:

| Area | Path | Depends on | Role |
|---|---|---|---|
| Engine | `src/engine`, `include/tableur/engine` | Standard C++20, pugixml, libzip | Workbook model, formulas, recalculation, undo, file formats. No Qt. |
| UI | `src/ui` | Engine public API, Qt 6 Widgets | Window, grid, menus, toolbar, dialogs. |
| Application | `src/app` | UI | Entry point. |

Tests: `tests/engine` (engine unit and contract tests), `tests/ui` (UI tests, offscreen), and `tests/fakes`
(the in-memory fake engine used by UI tests).

## 2. Boundary rules

- **The engine does not depend on Qt** (ADR-0008). CMake fails the configuration if it does.
- **The UI uses only the public engine API** (ADR-0018): the headers in `include/tableur/engine/` and the contract in
  [engine/API.md](engine/API.md). It never includes engine internals under `src/engine`.
- **The fake engine** in `tests/fakes` implements the same API and must pass the same contract tests as the real
  engine. Its behaviour is kept in step with `engine/API.md`.
- **A boundary check** fails the build when a file under `src/ui` includes a header from `src/engine`. It is
  planned with the first UI milestone (F9).
- **Qt types never appear in the engine API.** Strings are UTF-8 `std::string`. Conversions to and from `QString`
  happen in the UI.

## 3. Engine behaviour

These are decided (ADR-0018 and the owner's decisions of 2026-12-15):

- **Single-threaded.** All engine calls come from the UI thread. The engine starts no threads.
- **Display text is produced by the engine.** `CellView::text` is formatted with the cell's number format, date
  rules and the document's locale. The UI does not format values.
- **Undo is owned by the engine.** Every command that changes the workbook adds one undo entry. The history is
  in memory and is not saved to the file.
- **Save and recovery are owned by the engine.** `save` writes to a temporary file and renames it over the target,
  so an interrupted save leaves the previous file (FR-F03). Recovery copies are written on request (FR-F11); the
  engine starts no timer.
- **Clipboard.** The engine produces the text and formula forms of a range. The UI writes them to the system
  pasteboard.
- **Limits.** 1,048,576 rows and 16,384 columns per sheet (NFR-02). Calls outside the limit return
  `EngineError::OutOfRange`.
- **No cancellation or progress reporting.** Long operations are synchronous. Large CSV import is not needed.
- **Errors are values.** Calls return `Result<T>`. Nothing throws across the public API.
- **Change events.** After each successful command, listeners receive one `ChangeSet` (cells, sheets, structure).

## 4. Formulas

- **Two syntaxes, one tree** (ADR-0009). The UI and user input use A1 syntax; files store OpenFormula text. Both
  share one abstract syntax tree.
- **Sheet references use a dot** (`Sheet1.A1`). The bang form (`Sheet1!A1`) is not accepted.
- **Separators:** the UI accepts `,` or `;` (PRD Q2, proposed).
- **Recalculation on open.** Every formula is recalculated when a file is opened, so the displayed value follows
  the formula (ADR-0010). Cached values are still written, so other applications show the same numbers.
- **Cycles** show `#CIRC!` and never hang.
- **Structure edits** (insert, delete, sort, paste) rewrite references. A formula that does not parse is left
  unchanged by a structure edit.
- **Golden tests** compare results with LibreOffice Calc for each supported function. Each wave of functions has
  its own list (PRD section 5.4).

## 5. File format

- **Native format: ODS** (OpenDocument Spreadsheet, ODF 1.2) (ADR-0006). CSV is supported for one sheet.
- **Package:** ZIP via libzip, with the `mimetype` entry stored first and uncompressed. XML parts via pugixml, held in
  memory as DOM trees (ADR-0012). A streaming reader is the fallback if large files are too slow (risk R14).
- **Unknown content is preserved** on save: ZIP entries and XML elements Tableur does not understand are written
  back unchanged (ADR-0011). Preserved content can be stale if the user changes what it refers to.
- **Files from newer ODF versions** open read-only with a clear message (FR-F13).
- **Files with unsupported features** open with the supported content and a warning that lists what was skipped
  (FR-F14). The load report is not built yet.

## 6. Styles and content

- Each distinct cell style is stored once in a style pool. Cells hold a 32-bit style ID (ADR-0016). The ODS writer
  deduplicates automatic styles from the pool.
- Rich text is plain text plus runs with an offset, a length and style overrides. Runs are written to ODS as text
  spans. Rich text is built in phase P2, not in the first version.

## 7. User interface

- **Qt 6, Widgets only** (ADR-0003, ADR-0005). The minimum is Qt 6.5. The grid is a `QAbstractScrollArea`
  subclass that paints cells itself. Its geometry is a separate class so it can be tested without a display.
- **One window per document**, each with a shared `ActionRegistry`. Menus, toolbar and shortcuts all take their
  commands from the registry (ADR-0015). Adding a command means adding it once.
- **Shortcuts follow macOS conventions** (Cmd instead of Ctrl) where a standard key exists (PRD FR-U10).
- **Toolbar icons** are the platform icons plus letter buttons for bold, italic, underline and colours (ADR-0013).
  The choice of an icon set is still open (PRD Q9).
- **UI strings** go through Qt's translation system from phase P1. English is the first language (NFR-06).

## 8. Platform and build

- **C++20** (ADR-0002), built with Apple Clang on macOS. Linux and Windows are later phases (M10 and M11 in the old
  roadmap, to be re-planned).
- **CMake 3.25 or later, with presets** (ADR-0004): `macos-debug`, `macos-release`, `linux-debug`. Qt is found
  through `TABLEUR_QT_PREFIX`.
- **Third-party libraries are pinned** to exact tags in `CMakeLists.txt` and fetched at configure time:
  pugixml v1.15, libzip v1.11.4, GoogleTest v1.17.0.
- **Licence:** MIT (ADR-0001). Every new dependency needs a licence check first. Qt (LGPL-3.0) is linked
  dynamically.
- **Formatting:** `.clang-format` (LLVM base, 4-space indent, 100 columns) and `.editorconfig`.
- **No continuous integration** (ADR-0014). The workflow file stays in the repository but is disabled on GitHub.
  Tests run locally with `ctest --preset macos-debug`, and the build is checked with
  `cmake --build --preset macos-debug`.
- **UI tests run offscreen** with `QT_QPA_PLATFORM=offscreen`.

## 9. Documentation rules

- **Decisions:** all ADRs are in [decisions/README.md](decisions/README.md), in number order. New ADRs are added to
  that file with context, decision, alternatives considered and consequences.
- **Engine API:** every change to `include/tableur/engine/` updates [engine/API.md](engine/API.md) and its
  changelog in the same change. Breaking changes need an ADR and owner approval (the API review rule, section 9
  of that file, approved 2026-12-15).
- **Roadmap:** [ROADMAP.md](ROADMAP.md) holds milestones F0 to F11 with their exit criteria. A milestone's status
  changes in the same change that starts or finishes it.
- **Commits reference milestones**, for example `Refs: F2`.
- **Product requirement changes** use a `docs(prd)` commit with the rationale in the body (PRD section 11).

## 10. Open decisions

These are listed in [ROADMAP.md](ROADMAP.md) section 2: milestone order (whether the UI shell may come before the
file format), signing account (PRD Q4), minimum macOS version (PRD Q6), and restoring CI (ADR-0014).
