#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "tableur/engine/address.h"
#include "tableur/engine/cell_style.h"
#include "tableur/engine/cell_view.h"
#include "tableur/engine/result.h"

namespace tableur {

// Identifies a sheet. Ids are never reused within a workbook, so a removed sheet's id stays invalid.
// Column widths and row heights are in pixels at 100% zoom (FR-S11). A size equal to the default is not stored.
inline constexpr std::uint32_t kDefaultColumnWidth = 96;
inline constexpr std::uint32_t kDefaultRowHeight = 24;
inline constexpr std::uint32_t kMinColumnWidth = 8;
inline constexpr std::uint32_t kMaxColumnWidth = 2000;
inline constexpr std::uint32_t kMinRowHeight = 8;
inline constexpr std::uint32_t kMaxRowHeight = 1000;

// A column or row that has a size other than the default.
struct AxisSize {
    std::uint32_t index = 0;
    std::uint32_t size = 0;
    friend bool operator==(const AxisSize&, const AxisSize&) = default;
};

struct SheetId {
    std::uint32_t value = 0;

    friend bool operator==(const SheetId&, const SheetId&) = default;
};

struct SheetInfo {
    SheetId id;
    std::string name;
    bool hidden = false;
};

// An area of one sheet.
struct SheetRange {
    SheetId sheet;
    RangeAddress area;
};

// What one successful command changed. Cells changed by recalculation are included.
// `cellsChanged` and `changedRanges` describe the same cells. `changedRanges` also names the sheet,
// which a UI needs to repaint the right grid. `cellsChanged` is kept from the draft API (see API.md).
struct ChangeSet {
    std::vector<RangeAddress> cellsChanged;
    std::vector<SheetRange> changedRanges;
    std::vector<SheetId> sheetsChanged;  // sheets added, renamed, removed or reordered
    bool structureChanged = false;       // rows or columns inserted or deleted
};

// Text encodings for CSV and TSV files (FR-F04). Automatic reads UTF-8 when the file is valid UTF-8,
// and Windows-1252 otherwise. Files are always written as UTF-8 when Automatic is chosen.
enum class TextEncoding { Automatic, Utf8, Windows1252 };

struct CsvOptions {
    char separator = ',';        // use '\t' for TSV (FR-F05)
    char textDelimiter = '"';
    char decimalMark = '.';      // ',' for locales that write 1,5
    TextEncoding encoding = TextEncoding::Automatic;
};

// A copy of a range, for the clipboard (FR-E05). Formulas keep their text. Pasting moves their relative
// references by the distance between the target and the source.
struct ClipboardCell {
    std::string input;       // as CellView::input
    std::string valueInput;  // the value as typed: the shown text for a formula, otherwise the input
    CellStyle style;
};

// What a paste brings over (FR-E06). Values and formulas keep the destination's formatting; formats keep its content.
enum class PasteMode { All, Values, Formulas, Formats };

struct FindOptions {
    bool matchCase = false;   // ASCII letters are compared exactly when true
    bool wholeCell = false;   // a cell matches only when its whole input equals the search text
    // The search is an ECMAScript regular expression, and the replacement may use $1 and $& (FR-E08). An invalid
    // pattern fails with InvalidFormula. Ignored by find, which searches plain text.
    bool regex = false;
};

struct ClipboardPayload {
    RangeAddress source;                // the copied area; its first cell is the origin for paste
    std::uint32_t rows = 0;
    std::uint16_t columns = 0;
    std::vector<ClipboardCell> cells;   // row-major, rows * columns entries
    std::string text;                   // tab-separated display text, for other applications
};

struct ListenerId {
    std::uint32_t value = 0;

    friend bool operator==(const ListenerId&, const ListenerId&) = default;
};

using ChangeListener = std::function<void(const ChangeSet&)>;

// The only entry point of the engine (ADR-0018). Commands are plain calls. Results are copies.
// A workbook is move-only and is not thread-safe: all calls come from one thread.
class Workbook {
public:
    // Creates a workbook with one sheet named "Sheet1" (FR-F01).
    static Result<Workbook> create();

    // Opens an ODS file (FR-F02). Formulas are recalculated on open (ADR-0010). Returns CorruptFile,
    // IoFailed. A newer version is opened read-only instead of refused (FR-F13). Parts Tableur does not understand are kept (ADR-0011).
    static Result<Workbook> open(const std::filesystem::path& file);
    // True when the file was written by a newer ODF version (FR-F13). Every change and save then fails with ReadOnly.
    // Exports and reading still work.
    bool isReadOnly() const;

    ~Workbook();
    Workbook(Workbook&&) noexcept;
    Workbook& operator=(Workbook&&) noexcept;
    Workbook(const Workbook&) = delete;
    Workbook& operator=(const Workbook&) = delete;

    // Sheets (FR-W01). Names are non-empty, unique ignoring case, and may not contain
    // any of: [ ] * ? : / \ . '. Returns InvalidName or NameInUse otherwise.
    Result<SheetId> addSheet(std::string name);
    // Column widths and row heights. Zero restores the default. Undoable.
    Result<void> setColumnWidth(SheetId sheet, std::uint16_t column, std::uint32_t width);
    Result<void> setRowHeight(SheetId sheet, std::uint32_t row, std::uint32_t height);
    // The sizes that differ from the default, in index order.
    Result<std::vector<AxisSize>> columnWidths(SheetId sheet) const;
    Result<std::vector<AxisSize>> rowHeights(SheetId sheet) const;
    // Hidden rows and columns (FR-E12). Hidden rows and columns keep their content. Undoable.
    Result<void> setColumnHidden(SheetId sheet, std::uint16_t column, bool hidden);
    Result<void> setRowHidden(SheetId sheet, std::uint32_t row, bool hidden);
    Result<std::vector<std::uint16_t>> hiddenColumns(SheetId sheet) const;
    // The rows of a column that hold a value, in row order. Used to size a column to its contents (FR-S11).
    Result<std::vector<std::uint32_t>> rowsWithContent(SheetId sheet, std::uint16_t column) const;
    // The columns of a row that hold a value, in column order. Used to size a row to its contents (FR-S11).
    Result<std::vector<std::uint16_t>> columnsWithContent(SheetId sheet, std::uint32_t row) const;
    Result<std::vector<std::uint32_t>> hiddenRows(SheetId sheet) const;
    Result<void> renameSheet(SheetId sheet, std::string name);
    // Returns LastSheet when removing the only sheet left.
    Result<void> removeSheet(SheetId sheet);
    // Document properties, saved in the file (FR-W04). Undoable.
    struct DocumentProperties {
        std::string title;
        std::string author;
        std::string description;

        friend bool operator==(const DocumentProperties&, const DocumentProperties&) = default;
    };
    DocumentProperties properties() const;
    Result<void> setProperties(DocumentProperties properties);
    // Sheet order, duplication and visibility (FR-W01). Hidden sheets keep their content. At least one sheet must
    // stay visible: hiding the last visible sheet is refused with LastSheet. Undoable.
    Result<void> moveSheet(SheetId sheet, std::size_t index);
    Result<SheetId> duplicateSheet(SheetId sheet);
    Result<void> setSheetHidden(SheetId sheet, bool hidden);
    std::vector<SheetInfo> sheets() const;

    // Cells. Input is what the user typed: a number, TRUE or FALSE, text, or an empty string
    // to clear the cell. Input that starts with "=" is a formula (not supported before F3).
    Result<void> setCell(SheetId sheet, CellAddress at, std::string input);
    Result<CellView> cell(SheetId sheet, CellAddress at) const;
    // Row-major copy of every cell in the area.
    Result<std::vector<CellView>> range(SheetId sheet, RangeAddress area) const;

    // Clipboard (FR-E05). copy and paste work inside the application. pasteText reads tab-separated text from
    // other applications. clearRange removes the content of an area and keeps its styles (undoable).
    Result<ClipboardPayload> copy(SheetId sheet, RangeAddress area) const;
    Result<void> paste(SheetId sheet, CellAddress at, const ClipboardPayload& payload);
    Result<void> pasteSpecial(SheetId sheet, CellAddress at, const ClipboardPayload& payload, PasteMode mode);
    // Replaces text in every cell's input, including formulas (FR-E08). Returns the number of cells changed.
    // One undo step. An empty search text changes nothing.
    Result<std::size_t> replaceAll(SheetId sheet, std::string_view search, std::string_view replacement, FindOptions options);
    // The regular-expression form of replaceAll, used when FindOptions::regex is set.
    Result<std::size_t> replaceWithRegex(SheetId sheet, std::string_view search, std::string_view replacement, FindOptions options);
    Result<void> pasteText(SheetId sheet, CellAddress at, const std::string& text);
    Result<void> clearRange(SheetId sheet, RangeAddress area);

    // Styles (ADR-0016). style() returns the formatting behind a StyleId from a CellView. setStyle applies
    // a style to every cell in the area, including empty ones, and is undoable.
    CellStyle style(StyleId id) const;
    Result<void> setStyle(SheetId sheet, RangeAddress area, const CellStyle& style);
    // Changes only the properties the patch sets, in each cell of the area. One undo step.
    Result<void> formatRange(SheetId sheet, RangeAddress area, const StylePatch& patch);

    // Rows and columns (FR-E11). Cells move, and references to moved cells follow them. A reference
    // to a deleted cell becomes #REF!. Returns OutOfRange when cells would be pushed off the sheet.
    Result<void> insertRows(SheetId sheet, std::uint32_t at, std::uint32_t count);
    Result<void> deleteRows(SheetId sheet, std::uint32_t at, std::uint32_t count);
    Result<void> insertColumns(SheetId sheet, std::uint16_t at, std::uint16_t count);
    Result<void> deleteColumns(SheetId sheet, std::uint16_t at, std::uint16_t count);

    // CSV and TSV (FR-F04, FR-F05). Import creates a sheet named after the file. Fields are text
    // unless they read as numbers or TRUE/FALSE; a field that starts with "=" stays text.
    // Export writes the displayed text of each cell.
    Result<SheetId> importCsv(const std::filesystem::path& file, const CsvOptions& options = {});
    Result<void> exportCsv(SheetId sheet, const std::filesystem::path& file, const CsvOptions& options = {}) const;
    // Markdown and HTML (FR-U02): the displayed text of the used area, with the first row as the table header in
    // Markdown. sheetAsHtml is the document that exportHtml writes and that printing and PDF use.
    enum class ExportFormat { Markdown, Html };
    Result<void> exportMarkdown(SheetId sheet, const std::filesystem::path& file) const;
    Result<void> exportHtml(SheetId sheet, const std::filesystem::path& file) const;
    // The whole workbook as a flat ODS (one XML file, FR-U02). Undo and saved state are not affected.
    Result<void> exportFlatOds(const std::filesystem::path& file) const;
    Result<std::string> sheetAsHtml(SheetId sheet) const;

    // Saving and recovery (FR-F03, FR-F11). Save writes atomically. A recovery copy is written
    // to the given file and does not change the saved state.
    Result<void> save(const std::filesystem::path& file);
    Result<void> saveRecoveryCopy(const std::filesystem::path& file);
    bool hasUnsavedChanges() const;

    // Undo and redo (FR-E04). Every successful command adds one entry. The history is in memory.
    Result<void> undo();
    Result<void> redo();
    bool canUndo() const;
    bool canRedo() const;

    // Change notifications. After each successful command, each listener receives one ChangeSet
    // before the call returns. The listener runs on the calling thread.
    // Find (FR-P06 and FR-E08 in part): the first cell after `from`, in row order, whose display text contains
    // `text`, ignoring ASCII case. The search wraps to the start of the sheet. Returns nullopt when nothing
    // matches. An empty text matches nothing.
    Result<std::optional<CellAddress>> find(SheetId sheet, std::string_view text, CellAddress from) const;

    ListenerId addChangeListener(ChangeListener listener);
    void removeChangeListener(ListenerId id);

private:
    struct Impl;
    explicit Workbook(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace tableur
