#include "tableur/engine/workbook.h"

#include <algorithm>
#include <cctype>
#include <string_view>
#include <utility>

#include "cell_input.h"
#include "display.h"
#include "sheet.h"

namespace tableur {
namespace {

bool isBlank(std::string_view text) {
    return std::all_of(text.begin(), text.end(), [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; });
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

}  // namespace

struct Workbook::Impl {
    struct SheetEntry {
        SheetId id;
        std::string name;
        Sheet cells;
    };

    std::vector<SheetEntry> sheets;
    std::uint32_t nextSheetId = 1;

    SheetEntry* findSheet(SheetId id) {
        const auto it = std::find_if(sheets.begin(), sheets.end(), [&](const SheetEntry& s) { return s.id == id; });
        return it == sheets.end() ? nullptr : &*it;
    }

    const SheetEntry* findSheet(SheetId id) const {
        return const_cast<Impl*>(this)->findSheet(id);
    }

    // Checks a sheet name against the rules in workbook.h. `self` is the sheet being renamed,
    // or nullopt-like zero id when adding a new sheet, so that a sheet may keep its own name.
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
    return id;
}

Result<void> Workbook::renameSheet(SheetId sheet, std::string name) {
    Impl::SheetEntry* entry = impl_->findSheet(sheet);
    if (!entry) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (auto ok = impl_->checkName(name, sheet); !ok) return ok.error();
    entry->name = std::move(name);
    return {};
}

Result<void> Workbook::removeSheet(SheetId sheet) {
    const auto it = std::find_if(impl_->sheets.begin(), impl_->sheets.end(),
                                 [&](const Impl::SheetEntry& s) { return s.id == sheet; });
    if (it == impl_->sheets.end()) return error(EngineError::Code::NoSuchSheet, "no sheet with this id");
    if (impl_->sheets.size() == 1) return error(EngineError::Code::LastSheet, "a workbook keeps at least one sheet");
    impl_->sheets.erase(it);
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

    auto parsed = parseCellInput(input);
    if (!parsed) return parsed.error();
    if (parsed.value().kind() == CellKind::Empty) {
        // Clearing removes the value; the cell's style goes with it (styles arrive in F8).
        entry->cells.erase(at);
        return {};
    }
    StoredCell cell;
    cell.input = std::move(input);
    cell.value = std::move(parsed).value();
    entry->cells.set(at, std::move(cell));
    return {};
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
