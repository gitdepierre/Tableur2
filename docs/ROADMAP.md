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

Phase P2 (Calc parity for daily work) and P3 (advanced features) follow after F11, one milestone list per phase, and
are planned when P1 is done.

## 2. Open decisions

| ID | Question | Needed before |
|---|---|---|
| OD-1 | Milestone order: is F9 (UI shell) allowed before F6 (file format), so the UI can be tried earlier? | F9 |
| OD-2 | Apple Developer account for signing and notarisation (PRD Q4). | First release |
| OD-3 | Minimum macOS version (PRD Q6, proposed macOS 13). | F9 |
| OD-4 | Whether to restore CI (ADR-0014) once the engine has tests. | F11 |

## 3. Change log

| Date | Change |
|---|---|
| 2026-12-15 | Fresh start. Old code and roadmap removed (kept in git history). Libraries and build configuration kept. Draft roadmap written. |
