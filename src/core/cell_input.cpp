#include "cell_input.h"

#include <cctype>
#include <cstdlib>
#include <string>

namespace tableur {
namespace {

std::string_view trim(std::string_view text) {
    const auto isSpace = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!text.empty() && isSpace(text.front())) text.remove_prefix(1);
    while (!text.empty() && isSpace(text.back())) text.remove_suffix(1);
    return text;
}

// Accepts [+-]digits[.digits][(e|E)[+-]digits] with at least one digit in the mantissa.
// Rejects forms strtod also accepts, such as "inf", "nan" and hexadecimal numbers.
bool isPlainNumber(std::string_view text) {
    std::size_t pos = 0;
    const auto digitAt = [&](std::size_t i) { return i < text.size() && std::isdigit(static_cast<unsigned char>(text[i])); };

    if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
    std::size_t mantissaDigits = 0;
    while (digitAt(pos)) { ++pos; ++mantissaDigits; }
    if (pos < text.size() && text[pos] == '.') {
        ++pos;
        while (digitAt(pos)) { ++pos; ++mantissaDigits; }
    }
    if (mantissaDigits == 0) return false;

    if (pos < text.size() && (text[pos] == 'e' || text[pos] == 'E')) {
        ++pos;
        if (pos < text.size() && (text[pos] == '+' || text[pos] == '-')) ++pos;
        if (!digitAt(pos)) return false;
        while (digitAt(pos)) ++pos;
    }
    return pos == text.size();
}

bool equalsIgnoreCase(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

}  // namespace

Result<CellValue> parseCellInput(std::string_view input) {
    const std::string_view text = trim(input);
    if (text.empty()) {
        return CellValue{};
    }
    if (text.front() == '=') {
        return EngineError{EngineError::Code::InvalidFormula, "formulas are not supported yet"};
    }
    if (equalsIgnoreCase(text, "TRUE")) {
        return CellValue::boolean(true);
    }
    if (equalsIgnoreCase(text, "FALSE")) {
        return CellValue::boolean(false);
    }
    if (const auto number = parseNumber(text)) {
        return CellValue::number(*number);
    }
    return CellValue::text(std::string(input));
}

std::optional<double> parseNumber(std::string_view input) {
    const std::string_view text = trim(input);
    if (!isPlainNumber(text)) return std::nullopt;
    // The text was validated above, so strtod reads all of it and only in the "." form.
    const std::string copy(text);
    return std::strtod(copy.c_str(), nullptr);
}

}  // namespace tableur
