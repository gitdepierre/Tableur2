#include "display.h"

#include <cstdio>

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

}  // namespace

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
