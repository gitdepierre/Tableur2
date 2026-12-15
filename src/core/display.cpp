#include "display.h"

#include "date.h"

#include <cmath>
#include <cstdio>
#include <string>

#include <algorithm>

#include "tableur/engine/error.h"

namespace tableur {
namespace {

// Up to 15 significant digits, as spreadsheets show them, with no trailing zeros.
// Negative zero is shown as zero.
std::string formatNumber(double value) {
    if (value == 0.0) return "0";
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.15g", value);
    std::string text(buffer);
    // Use the spreadsheet exponent form, for example 1E+20 instead of 1e+20.
    for (char& c : text) {
        if (c == 'e') c = 'E';
    }
    return text;
}

// Inserts a thousands separator every three digits of the integer part of a plain decimal string.
std::string groupThousands(const std::string& text) {
    const std::size_t start = text.front() == '-' ? 1 : 0;
    std::size_t end = text.find('.');
    if (end == std::string::npos) end = text.size();
    std::string out = text.substr(0, start);
    for (std::size_t i = start; i < end; ++i) {
        if (i > start && (end - i) % 3 == 0) out.push_back(',');
        out.push_back(text[i]);
    }
    out += text.substr(end);
    return out;
}

// Fixed decimals. Rounding that leaves only zeros drops the minus sign, so -0.001 shows as 0.00.
std::string formatFixed(double value, unsigned decimals, bool grouping) {
    char buffer[400];
    std::snprintf(buffer, sizeof buffer, "%.*f", static_cast<int>(decimals), value);
    std::string text(buffer);
    if (text.front() == '-' && text.find_first_not_of("-0.") == std::string::npos) text.erase(0, 1);
    return grouping ? groupThousands(text) : text;
}

}  // namespace

std::string formatValue(const CellValue& value, const NumberFormat& format) {
    const auto number = value.asNumber();
    if (!number || format.kind == NumberFormatKind::General) return displayText(value);
    const unsigned decimals = std::min<unsigned>(format.decimals, 15);
    if (!std::isfinite(*number)) return displayText(value);
    switch (format.kind) {
        case NumberFormatKind::Fixed:
            return formatFixed(*number, decimals, format.grouping);
        case NumberFormatKind::Percent:
            return formatFixed(*number * 100.0, decimals, false) + "%";
        case NumberFormatKind::Date: {
            // A serial that is not a day in range keeps its number text.
            const std::string day = dates::formatIsoDate(*number);
            return day.empty() ? displayText(value) : day;
        }
        case NumberFormatKind::General:
            break;
    }
    return displayText(value);
}

std::string displayText(const CellValue& value) {
    switch (value.kind()) {
        case CellKind::Empty:
            return {};
        case CellKind::Number:
            return formatNumber(*value.asNumber());
        case CellKind::Text:
            return *value.asText();
        case CellKind::Boolean:
            return *value.asBoolean() ? "TRUE" : "FALSE";
        case CellKind::Error:
            return std::string(errorValueText(*value.asError()));
    }
    return {};
}

}  // namespace tableur
