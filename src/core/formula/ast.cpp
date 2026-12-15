#include "ast.h"

#include <algorithm>

namespace tableur::formula {

RangeAddress Reference::area() const {
    const auto lo = [](std::uint32_t a, std::uint32_t b) { return std::min(a, b); };
    const auto hi = [](std::uint32_t a, std::uint32_t b) { return std::max(a, b); };
    const auto loC = [](std::uint16_t a, std::uint16_t b) { return std::min(a, b); };
    const auto hiC = [](std::uint16_t a, std::uint16_t b) { return std::max(a, b); };

    RangeAddress area;
    switch (shape) {
        case RangeShape::Cells:
            area.first = CellAddress{lo(first.address.row, last.address.row), loC(first.address.column, last.address.column)};
            area.last = CellAddress{hi(first.address.row, last.address.row), hiC(first.address.column, last.address.column)};
            break;
        case RangeShape::Columns:
            area.first = CellAddress{0, loC(first.address.column, last.address.column)};
            area.last = CellAddress{kMaxRows - 1, hiC(first.address.column, last.address.column)};
            break;
        case RangeShape::Rows:
            area.first = CellAddress{lo(first.address.row, last.address.row), 0};
            area.last = CellAddress{hi(first.address.row, last.address.row), kMaxColumns - 1};
            break;
    }
    return area;
}

void collectReferences(const Expr& expr, std::vector<Reference>& out) {
    if (expr.kind == Expr::Kind::Reference) {
        out.push_back(expr.reference);
    }
    for (const ExprPtr& child : expr.children) {
        collectReferences(*child, out);
    }
}

}  // namespace tableur::formula
