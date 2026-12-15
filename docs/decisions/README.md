# Architecture Decision Records (merged)

All ADRs are in this single file, in order. Records follow Michael Nygard's format: context, decision,
consequences. Each record cites its decision number (D1 to D20) from
[the architecture document](../architecture/ARCHITECTURE.md).

Status: ADR-0001 to ADR-0013 are **Accepted** (approved by the owner, 2026-12-10). ADR-0014 to ADR-0017
are **Accepted** by the owner on 2026-12-11 (D7, D11, D15 and D17). New records start as **Proposed** until
the owner approves them (see [TASKS](../TASKS.md)).

The individual files were merged into this document so that a new start can use the decisions as one
reference. Earlier per-file versions remain in git history.

## Index

| ADR | Title | Decision | Status |
|---|---|---|---|
| [ADR-0001](#adr-0001-mit-licence-for-tableur-d14) | MIT licence | D14 | Accepted |
| [ADR-0002](#adr-0002-c20-as-the-implementation-language-d1) | C++20 | D1 | Accepted |
| [ADR-0003](#adr-0003-qt-6-as-the-ui-framework-d2) | Qt 6 | D2 | Accepted |
| [ADR-0004](#adr-0004-cmake-with-presets-d3) | CMake with presets | D3 | Accepted |
| [ADR-0005](#adr-0005-qt-widgets-with-a-custom-grid-view-not-qml-d4) | Qt Widgets with custom grid | D4 | Accepted |
| [ADR-0006](#adr-0006-ods-is-the-native-file-format-d5) | ODS native format | D5 | Accepted |
| [ADR-0007](#adr-0007-googletest-for-unit-tests-d6) | GoogleTest | D6 | Accepted |
| [ADR-0008](#adr-0008-the-core-library-does-not-depend-on-qt-d8) | Core is Qt-free | D8 | Accepted |
| [ADR-0009](#adr-0009-formula-engine-written-from-scratch-one-ast-two-syntaxes-d9) | Formula engine | D9 | Accepted |
| [ADR-0010](#adr-0010-cached-values-are-written-all-formulas-are-recalculated-on-open-d10) | Cached values and recalculation on open | D10 | Accepted |
| [ADR-0011](#adr-0011-unknown-ods-parts-are-preserved-verbatim-d12) | Preserve unknown content | D12 | Accepted |
| [ADR-0012](#adr-0012-libzip-for-zip-and-pugixml-for-xml-d13) | libzip and pugixml | D13 | Accepted |
| [ADR-0013](#adr-0013-toolbar-icons-platform-icons-and-letter-buttons-for-now-d16-revised) | Toolbar icons (revised) | D16 | Accepted |
| [ADR-0014](#adr-0014-no-continuous-integration-for-now-d7) | No continuous integration for now | D7 | Accepted |
| [ADR-0015](#adr-0015-one-window-per-document-with-a-shared-action-registry-d11) | One window per document, shared action registry | D11 | Accepted |
| [ADR-0016](#adr-0016-shared-cell-styles-and-rich-text-as-runs-d15) | Shared cell styles and rich text runs | D15 | Accepted |
| [ADR-0017](#adr-0017-product-phases-replace-the-fixed-milestone-list-for-scope-d17) | Product phases replace the fixed milestone list | D17 | Accepted |
| [ADR-0018](#adr-0018-engine-and-ui-are-separated-by-a-public-api-contract) | Engine and UI separated by a public API contract | D18 (new) | Accepted |
| [ADR-0019](#adr-0019-undo-keeps-snapshots-of-the-workbook) | Undo keeps snapshots of the workbook | F5 | Proposed |

---

## ADR-0001: MIT licence for Tableur (D14)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

Tableur must be usable and redistributable with few conditions, and every dependency must be compatible with it (PRD Q1).

### Decision

Tableur is released under the MIT licence (LICENSE, 2026). Dependencies must be MIT, BSD or similar: libzip (BSD-3-Clause), pugixml (MIT), GoogleTest (BSD-3-Clause), Qt 6 (LGPL-3.0 for the modules used, used as a dynamic library).

### Consequences

Qt under LGPL needs the app to allow relinking or dynamic linking; the macOS bundle uses dynamic Qt frameworks, so this holds. Any new dependency needs a licence check first.

---

## ADR-0002: C++20 as the implementation language (D1)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

A desktop spreadsheet needs fast numeric code and a mature GUI toolkit. The team targets macOS first and Linux and Windows later.

### Decision

The code is C++20, built with Apple Clang on macOS (CMake sets cxx_std_20 on the core library).

### Consequences

Builds need a C++20 compiler on every platform. Modern library features (std::optional, std::variant, ranges where used) are available.

---

## ADR-0003: Qt 6 as the UI framework (D2)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

The UI needs native menus, a toolbar, dialogs, printing and a custom-painted grid on macOS, Linux and Windows.

### Decision

Qt 6 (Core, Gui, Widgets) is used for the application and the UI library. The minimum is Qt 6.5; the build was checked with Qt 6.12.1 from Homebrew. The core library does not use Qt (see ADR-0008). The Qt SVG module was removed from the build when the icon work was reverted (ADR-0013).

### Consequences

The app needs Qt installed at build time; the Homebrew path is set with TABLEUR_QT_PREFIX. A major Qt upgrade may need UI changes.

---

## ADR-0004: CMake with presets (D3)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

The project must build the same way on each platform, and the commands must be short to type.

### Decision

CMake 3.25 or later, with CMakePresets.json. The macos-debug and macos-release presets are the first. Dependencies are fetched with FetchContent or found on the system.

### Consequences

Developers need CMake 3.25 or later. Each platform will add its own preset in its own phase.

---

## ADR-0005: Qt Widgets with a custom grid view, not QML (D4)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

The grid needs exact control of painting, selection and keyboard input, and the app needs standard desktop menus and dialogs.

### Decision

The UI is Qt Widgets. The spreadsheet grid is a QAbstractScrollArea subclass that paints the cells itself (src/ui/grid/grid_view.cpp). Geometry is in a separate class (grid_geometry) so it can be tested without a display.

### Consequences

The grid must be measured for speed (gate G4 in docs/ROADMAP.md). It has not been measured yet, so this decision is not confirmed until T-M5-01 is done.

---

## ADR-0006: ODS is the native file format (D5)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

The file format must be open, readable by other office applications, and able to hold formulas, formats and sheets (PRD FR-F). SQLite was the first plan and is withdrawn.

### Decision

Tableur saves and opens OpenDocument spreadsheets (ODF 1.2). Formulas are stored as OpenFormula text. CSV is supported for import and export of one sheet.

### Consequences

The ODF reader and writer must cover the subset Tableur writes. Unknown parts are kept (ADR-0011). Interop is checked with LibreOffice (T-M2-02).

---

## ADR-0007: GoogleTest for unit tests (D6)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

The core and UI code need automated tests that run offscreen on CI and locally.

### Decision

GoogleTest is fetched with FetchContent. ctest runs the core and UI test binaries. The UI tests run with QT_QPA_PLATFORM=offscreen.

### Consequences

Tests need a network fetch on the first configure, or a local copy of GoogleTest.

---

## ADR-0008: The core library does not depend on Qt (D8)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

Business logic must be testable and reusable without a display, and must stay separate from the UI (CLAUDE.md).

### Decision

tableur_core is a static library that does not link Qt. CMake fails the configuration if it does. The UI library (tableur_ui) depends on core and Qt.

### Consequences

Qt types cannot appear in the core API. Conversions between Qt strings and std::string happen in the UI layer.

---

## ADR-0009: Formula engine written from scratch, one AST, two syntaxes (D9)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

Formulas must be compatible with the spreadsheet conventions users know, and must be stored in a standard form (OpenFormula).

### Decision

The formula engine (lexer, parser, printer, evaluator, function registry) is written in core. The A1 syntax is used in the UI and stored input; the OpenFormula text is written to ODS. Both syntaxes share one AST. Sheet references use a dot (Sheet1.A1), and the bang form is not accepted.

### Consequences

Each function is added to the registry with its own tests. Formula references are rewritten on insert, delete, sort and paste. A formula that does not parse is left unchanged by structure edits.

---

## ADR-0010: Cached values are written; all formulas are recalculated on open (D10)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

Other applications must show the right numbers without recalculating, and Tableur must never show a stale value.

### Decision

Each formula cell is written with its last computed value (office:value). On open, every formula is recalculated, so the displayed value always follows the formula. Recalculation is a full pass with cycle detection (#CIRC!).

### Consequences

Opening large files costs a full recalculation. Incremental recalculation is planned in M4 and is not done yet.

---

## ADR-0011: Unknown ODS parts are preserved verbatim (D12)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

A file from LibreOffice may hold features Tableur does not support yet. Losing them on save is not acceptable (PRD FR-F14).

### Decision

ZIP entries and XML elements that Tableur does not understand are kept and written back on save. The test KeepsUnknownPartsAcrossASave covers the ZIP entries.

### Consequences

Preserved content can be stale if the user changes what it refers to. A load report for skipped features is planned (FR-F14) and is not done yet.

---

## ADR-0012: libzip for ZIP and pugixml for XML (D13)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

ODS is a ZIP package of XML parts. The libraries must be small, licence-compatible and well tested.

### Decision

libzip (BSD-3-Clause, with zlib) reads and writes the package, with the mimetype entry stored first and uncompressed. pugixml (MIT) parses and writes the XML parts as DOM trees.

### Consequences

The XML parts are held in memory. A streaming reader is the fallback if large files are slow (risk R14).

---

## ADR-0013: Toolbar icons: platform icons and letter buttons for now (D16, revised)

- **Status:** Accepted (approved by the owner, 2026-12-10).
- **Date:** 2026-12-10

### Context

The toolbar needs recognisable icons. D16 proposed an SVG icon set rendered with Qt Svg.

### Decision

An SVG set (Lucide, ISC licence) was tried and reverted at the owner's request, because the earlier look was preferred. The Qt SVG module was removed from the build. The toolbar uses standard platform icons, and letter buttons for bold, italic, underline and the colours. The icon set is still open (PRD Q9).

### Consequences

The toolbar looks less consistent than a single icon set would. Choosing the icon set is an open owner decision.

---

## ADR-0014: No continuous integration for now (D7)

- **Status:** Accepted (decided by the owner, 2026-12-11).
- **Date:** 2026-12-11

### Context

The architecture planned GitHub Actions with a macOS runner first (D7). A CI workflow was written in `.github/workflows/ci.yml` but was never run on GitHub. The owner disabled the CI workflow on GitHub on 2026-12-11, because it would not work for this project.

### Decision

There is no continuous integration. The CI workflow is disabled on GitHub (`gh workflow disable CI`). Tests are run locally with `ctest --preset macos-debug`, and the build is checked with `cmake --build --preset macos-debug`.

### Consequences

Nothing checks a change automatically before it is merged. Each change is built and tested locally before it is merged into `main`. The workflow file remains in the repository and can be re-enabled when the owner decides to revisit CI.

---

## ADR-0015: One window per document, with a shared action registry (D11)

- **Status:** Accepted (approved by the owner, 2026-12-11).
- **Date:** 2026-12-11

### Context

The menus, toolbar and keyboard shortcuts must all run the same commands. Each document needs its own window, and the Window menu must list every open document.

### Decision

Each document opens in its own window. A shared `ActionRegistry` defines every command once. The menus, the toolbar and the shortcuts all take their actions from the registry. The toolbar can be customised later, and the customisation is saved in the preferences.

### Consequences

Adding a command means adding it once in the registry. Today the app has one main window and wires its menus and toolbar separately, so the registry is a later change. Shortcuts use the macOS standard keys where they exist.

---

## ADR-0016: Shared cell styles, and rich text as runs (D15)

- **Status:** Accepted (approved by the owner, 2026-12-11).
- **Date:** 2026-12-11

### Context

Large sheets are often formatted the same way in many cells. Storing a full format on every cell wastes memory. Some cells also need mixed formatting inside one cell, such as a bold word.

### Decision

Each distinct cell style is stored once in a `StylePool`. Cells hold a 32-bit `StyleId` that points to it. Rich text is a cell's plain text plus a list of runs, each with an offset, a length and style overrides. Runs are written to ODS as text spans.

### Consequences

Identical formats share one entry, and the ODS writer deduplicates automatic styles from the pool. Rich text is not built yet; overrides are limited to font attributes and colour, and only from phase P2.

---

## ADR-0017: Product phases replace the fixed milestone list for scope (D17)

- **Status:** Accepted (approved by the owner, 2026-12-11).
- **Date:** 2026-12-11

### Context

The milestone list (M0 to M9) fixes the order of the work, but the product scope is planned in larger phases.

### Decision

The product is planned in phases P1 to P3. These phases set the scope. The roadmap is revised after each review, and the milestones inside a phase remain the unit of delivery.

### Consequences

Scope changes are made per phase and recorded in the roadmap change log. Work that belongs to a later phase, such as charts and pivot tables, is not started in the current phase without a roadmap change.

---

## ADR-0018: Engine and UI are separated by a public API contract

- **Status:** Accepted (approved by the owner, 2026-12-15).
- **Date:** 2026-12-15

### Context

The first version grew with the UI and the engine sharing code paths, so any UI work needed the whole
engine in context. The next version is built engine first. The UI is then built against the engine's
public surface only, without reading the engine's internals.

### Decision

1. **Public API folder.** Only the public headers live in `include/tableur/engine/`. Everything else
   (parser internals, the model, the ODS writer) stays in `src/core/`. The engine exports only
   `include/`, and the UI target cannot include `src/core/` headers.
2. **Facade.** A single class, `Workbook`, is the only entry point. Commands go in as plain calls
   (`setCell`, `insertRows`, `sort`, `undo`, `redo`). Results come out as value snapshots (`CellView`:
   display text, value, error, style id) with no pointers into internal storage. Errors are returned
   values, not exceptions that cross the boundary.
3. **Change events.** The engine reports which ranges changed through a listener, so the UI repaints
   without reading engine state directly.
4. **No Qt types** in the engine API. Qt string conversions happen in the UI.
5. **API reference.** `docs/engine/API.md` documents each public call (preconditions, ownership, thread
   rules, errors, an example). It is generated from the headers with Doxygen. Every API change is logged
   in a changelog in the same change.
6. **Contract tests.** The engine's contract tests use only the facade. Internal unit tests can stay.
7. **Fake engine.** A small in-memory implementation of the facade lets UI tests run without the engine.
8. **Boundary check.** A script fails the build if a file under `src/ui/` includes a header from
   `src/core/`.

### Consequences

The facade must be designed before the UI needs it. Changing it later costs more, so the engine starts
with the facade and adds only the calls the UI needs. A UI session needs `include/`, `docs/engine/API.md`
and the fake engine, not the engine's source. The engine API doc and changelog change with the engine.

### Decisions on the open points (owner, 2026-12-15)

- **Threading:** the engine is single-threaded. All calls come from the UI thread.
- **Display text:** the engine formats `CellView.text` (number formats, dates, currency, locale).
- **Undo:** the engine owns the undo history.
- **Long operations:** no cancellation or progress reporting. Large CSV import is not needed.
- **Limits:** 1,048,576 rows and 16,384 columns (NFR-02) are accepted.
- **Clipboard:** the engine produces the text and formula forms of a range; the UI writes them to the pasteboard.
- **Save and recovery:** the engine owns atomic save (FR-F03) and recovery copies (FR-F11).
- **API review:** approved by the owner on 2026-12-15. The rule is in [docs/engine/API.md](../engine/API.md), section 9.

The contract is in [docs/engine/API.md](../engine/API.md).

---

## ADR-0019: Undo keeps snapshots of the workbook

- **Status:** Proposed (F5 implementation; awaiting owner approval).
- **Date:** 2026-12-15

### Context

Undo and redo are owned by the engine (ADR-0018, FR-E04). Every command that changes the workbook, including
sheet and structure edits, must be reversible. Commands mix content changes, formula rewrites and
recalculation, so an inverse for each command would be large and easy to get wrong.

### Decision

Before a command changes anything, the engine copies the workbook content (sheets, cells, formulas and
values) onto an undo stack. Undo restores the last copy and moves the current content to the redo stack.
The stacks are kept in memory, are not saved to the file, and are capped at 200 steps.

### Alternatives considered

- **Inverse commands** (for example "clear this cell" for "set this cell"). Small per command, but every
  structure edit would need its own inverse, including the formula rewrites.
- **Operation log replayed from the start.** Simple to store, but slow for long sessions.

### Consequences

Memory grows with the size of the workbook for each step, up to the cap. The copies share formula trees
(they are immutable), so the cost is mainly the cell maps. If this becomes a problem for large sheets,
inverse commands can replace the snapshots for cell edits later, without changing the public API.

