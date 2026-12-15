# Changelog

All notable changes to this project are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/).

## [Unreleased]

### Added
- Engine: ODS open, save (atomic), recovery copies and preservation of unknown package parts (F6).
- Engine: CSV and TSV import and export, with separator, decimal mark and encoding (F7).
- Engine: cell styles and number formats, stored once per style; partial style updates by range (F8).
- Engine: copy, paste (formulas shift their relative references), paste text and range clearing (F10).
- UI: Qt window with a painted grid, sheet tabs, formula bar, name box and status line (F9).
- UI: document windows with a Window list, Open Recent, Save a Copy, Close, Full Screen, Find, Insert and
  Delete rows and columns, Go to Cell, Fill Down and Right, Clear Formats, backup copies before a save, and
  status bar sums (F12).
- UI: thin borders, hidden rows and columns, column widths and row heights by value, text formatting (F12).
- UI: toolbar with the most used commands, View, Window and Sheet menus (add, rename, delete sheets), Select All,
  selection, in-cell editing, Edit commands (Cut, Copy, Paste, Clear), Format commands, CSV import and
  export, recovery copies every minute with a recovery prompt at start (F10, F11).
- Tests: 231 core and UI tests, including the PRD section 9 flows and a contract suite that the engine and the
  fake engine both pass.

### Known limits
- Opening in LibreOffice Calc is not verified yet (LibreOffice is not installed on the build machine).
- Dates are shown as serial numbers; date formats are not implemented.
- Formatting and clearing an area are limited to 1,000,000 cells; whole-column formatting is not supported.
- Unknown XML inside content.xml is not kept on save; unknown zip parts are.
- Border styles, drag-resizing and auto-fit of columns and rows, zoom, freeze panes, export and print are still open (F12). Many other P1 interface requirements are open too: listed in the roadmap (F12): one window per document, fonts and underline, borders, column resizing, row and column insert in the UI, find, zoom, export and print.

### Changed
- Fresh start: the first version's engine, UI, tests and scripts were removed. The build configuration
  and the pinned third-party libraries (libzip, pugixml, GoogleTest, Qt) are kept.
- Documentation: ADRs merged into one file (ADR-0018 added), engine API contract drafted, roadmap rewritten.
