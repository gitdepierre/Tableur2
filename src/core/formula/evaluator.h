#pragma once

#include <functional>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

#include "ast.h"
#include "tableur/engine/address.h"
#include "tableur/engine/value.h"
#include "tableur/engine/workbook.h"

namespace tableur::formula {

// A range is kept lazily as an area; its cells are read through the Resolver when needed.
struct RangeValue {
    SheetId sheet;
    RangeAddress area;
};

// What evaluating an expression produces: one value, or a range of cells.
using Operand = std::variant<CellValue, RangeValue>;

// Supplied by the calculator. Reads a sheet by name and the value of a cell. A formula cell is
// computed on demand, and a cycle yields #CIRC! (ADR-0010).
class Resolver {
public:
    virtual ~Resolver() = default;
    virtual std::optional<SheetId> sheetNamed(std::string_view name) const = 0;
    virtual CellValue valueAt(SheetId sheet, CellAddress at) = 0;
};

// Evaluates one formula that lives on `home`. Functions use it to read ranges.
class Evaluator {
public:
    Evaluator(Resolver& resolver, SheetId home) noexcept : resolver_(resolver), home_(home) {}

    Operand evaluate(const Expr& expr);

    // Evaluates to a single value. A range becomes #VALUE!.
    CellValue scalar(const Expr& expr);
    CellValue valueOf(const Operand& operand);

    // Visits every cell of a range in row-major order.
    void forEachCell(const RangeValue& range, const std::function<void(const CellValue&)>& visit);

    // Value at a position inside the range, zero-based from the range's top-left corner.
    CellValue cellAt(const RangeValue& range, std::uint32_t row, std::uint32_t column);
    std::uint32_t rowCount(const RangeValue& range) const;
    std::uint32_t columnCount(const RangeValue& range) const;

private:
    CellValue evaluateCall(const Expr& expr, bool& handled);
    Resolver& resolver_;
    SheetId home_;
};

// Ordering used by comparisons and lookups: numbers < text < booleans, blanks match any kind.
// Text compares ignoring case. Returns -1, 0 or 1.
int compareValues(const CellValue& a, const CellValue& b);

}  // namespace tableur::formula
