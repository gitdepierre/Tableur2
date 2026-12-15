#include "evaluator.h"

#include <cctype>
#include <cmath>
#include <string>

#include "../cell_input.h"
#include "../display.h"
#include "functions.h"

namespace tableur::formula {
namespace {

std::string upper(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

// Numeric value of a scalar for arithmetic. Booleans count as 1 and 0, blanks as 0, and numeric
// text is read. Other text gives #VALUE!. Errors pass through.
CellValue numberOf(const CellValue& v) {
    switch (v.kind()) {
        case CellKind::Number: return v;
        case CellKind::Boolean: return CellValue::number(*v.asBoolean() ? 1.0 : 0.0);
        case CellKind::Empty: return CellValue::number(0.0);
        case CellKind::Text:
            if (const auto n = parseNumber(*v.asText())) return CellValue::number(*n);
            return CellValue::error(ErrorValue::Value);
        case CellKind::Error: return v;
    }
    return CellValue::error(ErrorValue::Value);
}

// Converts a result to a number value, or an error when it is not finite.
CellValue finiteOrError(double value, ErrorValue onNonFinite) {
    if (!std::isfinite(value)) return CellValue::error(onNonFinite);
    return CellValue::number(value);
}

CellValue applyArithmetic(BinaryOp op, const CellValue& a, const CellValue& b) {
    const CellValue x = numberOf(a);
    const CellValue y = numberOf(b);
    if (x.kind() == CellKind::Error) return x;
    if (y.kind() == CellKind::Error) return y;
    const double l = *x.asNumber();
    const double r = *y.asNumber();
    switch (op) {
        case BinaryOp::Add: return finiteOrError(l + r, ErrorValue::Num);
        case BinaryOp::Sub: return finiteOrError(l - r, ErrorValue::Num);
        case BinaryOp::Mul: return finiteOrError(l * r, ErrorValue::Num);
        case BinaryOp::Div:
            if (r == 0.0) return CellValue::error(ErrorValue::Div0);
            return finiteOrError(l / r, ErrorValue::Num);
        case BinaryOp::Pow:
            if (l == 0.0 && r < 0.0) return CellValue::error(ErrorValue::Div0);
            if (l < 0.0 && std::floor(r) != r) return CellValue::error(ErrorValue::Num);
            return finiteOrError(std::pow(l, r), ErrorValue::Num);
        default: return CellValue::error(ErrorValue::Value);
    }
}

// Text of a scalar for "&". Errors pass through.
CellValue textOf(const CellValue& v) {
    if (v.kind() == CellKind::Error) return v;
    return CellValue::text(displayText(v));
}

CellValue applyComparison(BinaryOp op, const CellValue& a, const CellValue& b) {
    if (a.kind() == CellKind::Error) return a;
    if (b.kind() == CellKind::Error) return b;
    const int c = compareValues(a, b);
    switch (op) {
        case BinaryOp::Eq: return CellValue::boolean(c == 0);
        case BinaryOp::Ne: return CellValue::boolean(c != 0);
        case BinaryOp::Lt: return CellValue::boolean(c < 0);
        case BinaryOp::Le: return CellValue::boolean(c <= 0);
        case BinaryOp::Gt: return CellValue::boolean(c > 0);
        case BinaryOp::Ge: return CellValue::boolean(c >= 0);
        default: return CellValue::error(ErrorValue::Value);
    }
}

bool isComparison(BinaryOp op) {
    return op == BinaryOp::Eq || op == BinaryOp::Ne || op == BinaryOp::Lt ||
           op == BinaryOp::Le || op == BinaryOp::Gt || op == BinaryOp::Ge;
}

}  // namespace

int compareValues(const CellValue& a, const CellValue& b) {
    // Rank by kind: numbers, then text, then booleans. Blank counts as the kind of the other side.
    const auto rank = [](CellKind k) {
        switch (k) {
            case CellKind::Number: return 0;
            case CellKind::Text: return 1;
            case CellKind::Boolean: return 2;
            default: return -1;
        }
    };
    if (a.kind() == CellKind::Empty && b.kind() == CellKind::Empty) return 0;
    if (a.kind() == CellKind::Empty || b.kind() == CellKind::Empty) {
        if (a.kind() == CellKind::Empty && b.kind() == CellKind::Empty) return 0;
        // A blank compares as the empty number, the empty text or FALSE, matching the other side.
        const bool aBlank = a.kind() == CellKind::Empty;
        const CellValue& other = aBlank ? b : a;
        CellValue blank;
        switch (other.kind()) {
            case CellKind::Number: blank = CellValue::number(0.0); break;
            case CellKind::Text: blank = CellValue::text(""); break;
            case CellKind::Boolean: blank = CellValue::boolean(false); break;
            default: return 0;
        }
        return aBlank ? compareValues(blank, b) : compareValues(a, blank);
    }
    if (rank(a.kind()) != rank(b.kind())) {
        return rank(a.kind()) < rank(b.kind()) ? -1 : 1;
    }
    switch (a.kind()) {
        case CellKind::Number: {
            const double x = *a.asNumber();
            const double y = *b.asNumber();
            return x < y ? -1 : (x > y ? 1 : 0);
        }
        case CellKind::Text: {
            const std::string x = upper(*a.asText());
            const std::string y = upper(*b.asText());
            return x < y ? -1 : (x > y ? 1 : 0);
        }
        case CellKind::Boolean: {
            const int x = *a.asBoolean() ? 1 : 0;
            const int y = *b.asBoolean() ? 1 : 0;
            return x < y ? -1 : (x > y ? 1 : 0);
        }
        default:
            return 0;
    }
}

Operand Evaluator::evaluate(const Expr& expr) {
    switch (expr.kind) {
        case Expr::Kind::Literal:
            return expr.literal;

        case Expr::Kind::Reference: {
            const Reference& ref = expr.reference;
            SheetId sheet = home_;
            if (!ref.sheet.empty()) {
                const auto found = resolver_.sheetNamed(ref.sheet);
                if (!found) return CellValue::error(ErrorValue::Ref);
                sheet = *found;
            }
            const RangeAddress area = ref.area();
            if (!ref.isRange) {
                return resolver_.valueAt(sheet, area.first);
            }
            return RangeValue{sheet, area};
        }

        case Expr::Kind::Unary: {
            const CellValue child = scalar(*expr.children[0]);
            if (expr.unaryOp == UnaryOp::Percent) {
                const CellValue n = numberOf(child);
                if (n.kind() == CellKind::Error) return n;
                return CellValue::number(*n.asNumber() / 100.0);
            }
            const CellValue n = numberOf(child);
            if (n.kind() == CellKind::Error) return n;
            return CellValue::number(expr.unaryOp == UnaryOp::Minus ? -*n.asNumber() : *n.asNumber());
        }

        case Expr::Kind::Binary: {
            const CellValue left = scalar(*expr.children[0]);
            const CellValue right = scalar(*expr.children[1]);
            if (expr.binaryOp == BinaryOp::Concat) {
                const CellValue a = textOf(left);
                if (a.kind() == CellKind::Error) return a;
                const CellValue b = textOf(right);
                if (b.kind() == CellKind::Error) return b;
                return CellValue::text(*a.asText() + *b.asText());
            }
            if (isComparison(expr.binaryOp)) {
                return applyComparison(expr.binaryOp, left, right);
            }
            return applyArithmetic(expr.binaryOp, left, right);
        }

        case Expr::Kind::Call: {
            bool handled = false;
            CellValue result = evaluateCall(expr, handled);
            if (handled) return result;

            const FunctionImpl fn = findFunction(expr.name);
            if (!fn) return CellValue::error(ErrorValue::Name);
            std::vector<Operand> args;
            args.reserve(expr.children.size());
            for (const ExprPtr& child : expr.children) {
                args.push_back(evaluate(*child));
            }
            return fn(args, *this);
        }
    }
    return CellValue::error(ErrorValue::Value);
}

// IF and IFERROR evaluate only the branch they need, so they are handled here, not in the table.
CellValue Evaluator::evaluateCall(const Expr& expr, bool& handled) {
    if (expr.name == "IF") {
        handled = true;
        if (expr.children.size() < 2 || expr.children.size() > 3) return CellValue::error(ErrorValue::Value);
        const CellValue condition = scalar(*expr.children[0]);
        if (condition.kind() == CellKind::Error) return condition;
        bool truth = false;
        if (condition.kind() == CellKind::Boolean) {
            truth = *condition.asBoolean();
        } else if (condition.kind() == CellKind::Number) {
            truth = *condition.asNumber() != 0.0;
        } else {
            return CellValue::error(ErrorValue::Value);
        }
        if (truth) return scalar(*expr.children[1]);
        if (expr.children.size() == 3) return scalar(*expr.children[2]);
        return CellValue::boolean(false);
    }
    if (expr.name == "IFERROR") {
        handled = true;
        if (expr.children.size() != 2) return CellValue::error(ErrorValue::Value);
        CellValue value = scalar(*expr.children[0]);
        if (value.kind() == CellKind::Error) return scalar(*expr.children[1]);
        return value;
    }
    handled = false;
    return {};
}

CellValue Evaluator::scalar(const Expr& expr) {
    return valueOf(evaluate(expr));
}

CellValue Evaluator::valueOf(const Operand& operand) {
    if (const auto* value = std::get_if<CellValue>(&operand)) return *value;
    return CellValue::error(ErrorValue::Value);
}

std::uint32_t Evaluator::rowCount(const RangeValue& range) const {
    return range.area.last.row - range.area.first.row + 1;
}

std::uint32_t Evaluator::columnCount(const RangeValue& range) const {
    return static_cast<std::uint32_t>(range.area.last.column - range.area.first.column + 1);
}

CellValue Evaluator::cellAt(const RangeValue& range, std::uint32_t row, std::uint32_t column) {
    return resolver_.valueAt(range.sheet, CellAddress{range.area.first.row + row,
                                                       static_cast<std::uint16_t>(range.area.first.column + column)});
}

void Evaluator::forEachCell(const RangeValue& range, const std::function<void(const CellValue&)>& visit) {
    const std::uint32_t rows = rowCount(range);
    const std::uint32_t columns = columnCount(range);
    for (std::uint32_t r = 0; r < rows; ++r) {
        for (std::uint32_t c = 0; c < columns; ++c) {
            visit(cellAt(range, r, c));
        }
    }
}

}  // namespace tableur::formula
