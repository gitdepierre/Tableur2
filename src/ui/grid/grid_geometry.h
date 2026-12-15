#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "tableur/engine/address.h"
#include "tableur/engine/workbook.h"

namespace tableur::ui {

// Pixel layout of the grid. It has no Qt types, so it can be tested without a display (ADR-0005).
// Columns and rows have the default size unless the sheet sets another (FR-S11). Positions are found from the
// default size and the sizes that differ from it, so a sheet with few custom sizes is cheap to lay out.
class GridGeometry {
public:
    static constexpr int kHeaderWidth = 56;   // row numbers
    static constexpr int kHeaderHeight = 24;  // column letters
    static constexpr int kCellWidth = static_cast<int>(kDefaultColumnWidth);  // the default column width
    static constexpr int kCellHeight = static_cast<int>(kDefaultRowHeight);   // the default row height

    struct Rect {
        int x = 0;
        int y = 0;
        int width = 0;
        int height = 0;
    };

    // The default layout: every column and row has the default size.
    GridGeometry() = default;
    GridGeometry(const std::vector<AxisSize>& columns, const std::vector<AxisSize>& rows);

    int columnWidth(std::uint16_t column) const;
    int rowHeight(std::uint32_t row) const;

    // Position of a cell's top-left corner in the content coordinates, which start below and right of the headers.
    int columnLeft(std::uint16_t column) const;
    int rowTop(std::uint32_t row) const;

    // Total size of the content. The sheet limits make it fit in a 64-bit integer; it is an int for Qt.
    int contentWidth() const;
    int contentHeight() const;

    // The column or row under a position in content coordinates. Positions past the sheet give the last one.
    std::uint32_t columnAt(std::int64_t x) const;
    std::uint32_t rowAt(std::int64_t y) const;

    // The cell under a point in content coordinates, or nothing when the point is outside the sheet.
    std::optional<CellAddress> cellAt(int x, int y) const;

    Rect cellRect(CellAddress at) const;

private:
    std::map<std::uint16_t, int> widths_;  // only the columns whose size differs from the default
    std::map<std::uint32_t, int> heights_;
    std::int64_t widthDelta_ = 0;          // total of (size - default) over all custom columns
    std::int64_t heightDelta_ = 0;
};

}  // namespace tableur::ui
