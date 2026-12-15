#pragma once

// An in-memory stand-in for tableur::Workbook with the same signatures for the calls it implements
// (engine/API.md). The UI tests use it, and the contract tests run against both classes, so a change
// in the real engine that the fake does not follow fails a test (ARCHITECTURE section 2).
//
// The fake stores constants only. Formulas are not evaluated; the contract tests do not use them.

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "tableur/engine/address.h"
#include "tableur/engine/cell_view.h"
#include "tableur/engine/error.h"
#include "tableur/engine/result.h"
#include "tableur/engine/workbook.h"

namespace tableur::fakes {

class FakeWorkbook {
public:
    static Result<FakeWorkbook> create() {
        FakeWorkbook book;
        book.sheets_.push_back(SheetEntry{SheetId{1}, "Sheet1", {}});
        book.nextSheetId_ = 2;
        return book;
    }

    std::vector<SheetInfo> sheets() const {
        std::vector<SheetInfo> infos;
        for (const SheetEntry& sheet : sheets_) infos.push_back(SheetInfo{sheet.id, sheet.name, false});
        return infos;
    }

    Result<SheetId> addSheet(std::string name) {
        if (auto ok = checkName(name); !ok) return ok.error();
        const SheetId id{nextSheetId_++};
        sheets_.push_back(SheetEntry{id, std::move(name), {}});
        ChangeSet changes;
        changes.sheetsChanged.push_back(id);
        notify(changes);
        return id;
    }

    Result<void> setCell(SheetId sheet, CellAddress at, std::string input) {
        SheetEntry* entry = find(sheet);
        if (!entry) return EngineError{EngineError::Code::NoSuchSheet, "no sheet with this id"};
        if (!at.isValid()) return EngineError{EngineError::Code::OutOfRange, "cell is outside the sheet limits"};

        const CellValue value = parse(input);
        if (value.kind() == CellKind::Empty) {
            entry->cells.erase(key(at));
        } else {
            entry->cells[key(at)] = value;
        }
        ChangeSet changes;
        changes.cellsChanged.push_back(RangeAddress{at, at});
        changes.changedRanges.push_back(SheetRange{sheet, RangeAddress{at, at}});
        notify(changes);
        return {};
    }

    Result<CellView> cell(SheetId sheet, CellAddress at) const {
        const SheetEntry* entry = find(sheet);
        if (!entry) return EngineError{EngineError::Code::NoSuchSheet, "no sheet with this id"};
        if (!at.isValid()) return EngineError{EngineError::Code::OutOfRange, "cell is outside the sheet limits"};

        CellView view;
        const auto stored = entry->cells.find(key(at));
        if (stored == entry->cells.end()) return view;
        const CellValue& value = stored->second;
        view.kind = value.kind();
        if (const auto number = value.asNumber()) {
            view.number = *number;
            char buffer[64];
            std::snprintf(buffer, sizeof buffer, "%.15g", *number);
            view.text = buffer;
        } else if (const auto text = value.asText()) {
            view.text = *text;
        } else if (const auto boolean = value.asBoolean()) {
            view.text = *boolean ? "TRUE" : "FALSE";
        }
        view.input = view.text;  // constants only, so the input is the General text
        return view;
    }

    ListenerId addChangeListener(ChangeListener listener) {
        const ListenerId id{nextListenerId_++};
        listeners_.emplace_back(id, std::move(listener));
        return id;
    }

    void removeChangeListener(ListenerId id) {
        std::erase_if(listeners_, [&](const auto& entry) { return entry.first == id; });
    }

private:
    struct SheetEntry {
        SheetId id;
        std::string name;
        std::map<std::uint64_t, CellValue> cells;
    };

    static std::uint64_t key(CellAddress at) { return (static_cast<std::uint64_t>(at.row) << 16) | at.column; }

    SheetEntry* find(SheetId id) {
        for (SheetEntry& sheet : sheets_) {
            if (sheet.id == id) return &sheet;
        }
        return nullptr;
    }
    const SheetEntry* find(SheetId id) const {
        for (const SheetEntry& sheet : sheets_) {
            if (sheet.id == id) return &sheet;
        }
        return nullptr;
    }

    Result<void> checkName(const std::string& name) const {
        if (name.empty() || name.find_first_of("[]*?:/\\.'") != std::string::npos) {
            return EngineError{EngineError::Code::InvalidName, "the sheet name is not valid"};
        }
        for (const SheetEntry& sheet : sheets_) {
            if (sheet.name.size() != name.size()) continue;
            bool same = true;
            for (std::size_t i = 0; i < name.size() && same; ++i) {
                same = std::tolower(static_cast<unsigned char>(sheet.name[i])) ==
                       std::tolower(static_cast<unsigned char>(name[i]));
            }
            if (same) return EngineError{EngineError::Code::NameInUse, "a sheet with this name already exists"};
        }
        return {};
    }

    // Constants only: a number, TRUE or FALSE, or text. Empty input clears the cell.
    static CellValue parse(const std::string& input) {
        if (input.empty()) return CellValue{};
        if (input == "TRUE") return CellValue::boolean(true);
        if (input == "FALSE") return CellValue::boolean(false);
        char* end = nullptr;
        const double number = std::strtod(input.c_str(), &end);
        if (end != input.c_str() && *end == '\0') return CellValue::number(number);
        return CellValue::text(input);
    }

    void notify(const ChangeSet& changes) {
        for (const auto& [id, listener] : listeners_) listener(changes);
    }

    std::vector<SheetEntry> sheets_;
    std::uint32_t nextSheetId_ = 1;
    std::uint32_t nextListenerId_ = 1;
    std::vector<std::pair<ListenerId, ChangeListener>> listeners_;
};

}  // namespace tableur::fakes
