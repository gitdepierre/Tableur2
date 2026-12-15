#include "tableur/engine/workbook.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <optional>
#include <regex>
#include <string_view>
#include <utility>

#include "cell_input.h"
#include "date.h"
#include "display.h"
#include "formula/evaluator.h"
#include "formula/parser.h"
#include "style_pool.h"
#include "io/atomic_file.h"
#include "io/csv.h"
#include "io/text_export.h"
#include "io/document_model.h"
#include "io/ods.h"
#include "sheet.h"

namespace tableur {
namespace {

// Undo history is kept in memory and capped so that long sessions stay bounded.
constexpr std::size_t kMaxUndoDepth = 200;

bool isBlank(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; });
}

std::string_view trimmed(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
    return text;
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

EngineError error(EngineError::Code code, const char* message) {
    return EngineError{code, message};
}

bool contains(const RangeAddress& area, CellAddress at) {
    return at.row >= area.first.row && at.row <= area.last.row && at.column >= area.first.column &&
           at.column <= area.last.column;
}

// A row or column insertion or deletion. `rows` selects the dimension.
struct Shift {
    bool rows = true;
    bool insert = true;
    std::uint32_t at = 0;
    std::uint32_t count = 0;
};

// New index of one row or column, or nullopt when it was deleted.
std::optional<std::uint32_t> mapIndex(std::uint32_t index, const Shift& s) {
    if (s.insert) return index >= s.at ? index + s.count : index;
    if (index < s.at) return index;
    if (index >= s.at + s.count) return index - s.count;
    return std::nullopt;
}

// New span of an inclusive index range [lo, hi], or nullopt when every index in it was deleted.
std::optional<std::pair<std::uint32_t, std::uint32_t>> mapSpan(std::uint32_t lo, std::uint32_t hi, const Shift& s) {
    if (s.insert) {
        // Insertion inside a span stretches it, because only the upper end moves past the insertion.
        return std::pair{mapIndex(lo, s).value(), mapIndex(hi, s).value()};
    }
    const std::uint32_t end = s.at + s.count;  // first index after the deleted block
    const std::uint32_t newLo = lo < s.at ? lo : (lo < end ? s.at : lo - s.count);
    if (hi < s.at) return std::pair{newLo, hi};
    if (hi < end) {
        // The span ends inside the deleted block: it keeps only what lies before the block.
        if (s.at == 0 || lo >= s.at) return std::nullopt;
        return std::pair{newLo, s.at - 1};
    }
    return std::pair{newLo, hi - s.count};
}

// Applies a shift to one reference. Whole columns are unaffected by row edits, and whole rows by column edits.
std::optional<formula::Reference> shiftReference(formula::Reference ref, const Shift& s) {
    const bool affected = s.rows ? ref.shape != formula::RangeShape::Columns
                                 : ref.shape != formula::RangeShape::Rows;
    if (!affected) return ref;

    const auto position = [&](const formula::Corner& c) {
        return s.rows ? c.address.row : static_cast<std::uint32_t>(c.address.column);
    };
    const auto place = [&](formula::Corner& c, std::uint32_t value) {
        if (s.rows) {
            c.address.row = value;
        } else {
            c.address.column = static_cast<std::uint16_t>(value);
        }
    };

    const std::uint32_t a = position(ref.first);
    const std::uint32_t b = position(ref.last);
    const auto span = mapSpan(std::min(a, b), std::max(a, b), s);
    if (!span) return std::nullopt;
    if (a <= b) {
        place(ref.first, span->first);
        place(ref.last, span->second);
    } else {
        place(ref.first, span->second);
        place(ref.last, span->first);
    }
    if (!ref.isRange) ref.last = ref.first;
    return ref;
}

// The reference moved by a row and column offset. Relative parts move and "$" parts stay. A part that
// leaves the sheet makes the reference #REF! (mapReferences turns nullopt into that).
std::optional<formula::Reference> offsetReference(formula::Reference ref, std::int64_t rowOffset,
                                                  std::int64_t columnOffset) {
    const auto move = [&](formula::Corner& corner) {
        std::int64_t row = corner.address.row;
        std::int64_t column = corner.address.column;
        if (ref.shape != formula::RangeShape::Columns && !corner.absoluteRow) row += rowOffset;
        if (ref.shape != formula::RangeShape::Rows && !corner.absoluteColumn) column += columnOffset;
        if (row < 0 || row >= static_cast<std::int64_t>(kMaxRows) || column < 0 ||
            column >= static_cast<std::int64_t>(kMaxColumns)) {
            return false;
        }
        corner.address = CellAddress{static_cast<std::uint32_t>(row), static_cast<std::uint16_t>(column)};
        return true;
    };
    if (!move(ref.first) || !move(ref.last)) return std::nullopt;
    return ref;
}

// Builds the stored form of text that was typed or pasted. "=..." is a formula, and its relative references
// move by the offsets. An empty value means the content is cleared.
Result<StoredCell> buildCell(std::string input, std::int64_t rowOffset, std::int64_t columnOffset) {
    const std::string_view text = trimmed(input);
    StoredCell cell;
    if (!text.empty() && text.front() == '=') {
        auto parsed = formula::parseFormula(text.substr(1), formula::Syntax::A1);
        if (!parsed) return parsed.error();
        cell.formula = formula::mapReferences(*parsed.value(), [&](const formula::Reference& ref) {
            return offsetReference(ref, rowOffset, columnOffset);
        });
        cell.input = std::move(input);
        cell.dirty = true;
        formula::collectReferences(*cell.formula, cell.references);
        return cell;
    }
    auto parsed = parseCellInput(input);
    if (!parsed) return parsed.error();
    cell.value = std::move(parsed).value();
    if (cell.value.kind() != CellKind::Empty) cell.input = std::move(input);
    return cell;
}

}  // namespace

// The workbook's state. It is also the resolver that formulas read cells through.
struct Workbook::Impl : formula::Resolver {
    struct SheetEntry {
        SheetId id;
        std::string name;
        Sheet cells;
        std::map<std::uint16_t, std::uint32_t> columnWidths;  // only sizes other than the default
        std::map<std::uint32_t, std::uint32_t> rowHeights;
        std::set<std::uint16_t> hiddenColumns;
        std::set<std::uint32_t> hiddenRows;
        bool hidden = false;
    };

    struct Location {
        SheetId sheet;
        CellAddress at;
    };

    // A copy of the content, for undo and redo.
    struct Snapshot {
        std::vector<SheetEntry> sheets;
        std::uint32_t nextSheetId = 1;
        bool structural = false;  // the command that made this state changed rows or columns
        io::DocumentProperties documentProperties;
    };

    std::vector<SheetEntry> sheets;
    std::uint32_t nextSheetId = 1;
    io::DocumentProperties documentProperties;
    bool readOnly = false;  // a newer file opened for reading only (FR-F13)

    // Every change calls this first, so a read-only workbook refuses all writes in one place.
    Result<void> checkWritable() const {
        if (readOnly) return error(EngineError::Code::ReadOnly, "the workbook is read-only");
        return {};
    }
    std::map<std::string, io::PreservedPart> preserved;  // package parts kept for the next save
    StylePool styles;
    std::uint64_t revision = 0;       // counts delivered commands
    std::uint64_t savedRevision = 0;  // the revision last written by save
    std::vector<Snapshot> undoStack;
    std::vector<Snapshot> redoStack;
    std::vector<std::pair<ListenerId, ChangeListener>> listeners;
    std::uint32_t nextListenerId = 1;
    ChangeSet changes;  // collected while one command runs, then delivered

    SheetEntry* findSheet(SheetId id) {
        const auto it = std::find_if(sheets.begin(), sheets.end(), [&](const SheetEntry& s) { return s.id == id; });
        return it == sheets.end() ? nullptr : &*it;
    }

    const SheetEntry* findSheet(SheetId id) const {
        return const_cast<Impl*>(this)->findSheet(id);
    }

    // Checks a sheet name against the rules in workbook.h. `self` is the sheet being renamed,
    // or an id that no sheet has when adding a new sheet, so that a sheet may keep its own name.
    Result<void> checkName(std::string_view name, SheetId self) const {
        if (isBlank(name)) {
            return error(EngineError::Code::InvalidName, "sheet name is empty");
        }
        if (name.find_first_of("[]*?:/\\.'") != std::string_view::npos) {
            return error(EngineError::Code::InvalidName, "sheet name contains a character that is not allowed");
        }
        for (const SheetEntry& s : sheets) {
            if (s.id != self && equalsIgnoreCase(s.name, name)) {
                return error(EngineError::Code::NameInUse, "a sheet with this name already exists");
            }
        }
        return {};
    }

    // Change bookkeeping ----------------------------------------------------------------------

    void noteArea(SheetId sheet, RangeAddress area) {
        changes.cellsChanged.push_back(area);
        changes.changedRanges.push_back(SheetRange{sheet, area});
    }

    void noteCell(SheetId sheet, CellAddress at) { noteArea(sheet, RangeAddress{at, at}); }

    // Saves the current content so that the command about to run can be undone. Call it after the
    // command is known to succeed, and before it changes anything.
    // Gives every cell of the area the style that `change` computes from its current style. Stored cells
    // keep their content; empty cells become styled entries unless the default style results.
    template <typename Change>
    void restyle(SheetId sheet, RangeAddress area, Change change) {
        record(false);
        SheetEntry* entry = findSheet(sheet);
        for (std::uint32_t row = area.first.row; row <= area.last.row; ++row) {
            for (std::uint32_t column = area.first.column; column <= area.last.column; ++column) {
                const CellAddress at{row, static_cast<std::uint16_t>(column)};
                if (StoredCell* cell = entry->cells.find(at)) {
                    cell->style = change(cell->style);
                } else {
                    const StyleId style = change(StyleId{});
                    if (style.value != 0) {
                        StoredCell styled;  // an empty cell that only carries a style
                        styled.style = style;
                        entry->cells.set(at, std::move(styled));
                    }
                }
            }
        }
        noteArea(sheet, area);
        deliver();
    }

    // One cell to write: its new content, and the style to give it. No style keeps the cell's style.
    struct Prepared {
        CellAddress at;
        StoredCell cell;
        std::optional<StyleId> style;
    };

    // Writes cells as one undoable command. An empty cell with the default style is removed. Styled empty
    // cells stay, as in spreadsheets (ADR-0016).
    void commit(SheetId sheet, std::vector<Prepared> cells, RangeAddress area) {
        record(false);
        SheetEntry* entry = findSheet(sheet);
        std::vector<Location> locations;
        locations.reserve(cells.size());
        for (Prepared& prepared : cells) {
            const StoredCell* existing = entry->cells.find(prepared.at);
            const StyleId style = prepared.style ? *prepared.style : (existing ? existing->style : StyleId{});
            const bool empty = prepared.cell.value.kind() == CellKind::Empty && !prepared.cell.formula;
            if (empty && style.value == 0) {
                entry->cells.erase(prepared.at);
            } else {
                prepared.cell.style = style;
                entry->cells.set(prepared.at, std::move(prepared.cell));
            }
            locations.push_back(Location{sheet, prepared.at});
        }
        noteArea(sheet, area);
        markDependents(std::move(locations));
        recalculate();
        deliver();
    }

    void record(bool structural) {
        undoStack.push_back(Snapshot{sheets, nextSheetId, structural, documentProperties});
        if (undoStack.size() > kMaxUndoDepth) undoStack.erase(undoStack.begin());
        redoStack.clear();
    }

    // formula::Resolver ------------------------------------------------------------------------

    std::optional<SheetId> sheetNamed(std::string_view name) const override {
        for (const SheetEntry& s : sheets) {
            if (equalsIgnoreCase(s.name, name)) return s.id;
        }
        return std::nullopt;
    }

    // Returns the value of a cell. A formula that is up to date returns its stored value. A dirty
    // formula is computed now. A cell that is already being computed is in a cycle: #CIRC! (ADR-0010).
    CellValue valueAt(SheetId sheet, CellAddress at) override {
        SheetEntry* entry = findSheet(sheet);
        if (!entry) return CellValue::error(ErrorValue::Ref);
        StoredCell* cell = entry->cells.find(at);
        if (!cell) return CellValue{};
        if (!cell->formula || !cell->dirty) return cell->value;
        if (cell->calcBusy) return CellValue::error(ErrorValue::Circ);

        cell->calcBusy = true;
        formula::Evaluator evaluator(*this, sheet);
        CellValue result = evaluator.scalar(*cell->formula);
        cell->calcBusy = false;
        cell->dirty = false;
        if (result != cell->value) {
            noteCell(sheet, at);
        }
        cell->value = result;
        return result;
    }

    // Change propagation ----------------------------------------------------------------------

    // Whether a formula cell's references cover a location.
    bool readsLocation(const SheetEntry& owner, const StoredCell& cell, Location where) {
        for (const formula::Reference& ref : cell.references) {
            SheetId target = owner.id;
            if (!ref.sheet.empty()) {
                const auto found = sheetNamed(ref.sheet);
                if (!found) continue;
                target = *found;
            }
            RangeAddress area = ref.area();
            if (target == where.sheet && contains(area, where.at)) return true;
        }
        return false;
    }

    // Marks every formula that depends, directly or through other formulas, on a changed location.
    void markDependents(std::vector<Location> pending) {
        while (!pending.empty()) {
            const Location changed = pending.back();
            pending.pop_back();
            for (SheetEntry& entry : sheets) {
                entry.cells.forEach([&](CellAddress at, StoredCell& cell) {
                    if (!cell.formula || cell.dirty) return;
                    if (readsLocation(entry, cell, changed)) {
                        cell.dirty = true;
                        pending.push_back(Location{entry.id, at});
                    }
                });
            }
        }
    }

    // Marks every formula dirty. Used when sheet names or cell positions change.
    void markAllFormulasDirty() {
        for (SheetEntry& entry : sheets) {
            entry.cells.forEach([](CellAddress, StoredCell& cell) {
                if (cell.formula) cell.dirty = true;
            });
        }
    }

    // Recomputes every dirty formula. Clean formulas are not touched.
    void recalculate() {
        for (SheetEntry& entry : sheets) {
            const SheetId id = entry.id;
            entry.cells.forEach([&](CellAddress at, StoredCell& cell) {
                if (cell.formula && cell.dirty) valueAt(id, at);
            });
        }
    }

    // Reports every cell whose content differs between two states of the workbook.
    void diffInto(const std::vector<SheetEntry>& before) {
        const auto findBefore = [&](SheetId id) -> const SheetEntry* {
            for (const SheetEntry& s : before) {
                if (s.id == id) return &s;
            }
            return nullptr;
        };
        for (const SheetEntry& now : sheets) {
            const SheetEntry* old = findBefore(now.id);
            if (!old || old->name != now.name) {
                changes.sheetsChanged.push_back(now.id);
            }
            if (old && (old->columnWidths != now.columnWidths || old->rowHeights != now.rowHeights ||
                        old->hiddenColumns != now.hiddenColumns || old->hiddenRows != now.hiddenRows)) {
                noteArea(now.id, RangeAddress{CellAddress{0, 0}, CellAddress{kMaxRows - 1, kMaxColumns - 1}});
            }
            const auto same = [](const StoredCell* a, const StoredCell* b) {
                if (!a || !b) return a == b;
                return a->input == b->input && a->value == b->value && a->formula == b->formula;
            };
            now.cells.forEach([&](CellAddress at, const StoredCell& cell) {
                const StoredCell* previous = old ? old->cells.find(at) : nullptr;
                if (!same(&cell, previous)) noteCell(now.id, at);
            });
            if (old) {
                old->cells.forEach([&](CellAddress at, const StoredCell&) {
                    if (!now.cells.find(at)) noteCell(now.id, at);
                });
            }
        }
        for (const SheetEntry& old : before) {
            if (!findSheetInList(sheets, old.id)) changes.sheetsChanged.push_back(old.id);
        }
    }

    static const SheetEntry* findSheetInList(const std::vector<SheetEntry>& list, SheetId id) {
        for (const SheetEntry& s : list) {
            if (s.id == id) return &s;
        }
        return nullptr;
    }

    // Rows and columns (FR-E11). Checks the edit, then moves cells and rewrites references.
    Result<void> applyShift(SheetId sheet, const Shift& s) {
        SheetEntry* target = findSheet(sheet);
        if (!target) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
        const std::uint64_t limit = s.rows ? kMaxRows : kMaxColumns;
        if (s.count == 0) return error(EngineError::Code::OutOfRange, "count must be at least one");
        if (s.at >= limit) return error(EngineError::Code::OutOfRange, "position is outside the sheet");
        if (s.insert) {
            // Refuse rather than push content off the sheet, as Calc does.
            bool overflow = false;
            target->cells.forEach([&](CellAddress at, const StoredCell&) {
                const std::uint64_t index = s.rows ? at.row : at.column;
                if (index >= s.at && index + s.count >= limit) overflow = true;
            });
            if (overflow) return error(EngineError::Code::OutOfRange, "cells would move past the sheet limit");
        } else if (static_cast<std::uint64_t>(s.at) + s.count > limit) {
            return error(EngineError::Code::OutOfRange, "range is outside the sheet limits");
        }

        record(true);
        target->cells.remap([&](CellAddress at) -> std::optional<CellAddress> {
            if (s.rows) {
                const auto row = mapIndex(at.row, s);
                if (!row) return std::nullopt;
                return CellAddress{*row, at.column};
            }
            const auto column = mapIndex(at.column, s);
            if (!column) return std::nullopt;
            return CellAddress{at.row, static_cast<std::uint16_t>(*column)};
        });

        // Rewrite the formulas of every sheet that refer to the edited sheet.
        for (SheetEntry& entry : sheets) {
            const SheetId home = entry.id;
            entry.cells.forEach([&](CellAddress, StoredCell& cell) {
                if (!cell.formula) return;
                cell.formula = formula::mapReferences(*cell.formula, [&](const formula::Reference& ref) {
                    SheetId targetId = home;
                    if (!ref.sheet.empty()) {
                        const auto found = sheetNamed(ref.sheet);
                        if (!found) return std::optional<formula::Reference>(ref);
                        targetId = *found;
                    }
                    if (targetId != sheet) return std::optional<formula::Reference>(ref);
                    return shiftReference(ref, s);
                });
                cell.references.clear();
                formula::collectReferences(*cell.formula, cell.references);
            });
        }

        markAllFormulasDirty();
        recalculate();
        const CellAddress from = s.rows ? CellAddress{s.at, 0} : CellAddress{0, static_cast<std::uint16_t>(s.at)};
        noteArea(sheet, RangeAddress{from, CellAddress{kMaxRows - 1, kMaxColumns - 1}});
        deliver(true);
        return {};
    }

    // Puts a saved state back. The state that is replaced goes to `opposite` (the other history stack).
    void restore(Snapshot target, std::vector<Snapshot>& opposite) {
        std::vector<SheetEntry> before = sheets;
        opposite.push_back(Snapshot{sheets, nextSheetId, target.structural, documentProperties});
        sheets = std::move(target.sheets);
        nextSheetId = target.nextSheetId;
        documentProperties = target.documentProperties;
        markAllFormulasDirty();
        recalculate();
        diffInto(before);
        deliver(target.structural);
    }

    // Writes the content to an ODS file. Does not change the saved state; callers decide that.
    Result<void> writeTo(const std::filesystem::path& file) const { return io::writeOds(file, document()); }

    // The document as it is saved, from the current state.
    io::DocumentRecord document() const {
        io::DocumentRecord document;
        document.preserved = preserved;
        document.properties = documentProperties;
        document.styles = styles.all();
        for (const SheetEntry& entry : sheets) {
            io::SheetRecord record;
            record.name = entry.name;
            record.columnWidths = entry.columnWidths;
            record.rowHeights = entry.rowHeights;
            record.hiddenColumns = entry.hiddenColumns;
            record.hidden = entry.hidden;
            record.hiddenRows = entry.hiddenRows;
            entry.cells.forEach([&](CellAddress at, const StoredCell& cell) {
                record.cells.push_back(io::CellRecord{at, cell.value, cell.formula, cell.style.value});
            });
            document.sheets.push_back(std::move(record));
        }
        return document;
    }

    // Delivers the collected changes to every listener, then starts a new collection.
    void deliver(bool structural = false) {
        ++revision;
        changes.structureChanged = structural;
        ChangeSet done = std::move(changes);
        changes = ChangeSet{};
        for (const auto& [id, listener] : listeners) {
            listener(done);
        }
    }
};

bool Workbook::isReadOnly() const {
    return impl_->readOnly;
}

Result<Workbook> Workbook::open(const std::filesystem::path& file) {
    auto read = io::readOds(file);
    if (!read) return read.error();
    io::DocumentRecord document = std::move(read).value();
    if (document.sheets.empty()) {
        return EngineError{EngineError::Code::CorruptFile, "the file has no sheets"};
    }

    auto impl = std::make_unique<Impl>();
    impl->preserved = std::move(document.preserved);
    // Styles from the file become pool entries; the file's style indexes map to their ids.
    std::vector<StyleId> styleIds{StyleId{}};
    for (std::size_t i = 1; i < document.styles.size(); ++i) {
        styleIds.push_back(impl->styles.intern(document.styles[i]));
    }
    for (io::SheetRecord& sheet : document.sheets) {
        if (auto ok = impl->checkName(sheet.name, SheetId{0}); !ok) {
            return EngineError{EngineError::Code::CorruptFile, "a sheet name in the file is not valid"};
        }
        Impl::SheetEntry entry{SheetId{impl->nextSheetId++}, sheet.name, Sheet{}, sheet.columnWidths, sheet.rowHeights,
                               sheet.hiddenColumns, sheet.hiddenRows, sheet.hidden};
        for (io::CellRecord& record : sheet.cells) {
            StoredCell cell;
            if (record.formula) {
                cell.formula = record.formula;
                cell.dirty = true;
                cell.input = "=" + formula::printFormula(*record.formula, formula::Syntax::A1);
                formula::collectReferences(*cell.formula, cell.references);
            } else {
                cell.value = record.value;
                cell.input = displayText(record.value);
            }
            cell.style = record.styleIndex < styleIds.size() ? styleIds[record.styleIndex] : StyleId{};
            entry.cells.set(record.at, std::move(cell));
        }
        impl->sheets.push_back(std::move(entry));
    }
    impl->documentProperties = document.properties;
    impl->readOnly = document.newerVersion;
    impl->recalculate();
    impl->changes = ChangeSet{};  // opening is not a change
    return Workbook(std::move(impl));
}

Result<Workbook> Workbook::create() {
    auto impl = std::make_unique<Impl>();
    impl->sheets.push_back(Impl::SheetEntry{SheetId{impl->nextSheetId++}, "Sheet1", Sheet{}});
    return Workbook(std::move(impl));
}

Workbook::Workbook(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Workbook::~Workbook() = default;
Workbook::Workbook(Workbook&&) noexcept = default;
Workbook& Workbook::operator=(Workbook&&) noexcept = default;

Result<SheetId> Workbook::addSheet(std::string name) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (auto ok = impl_->checkName(name, SheetId{0}); !ok) return ok.error();
    impl_->record(false);
    const SheetId id{impl_->nextSheetId++};
    impl_->sheets.push_back(Impl::SheetEntry{id, std::move(name), Sheet{}});
    impl_->changes.sheetsChanged.push_back(id);
    impl_->markAllFormulasDirty();  // formulas that named this sheet may now resolve
    impl_->recalculate();
    impl_->deliver();
    return id;
}

Result<void> Workbook::renameSheet(SheetId sheet, std::string name) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (auto ok = impl_->checkName(name, sheet); !ok) return ok.error();
    impl_->record(false);
    impl_->findSheet(sheet)->name = std::move(name);
    impl_->changes.sheetsChanged.push_back(sheet);
    impl_->markAllFormulasDirty();
    impl_->recalculate();
    impl_->deliver();
    return {};
}

Result<void> Workbook::removeSheet(SheetId sheet) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (impl_->sheets.size() == 1) return error(EngineError::Code::LastSheet, "a workbook keeps at least one sheet");
    impl_->record(false);
    impl_->sheets.erase(std::find_if(impl_->sheets.begin(), impl_->sheets.end(),
                                     [&](const Impl::SheetEntry& s) { return s.id == sheet; }));
    impl_->changes.sheetsChanged.push_back(sheet);
    impl_->markAllFormulasDirty();  // formulas that used the sheet now show #REF!
    impl_->recalculate();
    impl_->deliver();
    return {};
}

Result<void> Workbook::moveSheet(SheetId sheet, std::size_t index) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (index >= impl_->sheets.size()) return error(EngineError::Code::OutOfRange, "sheet position is out of range");
    const auto from = std::find_if(impl_->sheets.begin(), impl_->sheets.end(), [&](const Impl::SheetEntry& s) { return s.id == sheet; });
    if (static_cast<std::size_t>(from - impl_->sheets.begin()) == index) return {};
    impl_->record(false);
    Impl::SheetEntry moved = std::move(*from);
    impl_->sheets.erase(from);
    impl_->sheets.insert(impl_->sheets.begin() + static_cast<std::ptrdiff_t>(index), std::move(moved));
    impl_->changes.sheetsChanged.push_back(sheet);
    impl_->deliver();
    return {};
}

Result<SheetId> Workbook::duplicateSheet(SheetId sheet) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    const Impl::SheetEntry* source = impl_->findSheet(sheet);
    if (!source) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    // The first free name in the series "Name (2)", "Name (3)", ...
    std::string name;
    for (int number = 2;; ++number) {
        name = source->name + " (" + std::to_string(number) + ")";
        if (impl_->checkName(name, SheetId{0})) break;
    }
    impl_->record(false);
    const SheetId id{impl_->nextSheetId++};
    Impl::SheetEntry copy = *impl_->findSheet(sheet);
    copy.id = id;
    copy.name = std::move(name);
    copy.hidden = false;
    impl_->sheets.push_back(std::move(copy));
    impl_->changes.sheetsChanged.push_back(id);
    impl_->markAllFormulasDirty();
    impl_->recalculate();
    impl_->deliver();
    return id;
}

Result<void> Workbook::setSheetHidden(SheetId sheet, bool hidden) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (entry->hidden == hidden) return {};
    if (hidden) {
        const auto visible = std::count_if(impl_->sheets.begin(), impl_->sheets.end(),
                                           [](const Impl::SheetEntry& s) { return !s.hidden; });
        if (visible <= 1) return error(EngineError::Code::LastSheet, "a workbook keeps at least one visible sheet");
    }
    impl_->record(false);
    entry->hidden = hidden;
    impl_->changes.sheetsChanged.push_back(sheet);
    impl_->deliver();
    return {};
}

Workbook::DocumentProperties Workbook::properties() const {
    return DocumentProperties{impl_->documentProperties.title, impl_->documentProperties.author,
                              impl_->documentProperties.description};
}

Result<void> Workbook::setProperties(DocumentProperties properties) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (properties.title.size() > 1000 || properties.author.size() > 1000 || properties.description.size() > 10000) {
        return error(EngineError::Code::OutOfRange, "a document property is too long");
    }
    impl_->record(false);
    impl_->documentProperties = io::DocumentProperties{std::move(properties.title), std::move(properties.author),
                                                       std::move(properties.description)};
    impl_->deliver();
    return {};
}

std::vector<SheetInfo> Workbook::sheets() const {
    std::vector<SheetInfo> result;
    result.reserve(impl_->sheets.size());
    for (const auto& s : impl_->sheets) {
        result.push_back(SheetInfo{s.id, s.name, s.hidden});
    }
    return result;
}

Result<void> Workbook::setCell(SheetId sheet, CellAddress at, std::string input) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (!at.isValid()) return error(EngineError::Code::OutOfRange, "cell is outside the sheet limits");

    // A typed date (yyyy-mm-dd) is stored as its day serial, and a cell that has no number format yet shows it as a
    // date (FR-E01). A cell that already has a number format keeps it.
    std::optional<double> serial = dates::parseIsoDate(input);
    auto built = buildCell(std::move(input), 0, 0);
    if (!built) return built.error();
    std::optional<StyleId> style;
    if (serial) {
        built.value().value = CellValue::number(*serial);
        const StoredCell* existing = impl_->findSheet(sheet)->cells.find(at);
        CellStyle current = existing ? impl_->styles.get(existing->style) : CellStyle{};
        if (current.number.kind == NumberFormatKind::General) {
            current.number = NumberFormat{NumberFormatKind::Date, 0, false};
            style = impl_->styles.intern(current);
        }
    }
    impl_->commit(sheet, {Impl::Prepared{at, std::move(built).value(), style}}, RangeAddress{at, at});
    return {};
}

Result<ClipboardPayload> Workbook::copy(SheetId sheet, RangeAddress area) const {
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (!area.isValid() || area.last.row < area.first.row || area.last.column < area.first.column) {
        return error(EngineError::Code::OutOfRange, "range is outside the sheet limits");
    }
    const std::uint64_t rows = static_cast<std::uint64_t>(area.last.row) - area.first.row + 1;
    const std::uint64_t columns = static_cast<std::uint64_t>(area.last.column) - area.first.column + 1;
    constexpr std::uint64_t kMaxCopiedCells = 1'000'000;  // the clipboard holds a copy of every cell
    if (rows * columns > kMaxCopiedCells) {
        return error(EngineError::Code::OutOfRange, "the selection is too large to copy");
    }

    ClipboardPayload payload;
    payload.source = area;
    payload.rows = static_cast<std::uint32_t>(rows);
    payload.columns = static_cast<std::uint16_t>(columns);
    payload.cells.reserve(rows * columns);
    std::vector<std::vector<std::string>> records(rows, std::vector<std::string>(columns));
    for (std::uint32_t row = area.first.row; row <= area.last.row; ++row) {
        for (std::uint32_t column = area.first.column; column <= area.last.column; ++column) {
            const CellView view = cell(sheet, CellAddress{row, static_cast<std::uint16_t>(column)}).value();
            payload.cells.push_back(ClipboardCell{view.input, view.formula.empty() ? view.input : view.text,
                                                  impl_->styles.get(view.style)});
            records[row - area.first.row][column - area.first.column] = view.text;
        }
    }
    CsvOptions tabs;
    tabs.separator = '\t';
    payload.text = io::formatCsv(records, tabs);
    return payload;
}

Result<void> Workbook::paste(SheetId sheet, CellAddress at, const ClipboardPayload& payload) {
    return pasteSpecial(sheet, at, payload, PasteMode::All);
}

Result<void> Workbook::pasteSpecial(SheetId sheet, CellAddress at, const ClipboardPayload& payload, PasteMode mode) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (!at.isValid()) return error(EngineError::Code::OutOfRange, "cell is outside the sheet limits");
    if (payload.rows == 0 || payload.columns == 0 ||
        payload.cells.size() != static_cast<std::uint64_t>(payload.rows) * payload.columns) {
        return error(EngineError::Code::OutOfRange, "the clipboard data is incomplete");
    }
    const std::uint64_t lastRow = static_cast<std::uint64_t>(at.row) + payload.rows - 1;
    const std::uint64_t lastColumn = static_cast<std::uint64_t>(at.column) + payload.columns - 1;
    if (lastRow >= kMaxRows || lastColumn >= kMaxColumns) {
        return error(EngineError::Code::OutOfRange, "the paste is outside the sheet limits");
    }

    // Build every cell first, so that a bad formula changes nothing.
    const std::int64_t rowOffset = static_cast<std::int64_t>(at.row) - payload.source.first.row;
    const std::int64_t columnOffset = static_cast<std::int64_t>(at.column) - payload.source.first.column;
    std::vector<Impl::Prepared> prepared;
    prepared.reserve(payload.cells.size());
    for (std::size_t i = 0; i < payload.cells.size(); ++i) {
        const std::uint32_t row = at.row + static_cast<std::uint32_t>(i / payload.columns);
        const auto column = static_cast<std::uint16_t>(at.column + i % payload.columns);
        const CellAddress target{row, column};
        const ClipboardCell& source = payload.cells[i];
        if (mode == PasteMode::Formats) {
            // Only the formatting comes over; the destination keeps its content.
            StoredCell kept;
            if (const StoredCell* existing = impl_->findSheet(sheet)->cells.find(target)) kept = *existing;
            prepared.push_back(Impl::Prepared{target, std::move(kept), impl_->styles.intern(source.style)});
            continue;
        }
        const std::string& input = mode == PasteMode::Values ? source.valueInput : source.input;
        auto built = buildCell(input, rowOffset, columnOffset);
        if (!built) return built.error();
        // Values and formulas keep the destination's formatting.
        const std::optional<StyleId> style = mode == PasteMode::All ? std::optional<StyleId>{impl_->styles.intern(source.style)}
                                                                    : std::nullopt;
        prepared.push_back(Impl::Prepared{target, std::move(built).value(), style});
    }
    impl_->commit(sheet, std::move(prepared),
                  RangeAddress{at, CellAddress{static_cast<std::uint32_t>(lastRow), static_cast<std::uint16_t>(lastColumn)}});
    return {};
}

Result<void> Workbook::pasteText(SheetId sheet, CellAddress at, const std::string& text) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (!at.isValid()) return error(EngineError::Code::OutOfRange, "cell is outside the sheet limits");
    CsvOptions tabs;
    tabs.separator = '\t';
    auto parsed = io::parseCsv(text, tabs);
    if (!parsed) return parsed.error();
    const std::vector<io::CsvRecord>& records = parsed.value();
    if (records.empty()) return {};

    std::size_t columns = 0;
    for (const io::CsvRecord& record : records) columns = std::max(columns, record.size());
    if (at.row + records.size() > kMaxRows || at.column + columns > kMaxColumns) {
        return error(EngineError::Code::OutOfRange, "the paste is outside the sheet limits");
    }

    std::vector<Impl::Prepared> prepared;
    for (std::size_t r = 0; r < records.size(); ++r) {
        for (std::size_t c = 0; c < records[r].size(); ++c) {
            auto built = buildCell(records[r][c], 0, 0);
            if (!built) return built.error();
            prepared.push_back(Impl::Prepared{CellAddress{at.row + static_cast<std::uint32_t>(r),
                                                          static_cast<std::uint16_t>(at.column + c)},
                                              std::move(built).value(), std::nullopt});
        }
    }
    impl_->commit(sheet, std::move(prepared),
                  RangeAddress{at, CellAddress{static_cast<std::uint32_t>(at.row + records.size() - 1),
                                               static_cast<std::uint16_t>(at.column + columns - 1)}});
    return {};
}

Result<void> Workbook::clearRange(SheetId sheet, RangeAddress area) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (!area.isValid() || area.last.row < area.first.row || area.last.column < area.first.column) {
        return error(EngineError::Code::OutOfRange, "range is outside the sheet limits");
    }
    // Only stored cells can hold content, so walk those rather than every cell of a large area.
    std::vector<Impl::Prepared> prepared;
    entry->cells.forEach([&](CellAddress at, const StoredCell& cell) {
        const bool inside = at.row >= area.first.row && at.row <= area.last.row && at.column >= area.first.column &&
                            at.column <= area.last.column;
        if (inside && (cell.value.kind() != CellKind::Empty || cell.formula)) {
            prepared.push_back(Impl::Prepared{at, StoredCell{}, std::nullopt});
        }
    });
    if (prepared.empty()) return {};
    impl_->commit(sheet, std::move(prepared), area);
    return {};
}

// ---- Rows and columns -----------------------------------------------------------------------

Result<void> Workbook::insertRows(SheetId sheet, std::uint32_t at, std::uint32_t count) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    return impl_->applyShift(sheet, Shift{true, true, at, count});
}

Result<void> Workbook::deleteRows(SheetId sheet, std::uint32_t at, std::uint32_t count) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    return impl_->applyShift(sheet, Shift{true, false, at, count});
}

Result<void> Workbook::insertColumns(SheetId sheet, std::uint16_t at, std::uint16_t count) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    return impl_->applyShift(sheet, Shift{false, true, at, count});
}

Result<void> Workbook::deleteColumns(SheetId sheet, std::uint16_t at, std::uint16_t count) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    return impl_->applyShift(sheet, Shift{false, false, at, count});
}

// ---- Undo and redo --------------------------------------------------------------------------

Result<void> Workbook::undo() {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (impl_->undoStack.empty()) return error(EngineError::Code::NothingToUndo, "nothing to undo");
    Impl::Snapshot target = std::move(impl_->undoStack.back());
    impl_->undoStack.pop_back();
    impl_->restore(std::move(target), impl_->redoStack);
    return {};
}

Result<void> Workbook::redo() {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (impl_->redoStack.empty()) return error(EngineError::Code::NothingToRedo, "nothing to redo");
    Impl::Snapshot target = std::move(impl_->redoStack.back());
    impl_->redoStack.pop_back();
    impl_->restore(std::move(target), impl_->undoStack);
    return {};
}

bool Workbook::canUndo() const {
    return !impl_->undoStack.empty();
}

bool Workbook::canRedo() const {
    return !impl_->redoStack.empty();
}

// ---- CSV and TSV ---------------------------------------------------------------------------

namespace {

// Sheet name from a file name: forbidden characters become "_", and an empty name becomes "Sheet".
std::string sheetNameFromFile(const std::filesystem::path& file) {
    std::string name = file.stem().string();
    for (char& c : name) {
        if (std::string_view("[]*?:/\\.'").find(c) != std::string_view::npos) c = '_';
    }
    name.erase(0, name.find_first_not_of(' '));
    name.erase(name.find_last_not_of(' ') + 1);
    return name.empty() ? "Sheet" : name;
}

Result<std::string> readBytes(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return EngineError{EngineError::Code::IoFailed, "cannot open the file"};
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad()) return EngineError{EngineError::Code::IoFailed, "cannot read the file"};
    return buffer.str();
}

}  // namespace

Result<SheetId> Workbook::importCsv(const std::filesystem::path& file, const CsvOptions& options) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    auto bytes = readBytes(file);
    if (!bytes) return bytes.error();
    const std::string text = io::decodeText(bytes.value(), options.encoding);
    auto parsed = io::parseCsv(text, options);
    if (!parsed) return parsed.error();
    const std::vector<io::CsvRecord>& records = parsed.value();

    // Pick a unique name: "Data", then "Data 2", and so on.
    const std::string base = sheetNameFromFile(file);
    std::string name = base;
    for (unsigned n = 2; !impl_->checkName(name, SheetId{0}); ++n) {
        name = base + " " + std::to_string(n);
    }

    // Build the cells first, so that a bad file changes nothing.
    Sheet cells;
    CellAddress corner{0, 0};
    for (std::size_t r = 0; r < records.size(); ++r) {
        if (r >= kMaxRows) return EngineError{EngineError::Code::OutOfRange, "the file has more rows than a sheet"};
        for (std::size_t c = 0; c < records[r].size(); ++c) {
            if (c >= kMaxColumns) return EngineError{EngineError::Code::OutOfRange, "the file has more columns than a sheet"};
            const std::string& field = records[r][c];
            const CellAddress at{static_cast<std::uint32_t>(r), static_cast<std::uint16_t>(c)};
            StoredCell cell;
            cell.input = field;
            if (!field.empty() && field.front() == '=') {
                cell.value = CellValue::text(field);  // imported formulas stay text
            } else {
                std::string candidate = field;
                // With a decimal comma, "1,5" is a number, but only when there is no decimal point.
                if (options.decimalMark == ',' && field.find(',') != std::string::npos &&
                    field.find('.') == std::string::npos) {
                    std::replace(candidate.begin(), candidate.end(), ',', '.');
                }
                if (const auto number = parseNumber(candidate)) {
                    cell.value = CellValue::number(*number);
                } else {
                    auto value = parseCellInput(field);
                    if (!value) return value.error();
                    cell.value = std::move(value).value();
                }
            }
            if (cell.value.kind() == CellKind::Empty) continue;
            cells.set(at, std::move(cell));
            corner = CellAddress{std::max(corner.row, at.row), std::max(corner.column, at.column)};
        }
    }

    impl_->record(false);
    const SheetId id{impl_->nextSheetId++};
    impl_->sheets.push_back(Impl::SheetEntry{id, name, std::move(cells)});
    impl_->changes.sheetsChanged.push_back(id);
    impl_->noteArea(id, RangeAddress{CellAddress{0, 0}, corner});
    impl_->markAllFormulasDirty();
    impl_->recalculate();
    impl_->deliver();
    return id;
}

namespace {

// The displayed text of every non-empty cell, in a grid from the top-left cell to the last used row and column.
template <typename Entry>
io::TextGrid displayGrid(const Entry& entry, const StylePool& styles) {
    io::TextGrid grid;
    entry.cells.forEach([&](CellAddress at, const StoredCell& cell) {
        if (cell.value.kind() == CellKind::Empty) return;
        if (grid.size() <= at.row) grid.resize(at.row + 1);
        auto& row = grid[at.row];
        if (row.size() <= at.column) row.resize(at.column + 1);
        row[at.column] = formatValue(cell.value, styles.get(cell.style).number);
    });
    return grid;
}

Result<void> writeTextFile(const std::filesystem::path& file, const std::string& content) {
    return io::replaceFileAtomically(file, [&](const std::filesystem::path& temporary) -> Result<void> {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        if (!out) return EngineError{EngineError::Code::IoFailed, "cannot write the file"};
        return {};
    });
}

}  // namespace

Result<void> Workbook::exportMarkdown(SheetId sheet, const std::filesystem::path& file) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return EngineError{EngineError::Code::NoSuchSheet, "no sheet with this id"};
    return writeTextFile(file, io::formatMarkdown(displayGrid(*entry, impl_->styles)));
}

Result<void> Workbook::exportFlatOds(const std::filesystem::path& file) const {
    return io::writeFlatOds(file, impl_->document());
}

Result<void> Workbook::exportHtml(SheetId sheet, const std::filesystem::path& file) const {
    auto html = sheetAsHtml(sheet);
    if (!html) return html.error();
    return writeTextFile(file, html.value());
}

Result<std::string> Workbook::sheetAsHtml(SheetId sheet) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return EngineError{EngineError::Code::NoSuchSheet, "no sheet with this id"};
    return io::formatHtml(displayGrid(*entry, impl_->styles), entry->name);
}

Result<void> Workbook::exportCsv(SheetId sheet, const std::filesystem::path& file, const CsvOptions& options) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return EngineError{EngineError::Code::NoSuchSheet, "no sheet with this id"};

    // Rows and columns up to the last non-empty cell.
    std::vector<io::CsvRecord> records;
    entry->cells.forEach([&](CellAddress at, const StoredCell& cell) {
        if (cell.value.kind() == CellKind::Empty) return;  // a styled empty cell adds nothing to the file
        if (records.size() <= at.row) records.resize(at.row + 1);
        io::CsvRecord& record = records[at.row];
        if (record.size() <= at.column) record.resize(at.column + 1);
        std::string text = formatValue(cell.value, impl_->styles.get(cell.style).number);
        if (cell.value.kind() == CellKind::Number && options.decimalMark == ',') {
            std::replace(text.begin(), text.end(), '.', ',');
        }
        record[at.column] = std::move(text);
    });

    const std::string content = io::encodeText(io::formatCsv(records, options), options.encoding);
    return io::replaceFileAtomically(file, [&](const std::filesystem::path& temporary) -> Result<void> {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        if (!out) return EngineError{EngineError::Code::IoFailed, "cannot write the file"};
        return {};
    });
}

// ---- Saving ---------------------------------------------------------------------------------

Result<void> Workbook::save(const std::filesystem::path& file) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (auto written = impl_->writeTo(file); !written) return written.error();
    impl_->savedRevision = impl_->revision;
    return {};
}

Result<void> Workbook::saveRecoveryCopy(const std::filesystem::path& file) {
    return impl_->writeTo(file);
}

bool Workbook::hasUnsavedChanges() const {
    return impl_->revision != impl_->savedRevision;
}

// ---- Change listeners -----------------------------------------------------------------------

ListenerId Workbook::addChangeListener(ChangeListener listener) {
    const ListenerId id{impl_->nextListenerId++};
    impl_->listeners.emplace_back(id, std::move(listener));
    return id;
}

void Workbook::removeChangeListener(ListenerId id) {
    auto& listeners = impl_->listeners;
    listeners.erase(std::remove_if(listeners.begin(), listeners.end(),
                                   [&](const auto& entry) { return entry.first == id; }),
                    listeners.end());
}

// ---- Reading --------------------------------------------------------------------------------

namespace {

std::string asciiLower(std::string_view text) {
    std::string lower(text);
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return lower;
}

}  // namespace

Result<std::size_t> Workbook::replaceWithRegex(SheetId sheet, std::string_view search, std::string_view replacement,
                                               FindOptions options) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    std::regex pattern;
    try {
        const auto flags = options.matchCase ? std::regex::ECMAScript : (std::regex::ECMAScript | std::regex::icase);
        pattern = std::regex(std::string(search), flags);
    } catch (const std::regex_error&) {
        return error(EngineError::Code::InvalidFormula, "the search pattern is not a valid regular expression");
    }
    const std::string replacementText(replacement);
    std::vector<Impl::Prepared> changes;
    RangeAddress area{CellAddress{0, 0}, CellAddress{0, 0}};
    entry->cells.forEach([&](CellAddress at, const StoredCell& cell) {
        std::string updated;
        if (options.wholeCell) {
            if (!std::regex_match(cell.input, pattern)) return;
            updated = std::regex_replace(cell.input, pattern, replacementText, std::regex_constants::format_first_only);
        } else {
            if (!std::regex_search(cell.input, pattern)) return;
            updated = std::regex_replace(cell.input, pattern, replacementText);
        }
        if (updated == cell.input) return;
        auto built = buildCell(updated, 0, 0);
        if (!built) return;  // a replacement that makes an invalid formula leaves the cell as it was
        changes.push_back(Impl::Prepared{at, std::move(built).value(), std::nullopt});
        area.first.row = std::min(area.first.row, at.row);
        area.first.column = std::min(area.first.column, at.column);
        area.last.row = std::max(area.last.row, at.row);
        area.last.column = std::max(area.last.column, at.column);
    });
    if (changes.empty()) return std::size_t{0};
    const std::size_t count = changes.size();
    impl_->commit(sheet, std::move(changes), area);
    return count;
}

Result<std::size_t> Workbook::replaceAll(SheetId sheet, std::string_view search, std::string_view replacement, FindOptions options) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (search.empty()) return std::size_t{0};

    if (options.regex) return replaceWithRegex(sheet, search, replacement, options);
    const auto fold = [&](std::string_view text) { return options.matchCase ? std::string(text) : asciiLower(text); };
    const std::string needle = fold(search);
    std::vector<Impl::Prepared> changes;
    RangeAddress area{CellAddress{0, 0}, CellAddress{0, 0}};
    entry->cells.forEach([&](CellAddress at, const StoredCell& cell) {
        const std::string haystack = fold(cell.input);
        std::string updated;
        if (options.wholeCell) {
            if (haystack != needle) return;
            updated = std::string(replacement);
        } else {
            if (haystack.find(needle) == std::string::npos) return;
            // Replace in the original text, at the positions found in the folded copy; folding keeps lengths.
            std::size_t from = 0;
            std::size_t hit;
            while ((hit = haystack.find(needle, from)) != std::string::npos) {
                updated.append(cell.input, from, hit - from);
                updated.append(replacement);
                from = hit + needle.size();
            }
            updated.append(cell.input, from, std::string::npos);
        }
        auto built = buildCell(updated, 0, 0);
        if (!built) return;  // a replacement that makes an invalid formula leaves the cell as it was
        changes.push_back(Impl::Prepared{at, std::move(built).value(), std::nullopt});
    });
    if (changes.empty()) return std::size_t{0};
    for (const Impl::Prepared& change : changes) {
        area.first.row = std::min(area.first.row, change.at.row);
        area.first.column = std::min(area.first.column, change.at.column);
        area.last.row = std::max(area.last.row, change.at.row);
        area.last.column = std::max(area.last.column, change.at.column);
    }
    const std::size_t count = changes.size();
    impl_->commit(sheet, std::move(changes), area);
    return count;
}

Result<std::optional<CellAddress>> Workbook::find(SheetId sheet, std::string_view text, CellAddress from) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (text.empty()) return std::optional<CellAddress>{};
    const std::string needle = asciiLower(text);

    // Stored cells are visited in row order. Cells after `from` come first, then the ones before it.
    std::vector<CellAddress> candidates;
    entry->cells.forEach([&](CellAddress at, const StoredCell&) { candidates.push_back(at); });
    const auto before = [](CellAddress a, CellAddress b) {
        return a.row != b.row ? a.row < b.row : a.column < b.column;
    };
    const auto start = std::find_if(candidates.begin(), candidates.end(), [&](CellAddress at) { return before(from, at); });
    const std::size_t split = static_cast<std::size_t>(start - candidates.begin());
    for (std::size_t n = 0; n < candidates.size(); ++n) {
        const CellAddress at = candidates[(split + n) % candidates.size()];
        const auto view = cell(sheet, at);
        if (!view) return view.error();
        if (asciiLower(view.value().text).find(needle) != std::string::npos) return std::optional<CellAddress>{at};
    }
    return std::optional<CellAddress>{};
}

Result<void> Workbook::setColumnWidth(SheetId sheet, std::uint16_t column, std::uint32_t width) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (column >= kMaxColumns) return error(EngineError::Code::OutOfRange, "column is outside the sheet limits");
    if (width != 0 && (width < kMinColumnWidth || width > kMaxColumnWidth)) {
        return error(EngineError::Code::OutOfRange, "column width is outside the allowed range");
    }
    impl_->record(false);
    auto& widths = impl_->findSheet(sheet)->columnWidths;
    if (width == 0 || width == kDefaultColumnWidth) {
        widths.erase(column);
    } else {
        widths[column] = width;
    }
    impl_->noteArea(sheet, RangeAddress{CellAddress{0, column}, CellAddress{kMaxRows - 1, column}});
    impl_->deliver();
    return {};
}

Result<void> Workbook::setRowHeight(SheetId sheet, std::uint32_t row, std::uint32_t height) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (row >= kMaxRows) return error(EngineError::Code::OutOfRange, "row is outside the sheet limits");
    if (height != 0 && (height < kMinRowHeight || height > kMaxRowHeight)) {
        return error(EngineError::Code::OutOfRange, "row height is outside the allowed range");
    }
    impl_->record(false);
    auto& heights = impl_->findSheet(sheet)->rowHeights;
    if (height == 0 || height == kDefaultRowHeight) {
        heights.erase(row);
    } else {
        heights[row] = height;
    }
    impl_->noteArea(sheet, RangeAddress{CellAddress{row, 0}, CellAddress{row, kMaxColumns - 1}});
    impl_->deliver();
    return {};
}

Result<std::vector<AxisSize>> Workbook::columnWidths(SheetId sheet) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    std::vector<AxisSize> sizes;
    for (const auto& [column, width] : entry->columnWidths) sizes.push_back(AxisSize{column, width});
    return sizes;
}

Result<std::vector<AxisSize>> Workbook::rowHeights(SheetId sheet) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    std::vector<AxisSize> sizes;
    for (const auto& [row, height] : entry->rowHeights) sizes.push_back(AxisSize{row, height});
    return sizes;
}

Result<void> Workbook::setColumnHidden(SheetId sheet, std::uint16_t column, bool hidden) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (column >= kMaxColumns) return error(EngineError::Code::OutOfRange, "column is outside the sheet limits");
    impl_->record(false);
    auto& columns = impl_->findSheet(sheet)->hiddenColumns;
    if (hidden) {
        columns.insert(column);
    } else {
        columns.erase(column);
    }
    impl_->noteArea(sheet, RangeAddress{CellAddress{0, column}, CellAddress{kMaxRows - 1, column}});
    impl_->deliver();
    return {};
}

Result<void> Workbook::setRowHidden(SheetId sheet, std::uint32_t row, bool hidden) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (row >= kMaxRows) return error(EngineError::Code::OutOfRange, "row is outside the sheet limits");
    impl_->record(false);
    auto& rows = impl_->findSheet(sheet)->hiddenRows;
    if (hidden) {
        rows.insert(row);
    } else {
        rows.erase(row);
    }
    impl_->noteArea(sheet, RangeAddress{CellAddress{row, 0}, CellAddress{row, kMaxColumns - 1}});
    impl_->deliver();
    return {};
}

Result<std::vector<std::uint32_t>> Workbook::rowsWithContent(SheetId sheet, std::uint16_t column) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    std::vector<std::uint32_t> rows;
    entry->cells.forEach([&](CellAddress at, const StoredCell&) {
        if (at.column == column) rows.push_back(at.row);
    });
    return rows;
}

Result<std::vector<std::uint16_t>> Workbook::columnsWithContent(SheetId sheet, std::uint32_t row) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    std::vector<std::uint16_t> columns;
    entry->cells.forEach([&](CellAddress at, const StoredCell&) {
        if (at.row == row) columns.push_back(at.column);
    });
    return columns;
}

Result<std::vector<std::uint16_t>> Workbook::hiddenColumns(SheetId sheet) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    return std::vector<std::uint16_t>(entry->hiddenColumns.begin(), entry->hiddenColumns.end());
}

Result<std::vector<std::uint32_t>> Workbook::hiddenRows(SheetId sheet) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    return std::vector<std::uint32_t>(entry->hiddenRows.begin(), entry->hiddenRows.end());
}

Result<CellView> Workbook::cell(SheetId sheet, CellAddress at) const {
    const Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (!at.isValid()) return error(EngineError::Code::OutOfRange, "cell is outside the sheet limits");

    CellView view;
    const StoredCell* stored = entry->cells.find(at);
    if (!stored) {
        return view;
    }
    view.kind = stored->value.kind();
    if (const auto number = stored->value.asNumber()) view.number = *number;
    if (const auto errorValue = stored->value.asError()) view.error = *errorValue;
    view.text = formatValue(stored->value, impl_->styles.get(stored->style).number);
    if (stored->formula) {
        view.formula = "=" + formula::printFormula(*stored->formula, formula::Syntax::A1);
        view.input = view.formula;
    } else {
        view.input = displayText(stored->value);
        // A whole-day serial in a date format is edited as its date, so the text re-enters the same value.
        const NumberFormat& format = impl_->styles.get(stored->style).number;
        if (format.kind == NumberFormatKind::Date && view.kind == CellKind::Number && view.number == std::floor(view.number)) {
            const std::string day = dates::formatIsoDate(view.number);
            if (!day.empty()) view.input = day;
        }
    }
    view.style = stored->style;
    return view;
}

CellStyle Workbook::style(StyleId id) const {
    return impl_->styles.get(id);
}

namespace {

// Formatting writes a style to every cell of the area, so an area is limited. Whole columns are not supported yet.
constexpr std::uint64_t kMaxFormattedCells = 1'000'000;

Result<void> checkStyleArea(RangeAddress area) {
    if (!area.isValid() || area.last.row < area.first.row || area.last.column < area.first.column) {
        return error(EngineError::Code::OutOfRange, "range is outside the sheet limits");
    }
    const std::uint64_t cells = static_cast<std::uint64_t>(area.last.row - area.first.row + 1) *
                                (area.last.column - area.first.column + 1);
    if (cells > kMaxFormattedCells) return error(EngineError::Code::OutOfRange, "the range is too large to format");
    return {};
}

bool isValidStyle(const CellStyle& style) {
    return style.number.decimals <= 15 && style.textColor <= 0xFFFFFF && style.fontSize <= 400 &&
           (!style.fillColor || *style.fillColor <= 0xFFFFFF);
}

}  // namespace

Result<void> Workbook::setStyle(SheetId sheet, RangeAddress area, const CellStyle& style) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (auto ok = checkStyleArea(area); !ok) return ok.error();
    if (!isValidStyle(style)) return error(EngineError::Code::OutOfRange, "style value is out of range");
    const StyleId id = impl_->styles.intern(style);
    impl_->restyle(sheet, area, [id](StyleId) { return id; });
    return {};
}

Result<void> Workbook::formatRange(SheetId sheet, RangeAddress area, const StylePatch& patch) {
    if (auto writable = impl_->checkWritable(); !writable) return writable.error();
    if (!impl_->findSheet(sheet)) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (auto ok = checkStyleArea(area); !ok) return ok.error();
    if (patch.fillColor && *patch.fillColor > 0xFFFFFF) {
        return error(EngineError::Code::OutOfRange, "colour is not 0xRRGGBB");
    }
    if (patch.textColor && *patch.textColor > 0xFFFFFF) {
        return error(EngineError::Code::OutOfRange, "colour is not 0xRRGGBB");
    }
    if (patch.number && patch.number->decimals > 15) return error(EngineError::Code::OutOfRange, "decimals are above 15");
    if (patch.fontSize && (*patch.fontSize == 0 || *patch.fontSize > 400)) {
        return error(EngineError::Code::OutOfRange, "font size is not between 1 and 400");
    }
    impl_->restyle(sheet, area, [&](StyleId current) {
        return impl_->styles.intern(applyPatch(impl_->styles.get(current), patch));
    });
    return {};
}


Result<std::vector<CellView>> Workbook::range(SheetId sheet, RangeAddress area) const {
    if (!area.isValid()) return error(EngineError::Code::OutOfRange, "range is outside the sheet limits");
    if (area.last.row < area.first.row || area.last.column < area.first.column) {
        return error(EngineError::Code::OutOfRange, "range corners are in the wrong order");
    }
    std::vector<CellView> cells;
    for (std::uint32_t row = area.first.row; row <= area.last.row; ++row) {
        for (std::uint32_t column = area.first.column; column <= area.last.column; ++column) {
            auto view = cell(sheet, CellAddress{row, static_cast<std::uint16_t>(column)});
            if (!view) return view.error();
            cells.push_back(std::move(view).value());
        }
    }
    return cells;
}

}  // namespace tableur
