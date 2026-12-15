#include "parser.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>
#include <utility>
#include <vector>

#include "tableur/engine/error.h"

namespace tableur::formula {
namespace {

// ---- Corners: "$A$1", "A", "1" -------------------------------------------------------------

enum class CornerKind { Cell, Column, Row };

struct ParsedCorner {
    Corner corner;
    CornerKind kind = CornerKind::Cell;
};

std::optional<std::uint16_t> columnFromLetters(std::string_view letters) {
    std::uint32_t n = 0;
    for (char c : letters) {
        n = n * 26 + static_cast<std::uint32_t>(std::toupper(static_cast<unsigned char>(c)) - 'A' + 1);
        if (n > kMaxColumns) return std::nullopt;
    }
    if (n == 0) return std::nullopt;
    return static_cast<std::uint16_t>(n - 1);
}

// Parses one corner such as "$B3", "AB", "7" or "$A$1". Digits are one-based in the text.
Result<ParsedCorner> parseCornerText(std::string_view text) {
    const auto invalid = [] {
        return EngineError{EngineError::Code::InvalidFormula, "not a valid cell reference"};
    };
    ParsedCorner parsed;
    std::size_t pos = 0;
    if (pos < text.size() && text[pos] == '$') {
        parsed.corner.absoluteColumn = true;
        ++pos;
    }
    const std::size_t lettersStart = pos;
    while (pos < text.size() && std::isalpha(static_cast<unsigned char>(text[pos]))) ++pos;
    const std::string_view letters = text.substr(lettersStart, pos - lettersStart);

    bool absoluteRow = false;
    if (pos < text.size() && text[pos] == '$') {
        absoluteRow = true;
        ++pos;
    }
    const std::size_t digitsStart = pos;
    std::uint64_t row = 0;
    while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
        row = row * 10 + static_cast<std::uint64_t>(text[pos] - '0');
        if (row > kMaxRows) {
            return EngineError{EngineError::Code::OutOfRange, "row is beyond the sheet limit"};
        }
        ++pos;
    }
    const std::string_view digits = text.substr(digitsStart, pos - digitsStart);
    if (pos != text.size()) return invalid();

    if (!letters.empty() && !digits.empty()) {
        const auto column = columnFromLetters(letters);
        if (!column) {
            return EngineError{EngineError::Code::OutOfRange, "column is beyond the sheet limit"};
        }
        if (row == 0) return invalid();
        parsed.kind = CornerKind::Cell;
        parsed.corner.address = CellAddress{static_cast<std::uint32_t>(row - 1), *column};
        parsed.corner.absoluteRow = absoluteRow;
        return parsed;
    }
    if (!letters.empty() && digits.empty() && !absoluteRow) {
        const auto column = columnFromLetters(letters);
        if (!column) {
            return EngineError{EngineError::Code::OutOfRange, "column is beyond the sheet limit"};
        }
        parsed.kind = CornerKind::Column;
        parsed.corner.address = CellAddress{0, *column};
        return parsed;
    }
    if (letters.empty() && !digits.empty() && !parsed.corner.absoluteColumn) {
        if (row == 0) return invalid();
        parsed.kind = CornerKind::Row;
        parsed.corner.address = CellAddress{static_cast<std::uint32_t>(row - 1), 0};
        parsed.corner.absoluteRow = absoluteRow;
        return parsed;
    }
    return invalid();
}

// ---- Tokens ----------------------------------------------------------------------------------

enum class Tok { Number, String, Word, Quoted, Error, Op, LParen, RParen, Sep, Colon, Dot, Bracket, End };

struct Token {
    Tok kind = Tok::End;
    std::string text;     // word, string value, operator, error text, or raw bracket body
    double number = 0.0;
};

Result<std::vector<Token>> tokenize(std::string_view s, Syntax syntax) {
    static constexpr std::pair<std::string_view, ErrorValue> kErrors[] = {
        {"#DIV/0!", ErrorValue::Div0}, {"#VALUE!", ErrorValue::Value}, {"#REF!", ErrorValue::Ref},
        {"#NAME?", ErrorValue::Name},  {"#N/A", ErrorValue::NA},       {"#NUM!", ErrorValue::Num},
        {"#NULL!", ErrorValue::Null},  {"#CIRC!", ErrorValue::Circ},
    };
    std::vector<Token> out;
    std::size_t i = 0;
    const auto fail = [](const char* message) { return EngineError{EngineError::Code::InvalidFormula, message}; };

    while (i < s.size()) {
        const char c = s[i];
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++i;
        } else if (std::isdigit(static_cast<unsigned char>(c)) ||
                   (c == '.' && i + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[i + 1])))) {
            const std::size_t start = i;
            while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
            if (i < s.size() && s[i] == '.') {
                ++i;
                while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
            }
            if (i < s.size() && (s[i] == 'e' || s[i] == 'E')) {
                std::size_t j = i + 1;
                if (j < s.size() && (s[j] == '+' || s[j] == '-')) ++j;
                if (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j]))) {
                    i = j;
                    while (i < s.size() && std::isdigit(static_cast<unsigned char>(s[i]))) ++i;
                }
            }
            Token t{Tok::Number, std::string(s.substr(start, i - start)), 0.0};
            t.number = std::strtod(t.text.c_str(), nullptr);
            out.push_back(std::move(t));
        } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_' || c == '$') {
            const std::size_t start = i;
            while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_' || s[i] == '$')) ++i;
            out.push_back(Token{Tok::Word, std::string(s.substr(start, i - start)), 0.0});
        } else if (c == '"') {
            std::string value;
            ++i;
            while (true) {
                if (i >= s.size()) return fail("unterminated string");
                if (s[i] == '"') {
                    if (i + 1 < s.size() && s[i + 1] == '"') {
                        value.push_back('"');
                        i += 2;
                        continue;
                    }
                    ++i;
                    break;
                }
                value.push_back(s[i++]);
            }
            out.push_back(Token{Tok::String, std::move(value), 0.0});
        } else if (c == '\'') {
            std::string name;
            ++i;
            while (true) {
                if (i >= s.size()) return fail("unterminated sheet name");
                if (s[i] == '\'') {
                    if (i + 1 < s.size() && s[i + 1] == '\'') {
                        name.push_back('\'');
                        i += 2;
                        continue;
                    }
                    ++i;
                    break;
                }
                name.push_back(s[i++]);
            }
            out.push_back(Token{Tok::Quoted, std::move(name), 0.0});
        } else if (c == '#') {
            bool matched = false;
            for (const auto& [text, value] : kErrors) {
                if (s.substr(i, text.size()) == text) {
                    out.push_back(Token{Tok::Error, std::string(text), 0.0});
                    i += text.size();
                    matched = true;
                    break;
                }
            }
            if (!matched) return fail("unknown error literal");
        } else if (c == '[' && syntax == Syntax::OpenFormula) {
            const std::size_t close = s.find(']', i);
            if (close == std::string_view::npos) return fail("unterminated reference");
            out.push_back(Token{Tok::Bracket, std::string(s.substr(i + 1, close - i - 1)), 0.0});
            i = close + 1;
        } else if (c == '(') {
            out.push_back(Token{Tok::LParen, "(", 0.0});
            ++i;
        } else if (c == ')') {
            out.push_back(Token{Tok::RParen, ")", 0.0});
            ++i;
        } else if (c == ',' || c == ';') {
            out.push_back(Token{Tok::Sep, std::string(1, c), 0.0});
            ++i;
        } else if (c == ':') {
            out.push_back(Token{Tok::Colon, ":", 0.0});
            ++i;
        } else if (c == '.') {
            out.push_back(Token{Tok::Dot, ".", 0.0});
            ++i;
        } else if (c == '<' || c == '>' || c == '=') {
            std::string op(1, c);
            if (c == '<' && i + 1 < s.size() && (s[i + 1] == '=' || s[i + 1] == '>')) {
                op.push_back(s[++i]);
            } else if (c == '>' && i + 1 < s.size() && s[i + 1] == '=') {
                op.push_back(s[++i]);
            }
            ++i;
            out.push_back(Token{Tok::Op, std::move(op), 0.0});
        } else if (std::string_view("+-*/^&%").find(c) != std::string_view::npos) {
            out.push_back(Token{Tok::Op, std::string(1, c), 0.0});
            ++i;
        } else {
            return fail("unexpected character");
        }
    }
    out.push_back(Token{Tok::End, "", 0.0});
    return out;
}

// ---- Parser ----------------------------------------------------------------------------------

Expr makeLiteral(CellValue value) {
    Expr e;
    e.kind = Expr::Kind::Literal;
    e.literal = std::move(value);
    return e;
}

ExprPtr share(Expr e) {
    return std::make_shared<const Expr>(std::move(e));
}

class Parser {
public:
    Parser(std::vector<Token> tokens, Syntax syntax) : tokens_(std::move(tokens)), syntax_(syntax) {}

    Result<ExprPtr> parseAll() {
        auto expr = parseComparison();
        if (!expr) return expr;
        if (peek().kind != Tok::End) return fail("unexpected text after the formula");
        return expr;
    }

private:
    const Token& peek(std::size_t ahead = 0) const {
        const std::size_t index = std::min(pos_ + ahead, tokens_.size() - 1);
        return tokens_[index];
    }

    bool isOp(const char* op) const { return peek().kind == Tok::Op && peek().text == op; }

    static EngineError fail(const char* message) {
        return EngineError{EngineError::Code::InvalidFormula, message};
    }

    Result<ExprPtr> binary(BinaryOp op, ExprPtr left, ExprPtr right) {
        Expr e;
        e.kind = Expr::Kind::Binary;
        e.binaryOp = op;
        e.children = {std::move(left), std::move(right)};
        return share(std::move(e));
    }

    Result<ExprPtr> parseComparison() {
        auto left = parseConcat();
        if (!left) return left;
        while (true) {
            BinaryOp op;
            if (isOp("=")) op = BinaryOp::Eq;
            else if (isOp("<>")) op = BinaryOp::Ne;
            else if (isOp("<")) op = BinaryOp::Lt;
            else if (isOp("<=")) op = BinaryOp::Le;
            else if (isOp(">")) op = BinaryOp::Gt;
            else if (isOp(">=")) op = BinaryOp::Ge;
            else return left;
            ++pos_;
            auto right = parseConcat();
            if (!right) return right;
            left = binary(op, std::move(left).value(), std::move(right).value());
        }
    }

    Result<ExprPtr> parseConcat() {
        auto left = parseAdditive();
        if (!left) return left;
        while (isOp("&")) {
            ++pos_;
            auto right = parseAdditive();
            if (!right) return right;
            left = binary(BinaryOp::Concat, std::move(left).value(), std::move(right).value());
        }
        return left;
    }

    Result<ExprPtr> parseAdditive() {
        auto left = parseMultiplicative();
        if (!left) return left;
        while (isOp("+") || isOp("-")) {
            const BinaryOp op = isOp("+") ? BinaryOp::Add : BinaryOp::Sub;
            ++pos_;
            auto right = parseMultiplicative();
            if (!right) return right;
            left = binary(op, std::move(left).value(), std::move(right).value());
        }
        return left;
    }

    Result<ExprPtr> parseMultiplicative() {
        auto left = parsePower();
        if (!left) return left;
        while (isOp("*") || isOp("/")) {
            const BinaryOp op = isOp("*") ? BinaryOp::Mul : BinaryOp::Div;
            ++pos_;
            auto right = parsePower();
            if (!right) return right;
            left = binary(op, std::move(left).value(), std::move(right).value());
        }
        return left;
    }

    // Left-associative, as in Calc: 2^3^2 is 64. Unary minus binds tighter, so -2^2 is 4.
    Result<ExprPtr> parsePower() {
        auto left = parseUnary();
        if (!left) return left;
        while (isOp("^")) {
            ++pos_;
            auto right = parseUnary();
            if (!right) return right;
            left = binary(BinaryOp::Pow, std::move(left).value(), std::move(right).value());
        }
        return left;
    }

    Result<ExprPtr> parseUnary() {
        if (isOp("+") || isOp("-")) {
            Expr e;
            e.kind = Expr::Kind::Unary;
            e.unaryOp = isOp("-") ? UnaryOp::Minus : UnaryOp::Plus;
            ++pos_;
            auto child = parseUnary();
            if (!child) return child;
            e.children = {std::move(child).value()};
            return share(std::move(e));
        }
        return parsePostfix();
    }

    Result<ExprPtr> parsePostfix() {
        auto operand = parsePrimary();
        if (!operand) return operand;
        while (isOp("%")) {
            ++pos_;
            Expr e;
            e.kind = Expr::Kind::Unary;
            e.unaryOp = UnaryOp::Percent;
            e.children = {std::move(operand).value()};
            operand = share(std::move(e));
        }
        return operand;
    }

    Result<ExprPtr> parsePrimary() {
        const Token token = peek();
        switch (token.kind) {
            case Tok::Number: {
                ++pos_;
                // Row range such as 1:3.
                if (peek().kind == Tok::Colon && peek(1).kind == Tok::Number) {
                    const double first = token.number;
                    const double last = peek(1).number;
                    pos_ += 2;
                    return rowRange(first, last, "");
                }
                return share(makeLiteral(CellValue::number(token.number)));
            }
            case Tok::String:
                ++pos_;
                return share(makeLiteral(CellValue::text(token.text)));
            case Tok::Error:
                ++pos_;
                return share(makeLiteral(CellValue::error(errorFromText(token.text))));
            case Tok::LParen: {
                ++pos_;
                auto inner = parseComparison();
                if (!inner) return inner;
                if (peek().kind != Tok::RParen) return fail("missing closing parenthesis");
                ++pos_;
                return inner;
            }
            case Tok::Word:
                return parseWord(token.text, "");
            case Tok::Quoted: {
                ++pos_;
                if (peek().kind != Tok::Dot) return fail("expected '.' after a sheet name");
                ++pos_;
                if (peek().kind != Tok::Word) return fail("expected a cell after the sheet name");
                const std::string word = peek().text;
                ++pos_;
                return parseReferenceAfterSheet(word, token.text);
            }
            case Tok::Bracket:
                ++pos_;
                return parseBracketReference(token.text);
            default:
                return fail("unexpected end or symbol in formula");
        }
    }

    static ErrorValue errorFromText(const std::string& text) {
        if (text == "#DIV/0!") return ErrorValue::Div0;
        if (text == "#VALUE!") return ErrorValue::Value;
        if (text == "#REF!") return ErrorValue::Ref;
        if (text == "#NAME?") return ErrorValue::Name;
        if (text == "#N/A") return ErrorValue::NA;
        if (text == "#NUM!") return ErrorValue::Num;
        if (text == "#NULL!") return ErrorValue::Null;
        return ErrorValue::Circ;
    }

    // Handles a word: a function call, TRUE or FALSE, a reference, a column range, or a sheet prefix.
    Result<ExprPtr> parseWord(const std::string& word, const std::string& sheet) {
        ++pos_;
        if (sheet.empty() && peek().kind == Tok::LParen) {
            return parseCall(word);
        }
        if (sheet.empty() && (word == "TRUE" || word == "FALSE") && peek().kind != Tok::Dot) {
            return share(makeLiteral(CellValue::boolean(word == "TRUE")));
        }
        if (sheet.empty() && peek().kind == Tok::Dot && syntax_ == Syntax::A1) {
            ++pos_;
            if (peek().kind != Tok::Word) return fail("expected a cell after the sheet name");
            const std::string next = peek().text;
            ++pos_;
            return parseReferenceAfterSheet(next, word);
        }
        return parseReferenceAfterSheet(word, sheet);
    }

    // Parses a cell, column or row reference (with an optional range) whose first word is `text`.
    Result<ExprPtr> parseReferenceAfterSheet(const std::string& text, const std::string& sheet) {
        auto first = parseCornerText(text);
        if (!first) {
            // Not a reference: a name, which has no meaning yet (#NAME?, as in Calc).
            if (sheet.empty()) {
                return share(makeLiteral(CellValue::error(ErrorValue::Name)));
            }
            return first.error();
        }
        Reference ref;
        ref.sheet = sheet;
        ref.first = first.value().corner;
        ref.last = ref.first;
        CornerKind kind = first.value().kind;
        const bool hasColon = peek().kind == Tok::Colon && (peek(1).kind == Tok::Word || peek(1).kind == Tok::Number);

        // A bare column or row ("SUM", "7") is only a reference inside a range such as A:B or 1:3.
        if (kind != CornerKind::Cell && !hasColon) {
            if (sheet.empty()) return share(makeLiteral(CellValue::error(ErrorValue::Name)));
            return fail("incomplete reference");
        }

        if (hasColon) {
            // Range: the second corner is a word (cell or column) or a number (row).
            const Token second = peek(1);
            auto last = parseCornerText(second.kind == Tok::Number ? numberText(second.number) : second.text);
            if (!last) return last.error();
            if (last.value().kind != kind) return fail("range corners must be the same kind");
            pos_ += 2;
            ref.isRange = true;
            ref.last = last.value().corner;
        }
        ref.shape = kind == CornerKind::Cell ? RangeShape::Cells
                    : kind == CornerKind::Column ? RangeShape::Columns
                                                 : RangeShape::Rows;
        Expr e;
        e.kind = Expr::Kind::Reference;
        e.reference = std::move(ref);
        return share(std::move(e));
    }

    Result<ExprPtr> rowRange(double first, double last, const std::string& sheet) {
        const auto asRow = [](double value) -> std::optional<std::uint32_t> {
            if (value < 1 || value != static_cast<double>(static_cast<std::uint32_t>(value)) || value > kMaxRows) {
                return std::nullopt;
            }
            return static_cast<std::uint32_t>(value - 1);
        };
        const auto a = asRow(first);
        const auto b = asRow(last);
        if (!a || !b) return fail("invalid row range");
        Expr e;
        e.kind = Expr::Kind::Reference;
        e.reference.sheet = sheet;
        e.reference.first.address = CellAddress{*a, 0};
        e.reference.last.address = CellAddress{*b, 0};
        e.reference.isRange = true;
        e.reference.shape = RangeShape::Rows;
        return share(std::move(e));
    }

    static std::string numberText(double value) {
        return std::to_string(static_cast<std::uint64_t>(value));
    }

    // Bracketed OpenFormula reference, for example [.A1:.B2] or [Sheet1.A1].
    Result<ExprPtr> parseBracketReference(const std::string& body) {
        Reference ref;
        const std::size_t colon = body.find(':');
        const std::string firstPart = body.substr(0, colon);
        const std::string lastPart = colon == std::string::npos ? firstPart : body.substr(colon + 1);

        const auto split = [](const std::string& part) -> std::pair<std::string, std::string> {
            const std::size_t dot = part.rfind('.');
            if (dot == std::string::npos) return {"", part};
            std::string sheetPart = part.substr(0, dot);
            if (!sheetPart.empty() && sheetPart.front() == '$') sheetPart.erase(0, 1);
            if (sheetPart.size() >= 2 && sheetPart.front() == '\'' && sheetPart.back() == '\'') {
                sheetPart = sheetPart.substr(1, sheetPart.size() - 2);
            }
            return {sheetPart, part.substr(dot + 1)};
        };
        const auto [sheetA, cellA] = split(firstPart);
        const auto [sheetB, cellB] = split(lastPart);
        ref.sheet = sheetA;

        auto first = parseCornerText(cellA);
        if (!first) return first.error();
        auto last = parseCornerText(cellB);
        if (!last) return last.error();
        if (first.value().kind != last.value().kind) return fail("range corners must be the same kind");
        if (!sheetB.empty() && sheetB != sheetA) return fail("both corners must be on the same sheet");

        ref.first = first.value().corner;
        ref.last = last.value().corner;
        ref.isRange = colon != std::string::npos;
        const CornerKind kind = first.value().kind;
        ref.shape = kind == CornerKind::Cell ? RangeShape::Cells
                    : kind == CornerKind::Column ? RangeShape::Columns
                                                 : RangeShape::Rows;
        Expr e;
        e.kind = Expr::Kind::Reference;
        e.reference = std::move(ref);
        return share(std::move(e));
    }

    Result<ExprPtr> parseCall(const std::string& word) {
        ++pos_;  // consume '('
        Expr call;
        call.kind = Expr::Kind::Call;
        call.name = word;
        std::transform(call.name.begin(), call.name.end(), call.name.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (peek().kind == Tok::RParen) {
            ++pos_;
            return share(std::move(call));
        }
        while (true) {
            auto arg = parseComparison();
            if (!arg) return arg;
            call.children.push_back(std::move(arg).value());
            if (peek().kind == Tok::Sep) {
                ++pos_;
                continue;
            }
            if (peek().kind == Tok::RParen) {
                ++pos_;
                return share(std::move(call));
            }
            return fail("expected ',' or ')' in a function call");
        }
    }

    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
    Syntax syntax_;
};

}  // namespace

Result<ExprPtr> parseFormula(std::string_view body, Syntax syntax) {
    auto tokens = tokenize(body, syntax);
    if (!tokens) return tokens.error();
    Parser parser(std::move(tokens).value(), syntax);
    return parser.parseAll();
}

}  // namespace tableur::formula
