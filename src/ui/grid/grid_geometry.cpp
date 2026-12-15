#include "grid_geometry.h"

#include <algorithm>

namespace tableur::ui {

GridGeometry::GridGeometry(const std::vector<AxisSize>& columns, const std::vector<AxisSize>& rows) {
    for (const AxisSize& column : columns) {
        widths_[static_cast<std::uint16_t>(column.index)] = static_cast<int>(column.size);
        widthDelta_ += static_cast<std::int64_t>(column.size) - kCellWidth;
    }
    for (const AxisSize& row : rows) {
        heights_[row.index] = static_cast<int>(row.size);
        heightDelta_ += static_cast<std::int64_t>(row.size) - kCellHeight;
    }
}

int GridGeometry::columnWidth(std::uint16_t column) const {
    const auto found = widths_.find(column);
    return found == widths_.end() ? kCellWidth : found->second;
}

int GridGeometry::rowHeight(std::uint32_t row) const {
    const auto found = heights_.find(row);
    return found == heights_.end() ? kCellHeight : found->second;
}

int GridGeometry::columnLeft(std::uint16_t column) const {
    std::int64_t left = static_cast<std::int64_t>(column) * kCellWidth;
    for (auto it = widths_.begin(); it != widths_.end() && it->first < column; ++it) left += it->second - kCellWidth;
    return static_cast<int>(left);
}

int GridGeometry::rowTop(std::uint32_t row) const {
    std::int64_t top = static_cast<std::int64_t>(row) * kCellHeight;
    for (auto it = heights_.begin(); it != heights_.end() && it->first < row; ++it) top += it->second - kCellHeight;
    return static_cast<int>(top);
}

int GridGeometry::contentWidth() const {
    return static_cast<int>(static_cast<std::int64_t>(kMaxColumns) * kCellWidth + widthDelta_);
}

int GridGeometry::contentHeight() const {
    return static_cast<int>(static_cast<std::int64_t>(kMaxRows) * kCellHeight + heightDelta_);
}

// Walks the custom sizes in order; the default-sized columns between them are placed by division.
std::uint32_t GridGeometry::columnAt(std::int64_t x) const {
    std::int64_t position = 0;
    std::int64_t column = 0;
    for (const auto& [index, width] : widths_) {
        const std::int64_t run = index - column;  // default-sized columns before this one
        if (x < position + run * kCellWidth) return static_cast<std::uint32_t>(column + (x - position) / kCellWidth);
        position += run * kCellWidth;
        column = index;
        if (x < position + width) return index;
        position += width;
        column = index + 1;
    }
    column += std::max<std::int64_t>(0, (x - position) / kCellWidth);
    return static_cast<std::uint32_t>(std::min<std::int64_t>(column, kMaxColumns - 1));
}

std::uint32_t GridGeometry::rowAt(std::int64_t y) const {
    std::int64_t position = 0;
    std::int64_t row = 0;
    for (const auto& [index, height] : heights_) {
        const std::int64_t run = index - row;
        if (y < position + run * kCellHeight) return static_cast<std::uint32_t>(row + (y - position) / kCellHeight);
        position += run * kCellHeight;
        row = index;
        if (y < position + height) return index;
        position += height;
        row = index + 1;
    }
    row += std::max<std::int64_t>(0, (y - position) / kCellHeight);
    return static_cast<std::uint32_t>(std::min<std::int64_t>(row, kMaxRows - 1));
}

std::optional<CellAddress> GridGeometry::cellAt(int x, int y) const {
    if (x < 0 || y < 0) return std::nullopt;
    if (x >= contentWidth() || y >= contentHeight()) return std::nullopt;
    return CellAddress{rowAt(y), static_cast<std::uint16_t>(columnAt(x))};
}

GridGeometry::Rect GridGeometry::cellRect(CellAddress at) const {
    return Rect{columnLeft(at.column), rowTop(at.row), columnWidth(at.column), rowHeight(at.row)};
}

}  // namespace tableur::ui
