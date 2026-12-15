#pragma once

#include <optional>

#include "tableur/engine/address.h"

namespace tableur::ui {

// Pixel layout of the grid. It has no Qt types, so it can be tested without a display (ADR-0005).
// Every column has the same width and every row the same height. Column and row sizes that the user
// can change are not part of F9.
class GridGeometry {
public:
    static constexpr int kHeaderWidth = 56;   // row numbers
    static constexpr int kHeaderHeight = 24;  // column letters
    static constexpr int kCellWidth = 96;
    static constexpr int kCellHeight = 24;

    struct Rect {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    // Position of a cell's top-left corner in the content coordinates, which start below and right of
    // the headers.
    static int columnLeft(std::uint16_t column) { return column * kCellWidth; }
    static int rowTop(std::uint32_t row) { return static_cast<int>(row) * kCellHeight; }

    // Total size of the content. The sheet limits make it fit in an int.
    static int contentWidth() { return kMaxColumns * kCellWidth; }
    static int contentHeight() { return static_cast<int>(kMaxRows) * kCellHeight; }

    // The cell under a point in content coordinates, or nothing when the point is outside the sheet.
    static std::optional<CellAddress> cellAt(int x, int y) {
        if (x < 0 || y < 0) return std::nullopt;
        const auto column = x / kCellWidth;
        const auto row = y / kCellHeight;
        if (column >= kMaxColumns || row >= static_cast<int>(kMaxRows)) return std::nullopt;
        return CellAddress{static_cast<std::uint32_t>(row), static_cast<std::uint16_t>(column)};
    }

    static Rect cellRect(CellAddress at) {
        return Rect{columnLeft(at.column), rowTop(at.row), kCellWidth, kCellHeight};
    }
};

}  // namespace tableur::ui
