#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "tableur/engine/address.h"
#include "tableur/engine/cell_view.h"
#include "tableur/engine/result.h"

namespace tableur {

// Identifies a sheet. Ids are never reused within a workbook, so a removed sheet's id stays invalid.
struct SheetId {
    std::uint32_t value = 0;

    friend bool operator==(const SheetId&, const SheetId&) = default;
};

struct SheetInfo {
    SheetId id;
    std::string name;
    bool hidden = false;
};

// What one successful command changed. Cells changed by recalculation are included.
struct ChangeSet {
    std::vector<RangeAddress> cellsChanged;
    std::vector<SheetId> sheetsChanged;  // sheets added, renamed, removed or reordered
    bool structureChanged = false;       // rows or columns inserted or deleted (F5)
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

    ~Workbook();
    Workbook(Workbook&&) noexcept;
    Workbook& operator=(Workbook&&) noexcept;
    Workbook(const Workbook&) = delete;
    Workbook& operator=(const Workbook&) = delete;

    // Sheets (FR-W01). Names are non-empty, unique ignoring case, and may not contain
    // any of: [ ] * ? : / \ . '. Returns InvalidName or NameInUse otherwise.
    Result<SheetId> addSheet(std::string name);
    Result<void> renameSheet(SheetId sheet, std::string name);
    // Returns LastSheet when removing the only sheet left.
    Result<void> removeSheet(SheetId sheet);
    std::vector<SheetInfo> sheets() const;

    // Cells. Input is what the user typed: a number, TRUE or FALSE, text, or an empty string
    // to clear the cell. Input that starts with "=" is a formula (not supported before F3).
    Result<void> setCell(SheetId sheet, CellAddress at, std::string input);
    Result<CellView> cell(SheetId sheet, CellAddress at) const;
    // Row-major copy of every cell in the area.
    Result<std::vector<CellView>> range(SheetId sheet, RangeAddress area) const;

    // Change notifications. After each successful command, each listener receives one ChangeSet
    // before the call returns. The listener runs on the calling thread.
    ListenerId addChangeListener(ChangeListener listener);
    void removeChangeListener(ListenerId id);

private:
    struct Impl;
    explicit Workbook(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace tableur
