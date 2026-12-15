# Engine API (draft)

Status: **Draft.** This is the public contract of the engine (`include/tableur/engine/`), defined by
[ADR-0018](../decisions/README.md#adr-0018-engine-and-ui-are-separated-by-a-public-api-contract). The value types
and the sheet and cell facade (F1 and F2) are implemented. The rest is planned. The UI is built against this
document and the fake engine, not against `src/core/`.

Review of this document and of every API change: **approved by the owner, 2026-12-15** (see section 9).

## 1. Rules for every call

- **Single-threaded.** All calls are made from one thread. The engine does not start threads. The UI calls the
  engine on the main thread.
- **No Qt types.** Strings are `std::string` (UTF-8). Numbers are `double`, integers are `std::int64_t`.
- **Errors are values.** A call returns `Result<T>` (value or `EngineError`). Nothing throws across this boundary.
- **Snapshots, not references.** Results are copies. A `CellView` stays valid after later edits.
- **Display text is produced by the engine.** `CellView::text` is the string the UI shows, formatted with the
  cell's number format, date rules and the document's locale. The UI does not format values itself.
- **Limits:** 1,048,576 rows and 16,384 columns per sheet (NFR-02). Calls outside the limit return
  `EngineError::OutOfRange`.
- **Long operations are synchronous.** There is no cancellation or progress reporting in this version. Large CSV
  import is out of scope for now.

## 2. Value types

```cpp
namespace tableur {

struct CellAddress {          // zero-based; A1 is {0, 0}
    std::uint32_t row;        // 0 .. 1'048'575
    std::uint16_t column;     // 0 .. 16'383
};

struct RangeAddress {         // inclusive
    CellAddress first;
    CellAddress last;
};

enum class CellKind { Empty, Number, Text, Boolean, Error };

enum class ErrorValue { Div0, Value, Ref, Name, NA, Num, Null, Circ };

struct CellView {
    CellKind kind;
    double number;            // valid when kind == Number
    std::string text;         // display text, formatted by the engine
    std::string formula;      // A1 syntax with the leading '=', empty if not a formula
    ErrorValue error;         // valid when kind == Error
    StyleId style;            // see section 5
};

struct EngineError {
    enum class Code { OutOfRange, InvalidFormula, NoSuchSheet, NameInUse, NothingToUndo, NothingToRedo,
                      IoFailed, CorruptFile, UnsupportedVersion };
    Code code;
    std::string message;      // English, for logs and tests; the UI maps codes to its own strings
};

template <typename T> class Result;   // a T or an EngineError; `Result<void>` has no value (see note below)

}  // namespace tableur
```

Note: `std::expected` is C++23. ADR-0002 fixes C++20, so the engine defines its own `Result<T>` with the same
shape. The sketch above shows the intent.

## 3. Workbook (the only entry point)

```cpp
class Workbook {
public:
    static Result<Workbook> create();                          // one sheet named "Sheet1" (FR-F01)
    static Result<Workbook> open(const std::filesystem::path& file);   // ODS (FR-F02)

    // Sheets
    Result<SheetId> addSheet(std::string name);               // FR-W01
    Result<void>    renameSheet(SheetId sheet, std::string name);
    Result<void>    removeSheet(SheetId sheet);
    std::vector<SheetInfo> sheets() const;                    // name, id, hidden flag

    // Cells
    Result<void>     setCell(SheetId sheet, CellAddress at, std::string input);   // "=..." is a formula
    Result<CellView> cell(SheetId sheet, CellAddress at) const;
    Result<std::vector<CellView>> range(SheetId sheet, RangeAddress area) const; // row-major

    // Structure (references are adjusted, FR-E11)
    Result<void> insertRows(SheetId sheet, std::uint32_t at, std::uint32_t count);
    Result<void> deleteRows(SheetId sheet, std::uint32_t at, std::uint32_t count);
    Result<void> insertColumns(SheetId sheet, std::uint16_t at, std::uint16_t count);
    Result<void> deleteColumns(SheetId sheet, std::uint16_t at, std::uint16_t count);

    // Undo and redo (the engine owns the history)
    Result<void> undo();
    Result<void> redo();
    bool canUndo() const;
    bool canRedo() const;

    // Clipboard (FR-E05). See section 5 for the details.
    Result<ClipboardPayload> copy(SheetId sheet, RangeAddress area) const;
    Result<void>             paste(SheetId sheet, CellAddress at, const ClipboardPayload& payload);
    Result<void>             pasteText(SheetId sheet, CellAddress at, const std::string& text);
    Result<void>             clearRange(SheetId sheet, RangeAddress area);

    // Save and recovery (engine-side, see section 6)
    Result<void> save(const std::filesystem::path& file);
    Result<void> saveRecoveryCopy();                          // FR-F11
    bool         hasUnsavedChanges() const;

    // Change notifications (section 4)
    using ChangeListener = std::function<void(const ChangeSet&)>;
    ListenerId addChangeListener(ChangeListener listener);
    void       removeChangeListener(ListenerId id);
};
```

Names are a sketch of the planned contract. The final names are fixed when the first version of the facade is
implemented, and the changelog records the result.

## 4. Change notifications

After every successful command, each registered listener receives one `ChangeSet`:

```cpp
struct ChangeSet {
    std::vector<RangeAddress> cellsChanged;   // includes cells changed by recalculation
    std::vector<SheetId> sheetsChanged;       // sheets added, renamed, removed or reordered
    bool structureChanged;                    // rows or columns inserted or deleted
};
```

The listener runs on the calling thread, before the call returns. The UI repaints inside the listener or
after the call; it does not read the engine again to find what changed.

## 5. Styles

- `StyleId` is a 32-bit handle into the workbook's style pool (ADR-0016). It is valid only for the workbook that
  issued it.
- `Workbook::style(StyleId) const` returns a `CellStyle` snapshot: bold, italic, text colour, fill colour,
  horizontal alignment and number format. Borders and fonts other than bold and italic are P2.
- `CellStyle` fields: `bold`, `italic`, `textColor` (0xRRGGBB), `fillColor` (optional 0xRRGGBB), `align`
  (`HorizontalAlign`: General, Left, Center, Right) and `number` (`NumberFormat`: kind General, Fixed or
  Percent; `decimals` 0 to 15; `grouping` for thousands separators).
- `CellView.text` is formatted with the cell's number format. `CellView.number` is the unformatted value.
- Setting a style is a command: `setStyle(sheet, area, CellStyle)`. It applies to empty cells too, and it is
  undoable. Out-of-range values (decimals above 15, colours above 0xFFFFFF) are rejected with OutOfRange.
- `formatRange(sheet, area, StylePatch)` changes only the properties the patch sets, in every cell of the area.
  One undo step. `StylePatch` fields are optional: `bold`, `italic`, `textColor`, `fillColor`, `align`, `number`,
  and `clearFill` removes the fill. `applyPatch` shows the rule for one style.
- Editing a cell keeps its style. Clearing a cell removes its content but keeps a non-default style, as
  spreadsheets do. Dates are still shown as serial numbers; date formats are not part of F8.
- Formatting writes a style to each cell of the area, so an area is limited to 1,000,000 cells. Formatting a
  whole column is not supported yet (it needs column-level styles).

### Text properties (F12)

- `CellStyle` gains `fontFamily` (empty: the default font), `fontSize` (points, 0: the default, otherwise 1 to 400),
  `underline`, `strikethrough` and `wrap`. `StylePatch` gains the matching optional fields.
- They are saved in the ODS file as `style:font-name`, `fo:font-size`, `style:text-underline-style`,
  `style:text-line-through-style` and `fo:wrap-option`. The font name is written without a font declaration, so
  LibreOffice may need the font to be installed.

### Column widths and row heights (F12)

- `setColumnWidth(sheet, column, width)` and `setRowHeight(sheet, row, height)` set a size in pixels at 100% zoom.
  Zero restores the default (96 for columns, 24 for rows). Widths are 8 to 2000, heights are 8 to 1000. Sizes are
  undoable.
- `columnWidths(sheet)` and `rowHeights(sheet)` list the sizes that differ from the default, in index order.
- The ODS file stores them as column and row styles, in inches (96 pixels to the inch) and reads them back.
- Each call is one undo step. Resizing a range of columns is therefore one undo step per column.

### Borders and hidden rows and columns (F12)

- `CellStyle.borders` is a `Borders` value with `top`, `bottom`, `left` and `right`. A border is a thin black line.
  `StylePatch.borders` sets all four edges at once. ODS stores them as solid cell borders; widths and colours are not
  kept yet.
- `setColumnHidden`, `setRowHidden`, `hiddenColumns` and `hiddenRows` hide and show columns and rows. A hidden column
  or row keeps its content and its size. Changes are undoable. ODS stores them with `table:visibility="collapse"`.

### Sheet order, duplication and visibility (F12)

- `moveSheet(sheet, index)` places a sheet at a position among all sheets, hidden ones included.
- `duplicateSheet(sheet)` copies a sheet's content, sizes and hidden rows and columns under the name "Name (2)", or the
  next free number. The copy is visible.
- `setSheetHidden(sheet, hidden)` hides or shows a sheet. Hiding the last visible sheet fails with `LastSheet`. ODS
  stores a hidden sheet with `table:display="false"`.
- All three are undoable. `SheetInfo.hidden` reports visibility.

### Paste Special and replace (F12)

- `pasteSpecial(sheet, at, payload, PasteMode)`. `PasteMode::All` is `paste`. `Values` pastes the value as typed (the shown
  text for a formula) and keeps the destination's formatting. `Formulas` pastes the input and keeps the formatting.
  `Formats` keeps the destination's content and pastes the formatting. Transposing is not done yet.
- `ClipboardCell.valueInput` holds the value for `Values`. Formula results are the shown text, so number formats apply.
- `replaceAll(sheet, search, replacement, FindOptions)` replaces text in each cell's input, formulas included. Options:
  `matchCase`, `wholeCell` and `regex`. With `regex` the search is an ECMAScript pattern and the replacement may use
  `$1` and `$&`; an invalid pattern fails with `InvalidFormula`. It returns the number of cells changed and is one undo
  step.
- `exportFlatOds(file)` writes the whole workbook as one flat ODS XML file (.fods). It does not change the saved state.

### Text exports (F12)

- `exportMarkdown(sheet, file)` writes the shown values of the used area as a Markdown table. The first row is the header.
  A `|` in a cell is written as `\|`.
- `exportHtml(sheet, file)` writes the same values as an HTML document. Cell text is escaped. `sheetAsHtml(sheet)` returns
  that document as a string, for printing and PDF.
- Both are one sheet at a time. Flat ODS is not done.

### Document properties (F12)

- `properties()` and `setProperties(DocumentProperties{title, author, description})`. The properties are undoable and
  saved in the file's `meta.xml` as `dc:title`, `dc:creator` and `dc:description`. A text longer than 1,000 characters
  (10,000 for the description) is refused with `OutOfRange`.

### Dates (F12)

- `NumberFormatKind::Date` shows a day serial as yyyy-mm-dd. Format > Date applies it.
- `setCell` reads a typed yyyy-mm-dd date from 1900 to 9999 as its day serial. A cell with no number format gets the
  Date format. Dates before 1900 and other patterns stay text.
- `dates::parseIsoDate` and `dates::formatIsoDate` are the conversions. Serials count days from 1899-12-30.

### Read-only files (F12, FR-F13)

- A file written by a newer ODF version opens read-only. `isReadOnly()` reports it. Every change, undo, redo, import and
  `save` fails with `EngineError::Code::ReadOnly`. Reading, exports and `saveRecoveryCopy` still work.

## 5a. Clipboard and editing (F10)

- `CellView::input` is the text that re-enters a cell when it is edited: the formula with its leading `=`, or the
  value as General text. It is not the formatted `text`, so a number that shows as `1,234.50` edits as `1234.5`.
- `copy(sheet, area)` returns a `ClipboardPayload`: the cells' inputs and styles (row-major), and `text`, the
  tab-separated display text for other applications. The area is limited to 1,000,000 cells.
- `paste(sheet, at, payload)` writes the cells with their styles. Relative references in formulas move by the
  distance from the copied area's first cell to `at`; `$` parts stay. A reference that leaves the sheet becomes
  `#REF!`. The paste is one undo step, and every formula is built before anything changes.
- `pasteText(sheet, at, text)` reads tab-separated rows and quoted fields from other applications. Formulas are
  stored as written, with no reference shift.
- `clearRange(sheet, area)` removes the content of the cells in the area and keeps their styles. Styles stay
  when cells are cleared, as in spreadsheets. It is one undo step.

## 5b. Find (F12)

- `find(sheet, text, from)` returns the first cell after `from`, in row order, whose display text contains `text`.
  The match ignores ASCII case only. The search wraps to the start. It returns no cell when nothing matches or the
  text is empty, and an error for an unknown sheet.

## 6. Save and recovery (engine-side)

- `save` writes to a temporary file in the same folder, then renames it over the target (FR-F03). An interrupted
  save leaves the previous file intact.
- `saveRecoveryCopy` writes a recovery file to the application support folder. The UI calls it on a timer; the
  engine does not start the timer (single-threaded, no hidden work).
- `open` returns `CorruptFile` or `UnsupportedVersion` where the file cannot be read safely (FR-F13). Unknown parts
  are kept and written back on save (ADR-0011).

## 7. Undo

- Every command that changes the workbook adds one entry to the history.
- `undo` and `redo` restore the state and emit a `ChangeSet` like any other command.
- The history is in memory. It is not saved to the file.

## 8. Fake engine (for UI tests)

`tests/fakes/fake_workbook.h` implements the same `Workbook` interface in memory, with fixed results for a
few formulas. UI tests use it. The fake must stay in step with this document; a contract test runs the same
cases against the real engine and the fake.

## 9. API review (approved by the owner, 2026-12-15)

Adopted:

1. Every change under `include/tableur/engine/` has a changelog entry in section 10 and a contract test.
2. A change that removes, renames or changes the meaning of a call or type is **breaking**. A breaking change
   needs an ADR before it is merged.
3. The owner approves each breaking change. Additive changes are approved in the same review as the code.
4. This document is the reference. A change to the code that is not reflected here is not complete.

## 10. Changelog

| Date | Change | Approved by |
|---|---|---|
| 2026-12-15 | Draft created from ADR-0018. | Owner (ADR-0018 validated) |
| 2026-12-15 | API review rule (section 9) approved. | Owner |
| 2026-12-15 | F12 (read-only newer files): `isReadOnly`, `EngineError::Code::ReadOnly`; `open` no longer refuses newer files. Behaviour change for newer files only. | Pending owner review (behaviour change) |
| 2026-12-15 | F12 (regex find, flat ODS): `FindOptions::regex`, `exportFlatOds`. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (dates): `NumberFormatKind::Date`, typed ISO dates stored as serials, `dates::parseIsoDate`, `dates::formatIsoDate`. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (document properties): `DocumentProperties`, `properties`, `setProperties`. Saved in meta.xml. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (text exports): `exportMarkdown`, `exportHtml`, `sheetAsHtml`, `ExportFormat`. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (Paste Special, replaceAll): `PasteMode`, `pasteSpecial`, `FindOptions`, `replaceAll`, `ClipboardCell.valueInput`. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (sheet order, duplicate, hidden sheets): `moveSheet`, `duplicateSheet`, `setSheetHidden`, `SheetInfo.hidden`. Saved in ODS. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (borders and hidden rows and columns): `Borders`, `StylePatch.borders`, `setColumnHidden`, `setRowHidden`, `hiddenColumns`, `hiddenRows`. Saved in ODS. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (sizes): `setColumnWidth`, `setRowHeight`, `columnWidths`, `rowHeights`, `AxisSize`. Saved in ODS. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (text properties): `CellStyle` and `StylePatch` gain font family, font size, underline, strikethrough and wrap. Saved in ODS. Additive. | Pending owner review (additive) |
| 2026-12-15 | F12 (find): `Workbook::find`. Additive. Only ASCII case is folded. | Pending owner review (additive) |
| 2026-12-15 | F8 (formatting): `StylePatch`, `applyPatch`, `Workbook::formatRange`. Additive. Areas are limited to 1,000,000 cells. | Pending owner review (additive) |
| 2026-12-15 | F10: `CellView::input`, `copy`, `paste`, `pasteText`, `clearRange`, `ClipboardCell`, `ClipboardPayload`. Additive. Paste shifts relative references and keeps `$` parts. | Pending owner review (additive) |
| 2026-12-15 | F8: `CellStyle`, `NumberFormat`, `HorizontalAlign`, `Workbook::style`, `setStyle`. `CellView.text` now uses the number format. Styles are saved as ODS automatic styles and data styles. Additive. CSV export writes formatted text. | Pending owner review (additive) |
| 2026-12-15 | F7: `importCsv` and `exportCsv` added, with `CsvOptions` and `TextEncoding` (UTF-8, Windows-1252, Automatic). Covers TSV with a tab separator. Imported fields that start with "=" stay text. Additive. | Pending owner review (additive) |
| 2026-12-15 | F6: `Workbook::open`, `save` (atomic, fsync and rename), `saveRecoveryCopy(file)` (the draft had no argument; the UI chooses the recovery file), `hasUnsavedChanges`. ODS read and write for sheets, values, formulas, booleans and dates. Unknown zip parts are kept (ADR-0011). Limits: only zip parts are preserved, not unknown XML inside content.xml; styles.xml is rewritten (styles arrive in F8). Changing `saveRecoveryCopy` is a signature change in a draft call, owner review required. | Pending owner review |
| 2026-12-15 | F5: `insertRows`, `deleteRows`, `insertColumns`, `deleteColumns`, `undo`, `redo`, `canUndo`, `canRedo` implemented. `SheetRange` and `ChangeSet::changedRanges` added so that a change names its sheet (additive; `cellsChanged` is kept). Undo history is kept in memory, capped at 200 steps. Additive. | Pending owner review (additive) |
| 2026-12-15 | F4: `ChangeSet`, `ListenerId` and `ChangeListener` added; `addChangeListener` and `removeChangeListener` implemented. One `ChangeSet` is delivered per successful command. Recalculation is incremental: only formulas that depend on a changed cell are recomputed. Additive. | Pending owner review (additive) |
| 2026-12-15 | F3: formulas accepted by `setCell` (A1 syntax, parsed and stored as an AST). `CellView::formula` is filled with the A1 text. Formula cells recalculate after each command. `#CIRC!` on cycles. Core function set FR-M05. Behaviour change only: no signature changed. | Pending owner review |
| 2026-12-15 | F2: `Workbook` facade implemented (sections 2 and 3, sheets and cells). `EngineError::Code` gains `InvalidName` and `LastSheet` (additive). `SheetId`, `SheetInfo` and `Workbook::range` added. Formulas are rejected with `InvalidFormula` until F3. | Pending owner review (additive) |
