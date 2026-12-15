#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "tableur/engine/address.h"
#include "tableur/engine/value.h"

namespace tableur::formula {

struct Expr;
using ExprPtr = std::shared_ptr<const Expr>;

enum class BinaryOp { Add, Sub, Mul, Div, Pow, Concat, Eq, Ne, Lt, Le, Gt, Ge };
enum class UnaryOp { Plus, Minus, Percent };

// Shape of a reference: A1 or A1:B2, whole columns A:B, or whole rows 1:3.
enum class RangeShape { Cells, Columns, Rows };

// One corner of a reference, with its "$" markers kept so the formula prints as it was written.
struct Corner {
    CellAddress address;
    bool absoluteColumn = false;
    bool absoluteRow = false;

    friend bool operator==(const Corner&, const Corner&) = default;
};

struct Reference {
    std::string sheet;  // sheet name; empty means the sheet that holds the formula
    Corner first;
    Corner last;        // equal to first for a single cell
    bool isRange = false;
    RangeShape shape = RangeShape::Cells;

    // The cell area this reference covers, with whole columns and rows expanded to the sheet limits.
    RangeAddress area() const;
};

// A parsed formula. Immutable and shared, so copies (for undo) are cheap.
struct Expr {
    enum class Kind { Literal, Reference, Unary, Binary, Call };

    Kind kind = Kind::Literal;
    CellValue literal;        // Literal
    Reference reference;      // Reference
    UnaryOp unaryOp = UnaryOp::Plus;
    BinaryOp binaryOp = BinaryOp::Add;
    std::string name;         // Call: upper-case function name
    std::vector<ExprPtr> children;  // Unary: 1, Binary: 2, Call: arguments
};

// Every reference in the formula, in source order. Used for dependency tracking.
void collectReferences(const Expr& expr, std::vector<Reference>& out);

// Maps each reference of a formula. Returning nullopt replaces the reference with #REF!.
using ReferenceMapper = std::function<std::optional<Reference>(const Reference&)>;

// Copies an expression with its references mapped (used by row and column edits).
ExprPtr mapReferences(const Expr& expr, const ReferenceMapper& map);

}  // namespace tableur::formula
