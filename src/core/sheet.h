#pragma once

#include <cstdint>
#include <map>
#include <string>

#include "tableur/engine/address.h"
#include "tableur/engine/style_id.h"
#include "tableur/engine/value.h"

namespace tableur {

// What a cell stores internally: the typed input and the computed value.
struct StoredCell {
    std::string input;  // text as typed, kept so the formula text can be shown later
    CellValue value;
    StyleId style;
};

// Sparse cell storage for one sheet. Only non-empty cells take memory.
class Sheet {
public:
    const StoredCell* find(CellAddress at) const {
        const auto it = cells_.find(key(at));
        return it == cells_.end() ? nullptr : &it->second;
    }

    void set(CellAddress at, StoredCell cell) { cells_[key(at)] = std::move(cell); }

    void erase(CellAddress at) { cells_.erase(key(at)); }

private:
    // Row-major packing keeps cells in row order when the map is iterated.
    static std::uint64_t key(CellAddress at) noexcept {
        return (static_cast<std::uint64_t>(at.row) << 16) | at.column;
    }

    std::map<std::uint64_t, StoredCell> cells_;
};

}  // namespace tableur
