#include "tableur/engine/workbook.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string_view>
#include <utility>

#include "cell_input.h"
#include "display.h"
#include "formula/evaluator.h"
#include "formula/parser.h"
#include "sheet.h"

namespace tableur {
namespace {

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

}  // namespace

// The workbook's state. It is also the resolver that formulas read cells through.
struct Workbook::Impl : formula::Resolver {
    struct SheetEntry {
        SheetId id;
        std::string name;
        Sheet cells;
    };

    struct Location {
        SheetId sheet;
        CellAddress at;
    };

    std::vector<SheetEntry> sheets;
    std::uint32_t nextSheetId = 1;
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
            changes.cellsChanged.push_back(RangeAddress{at, at});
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
            if (target == where.sheet && contains(ref.area(), where.at)) return true;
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

    // Marks every formula dirty. Used when sheet names change, because references resolve by name.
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

    // Delivers the collected changes to every listener, then starts a new collection.
    void deliver() {
        ChangeSet done = std::move(changes);
        changes = ChangeSet{};
        for (const auto& [id, listener] : listeners) {
            listener(done);
        }
    }
};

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
    if (auto ok = impl_->checkName(name, SheetId{0}); !ok) return ok.error();
    const SheetId id{impl_->nextSheetId++};
    impl_->sheets.push_back(Impl::SheetEntry{id, std::move(name), Sheet{}});
    impl_->changes.sheetsChanged.push_back(id);
    impl_->markAllFormulasDirty();  // formulas that named this sheet may now resolve
    impl_->recalculate();
    impl_->deliver();
    return id;
}

Result<void> Workbook::renameSheet(SheetId sheet, std::string name) {
    Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (auto ok = impl_->checkName(name, sheet); !ok) return ok.error();
    entry->name = std::move(name);
    impl_->changes.sheetsChanged.push_back(sheet);
    impl_->markAllFormulasDirty();
    impl_->recalculate();
    impl_->deliver();
    return {};
}

Result<void> Workbook::removeSheet(SheetId sheet) {
    const auto it = std::find_if(impl_->sheets.begin(), impl_->sheets.end(),
                                 [&](const Impl::SheetEntry& s) { return s.id == sheet; });
    if (it == impl_->sheets.end()) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (impl_->sheets.size() == 1) return error(EngineError::Code::LastSheet, "a workbook keeps at least one sheet");
    impl_->sheets.erase(it);
    impl_->changes.sheetsChanged.push_back(sheet);
    impl_->markAllFormulasDirty();  // formulas that used the sheet now show #REF!
    impl_->recalculate();
    impl_->deliver();
    return {};
}

std::vector<SheetInfo> Workbook::sheets() const {
    std::vector<SheetInfo> result;
    result.reserve(impl_->sheets.size());
    for (const auto& s : impl_->sheets) {
        result.push_back(SheetInfo{s.id, s.name, false});
    }
    return result;
}

Result<void> Workbook::setCell(SheetId sheet, CellAddress at, std::string input) {
    Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (!at.isValid()) return error(EngineError::Code::OutOfRange, "cell is outside the sheet limits");

    const std::string_view text = trimmed(input);
    StoredCell cell;
    if (!text.empty() && text.front() == '=') {
        auto parsed = formula::parseFormula(text.substr(1), formula::Syntax::A1);
        if (!parsed) return parsed.error();
        cell.input = std::move(input);
        cell.formula = std::move(parsed).value();
        cell.dirty = true;
        formula::collectReferences(*cell.formula, cell.references);
    } else {
        auto parsed = parseCellInput(input);
        if (!parsed) return parsed.error();
        if (parsed.value().kind() == CellKind::Empty) {
            // Clearing removes the value; the cell's style goes with it (styles arrive in F8).
            entry->cells.erase(at);
            impl_->changes.cellsChanged.push_back(RangeAddress{at, at});
            impl_->markDependents({Impl::Location{sheet, at}});
            impl_->recalculate();
            impl_->deliver();
            return {};
        }
        cell.input = std::move(input);
        cell.value = std::move(parsed).value();
    }

    entry->cells.set(at, std::move(cell));
    impl_->changes.cellsChanged.push_back(RangeAddress{at, at});
    impl_->markDependents({Impl::Location{sheet, at}});
    impl_->recalculate();
    impl_->deliver();
    return {};
}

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
    view.text = displayText(stored->value);
    if (stored->formula) {
        view.formula = "=" + formula::printFormula(*stored->formula, formula::Syntax::A1);
    }
    view.style = stored->style;
    return view;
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
