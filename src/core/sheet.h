#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "formula/ast.h"
#include "tableur/engine/address.h"
#include "tableur/engine/style_id.h"
#include "tableur/engine/value.h"

namespace tableur {

// What a cell stores internally: the typed input, its formula (if any) and its computed value.
struct StoredCell {
    std::string input;  // text as typed
    CellValue value;    // constant, or the last computed value of the formula
    StyleId style;
    std::shared_ptr<const formula::Expr> formula;  // null for a constant

    // References the formula reads, from its syntax. Used to find which formulas a change affects.
    std::vector<formula::Reference> references;

    bool dirty = false;     // the value is out of date and must be computed again
    bool calcBusy = false;  // being computed right now (a cycle if it is asked for again)
};

// Sparse cell storage for one sheet. Only non-empty cells take memory.
class Sheet {
public:
    StoredCell* find(CellAddress at) {
        const auto it = cells_.find(key(at));
        return it == cells_.end() ? nullptr : &it->second;
    }

    const StoredCell* find(CellAddress at) const {
        const auto it = cells_.find(key(at));
        return it == cells_.end() ? nullptr : &it->second;
    }

    void set(CellAddress at, StoredCell cell) { cells_[key(at)] = std::move(cell); }

    void erase(CellAddress at) { cells_.erase(key(at)); }

    // Moves cells: `move` gives the new address of a cell, or nullopt to drop it.
    template <typename Move>
    void remap(Move&& move) {
        std::map<std::uint64_t, StoredCell> next;
        for (auto& [k, cell] : cells_) {
            if (const auto to = move(addressOf(k))) {
                next.emplace(key(*to), std::move(cell));
            }
        }
        cells_ = std::move(next);
    }

    // Visits every non-empty cell in row-major order.
    template <typename Visit>
    void forEach(Visit&& visit) {
        for (auto& [k, cell] : cells_) {
            visit(addressOf(k), cell);
        }
    }

    template <typename Visit>
    void forEach(Visit&& visit) const {
        for (const auto& [k, cell] : cells_) {
            visit(addressOf(k), cell);
        }
    }

private:
    // Row-major packing keeps cells in row order when the map is iterated.
    static std::uint64_t key(CellAddress at) noexcept {
        return (static_cast<std::uint64_t>(at.row) << 16) | at.column;
    }

    static CellAddress addressOf(std::uint64_t k) noexcept {
        return CellAddress{static_cast<std::uint32_t>(k >> 16), static_cast<std::uint16_t>(k & 0xFFFF)};
    }

    std::map<std::uint64_t, StoredCell> cells_;
};

}  // namespace tableur
