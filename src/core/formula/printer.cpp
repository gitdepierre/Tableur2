#include <cctype>
#include <cstdio>
#include <string>

#include "parser.h"
#include "tableur/engine/address.h"

namespace tableur::formula {
namespace {

// Operator precedence, lowest first. Higher binds tighter.
enum Prec : int { kComparison = 1, kConcat, kAdditive, kMultiplicative, kPower, kUnary, kPercent, kPrimary };

int precedence(const Expr& e) {
    if (e.kind == Expr::Kind::Binary) {
        switch (e.binaryOp) {
            case BinaryOp::Eq: case BinaryOp::Ne: case BinaryOp::Lt:
            case BinaryOp::Le: case BinaryOp::Gt: case BinaryOp::Ge: return kComparison;
            case BinaryOp::Concat: return kConcat;
            case BinaryOp::Add: case BinaryOp::Sub: return kAdditive;
            case BinaryOp::Mul: case BinaryOp::Div: return kMultiplicative;
            case BinaryOp::Pow: return kPower;
        }
    }
    if (e.kind == Expr::Kind::Unary) {
        return e.unaryOp == UnaryOp::Percent ? kPercent : kUnary;
    }
    return kPrimary;
}

const char* binaryText(BinaryOp op) {
    switch (op) {
        case BinaryOp::Add: return "+";
        case BinaryOp::Sub: return "-";
        case BinaryOp::Mul: return "*";
        case BinaryOp::Div: return "/";
        case BinaryOp::Pow: return "^";
        case BinaryOp::Concat: return "&";
        case BinaryOp::Eq: return "=";
        case BinaryOp::Ne: return "<>";
        case BinaryOp::Lt: return "<";
        case BinaryOp::Le: return "<=";
        case BinaryOp::Gt: return ">";
        case BinaryOp::Ge: return ">=";
    }
    return "?";
}

std::string numberText(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.15g", value);
    std::string text(buffer);
    for (char& c : text) {
        if (c == 'e') c = 'E';
    }
    return text;
}

std::string quoteText(const std::string& text) {
    std::string out = "\"";
    for (char c : text) {
        if (c == '"') out.push_back('"');
        out.push_back(c);
    }
    return out + "\"";
}

// Sheet names with spaces or symbols are quoted. Names that look like cell references are too.
std::string sheetName(const std::string& name) {
    bool plain = !name.empty() && (std::isalpha(static_cast<unsigned char>(name[0])) || name[0] == '_');
    for (char c : name) {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_')) plain = false;
    }
    if (plain && parseA1(name).ok()) plain = false;  // would read as a cell reference
    if (plain) return name;
    std::string quoted = "'";
    for (char c : name) {
        if (c == '\'') quoted.push_back('\'');
        quoted.push_back(c);
    }
    return quoted + "'";
}

// Column letters for a zero-based column index.
std::string columnLetters(std::uint16_t column) {
    std::string letters;
    std::uint32_t n = static_cast<std::uint32_t>(column) + 1;
    while (n > 0) {
        letters.insert(letters.begin(), static_cast<char>('A' + (n - 1) % 26));
        n = (n - 1) / 26;
    }
    return letters;
}

std::string cornerText(const Corner& corner, RangeShape shape) {
    switch (shape) {
        case RangeShape::Cells:
            return std::string(corner.absoluteColumn ? "$" : "") + columnLetters(corner.address.column) +
                   std::string(corner.absoluteRow ? "$" : "") + std::to_string(corner.address.row + 1);
        case RangeShape::Columns:
            return std::string(corner.absoluteColumn ? "$" : "") + columnLetters(corner.address.column);
        case RangeShape::Rows:
            return std::string(corner.absoluteRow ? "$" : "") + std::to_string(corner.address.row + 1);
    }
    return {};
}

std::string referenceText(const Reference& ref, Syntax syntax) {
    if (syntax == Syntax::A1) {
        std::string text = ref.sheet.empty() ? "" : sheetName(ref.sheet) + ".";
        text += cornerText(ref.first, ref.shape);
        if (ref.isRange) text += ":" + cornerText(ref.last, ref.shape);
        return text;
    }
    // OpenFormula: [.A1:.B2], [Sheet1.A1], [.A:.B] for whole columns.
    const std::string prefix = ref.sheet.empty() ? "." : sheetName(ref.sheet) + ".";
    std::string text = "[" + prefix + cornerText(ref.first, ref.shape);
    if (ref.isRange) text += ":." + cornerText(ref.last, ref.shape);
    return text + "]";
}

std::string print(const Expr& e, Syntax syntax);

// Prints a child, adding parentheses when it binds less tightly than its parent requires.
std::string printOperand(const Expr& child, int required, Syntax syntax) {
    const std::string text = print(child, syntax);
    return precedence(child) < required ? "(" + text + ")" : text;
}

std::string print(const Expr& e, Syntax syntax) {
    switch (e.kind) {
        case Expr::Kind::Literal: {
            const CellValue& v = e.literal;
            switch (v.kind()) {
                case CellKind::Empty: return "\"\"";
                case CellKind::Number: return numberText(*v.asNumber());
                case CellKind::Text: return quoteText(*v.asText());
                case CellKind::Boolean:
                    if (syntax == Syntax::OpenFormula) return *v.asBoolean() ? "TRUE()" : "FALSE()";
                    return *v.asBoolean() ? "TRUE" : "FALSE";
                case CellKind::Error: return std::string(errorValueText(*v.asError()));
            }
            return {};
        }
        case Expr::Kind::Reference:
            return referenceText(e.reference, syntax);
        case Expr::Kind::Unary:
            if (e.unaryOp == UnaryOp::Percent) {
                return printOperand(*e.children[0], kPercent, syntax) + "%";
            }
            return std::string(e.unaryOp == UnaryOp::Minus ? "-" : "+") +
                   printOperand(*e.children[0], kUnary, syntax);
        case Expr::Kind::Binary: {
            const int prec = precedence(e);
            // Every operator is left-associative, so only the right operand needs equal-precedence parens.
            const std::string left = printOperand(*e.children[0], prec, syntax);
            const std::string right = [&] {
                const std::string text = print(*e.children[1], syntax);
                return precedence(*e.children[1]) <= prec ? "(" + text + ")" : text;
            }();
            return left + binaryText(e.binaryOp) + right;
        }
        case Expr::Kind::Call: {
            const std::string separator = syntax == Syntax::A1 ? "," : ";";
            std::string text = e.name + "(";
            for (std::size_t i = 0; i < e.children.size(); ++i) {
                if (i > 0) text += separator;
                text += print(*e.children[i], syntax);
            }
            return text + ")";
        }
    }
    return {};
}

}  // namespace

std::string printFormula(const Expr& expr, Syntax syntax) {
    return print(expr, syntax);
}

}  // namespace tableur::formula
