#include "tableur/engine/value.h"

#include <utility>

namespace tableur {

CellValue CellValue::number(double value) {
    CellValue result;
    result.data_ = value;
    return result;
}

CellValue CellValue::text(std::string value) {
    CellValue result;
    result.data_ = std::move(value);
    return result;
}

CellValue CellValue::boolean(bool value) {
    CellValue result;
    result.data_ = value;
    return result;
}

CellValue CellValue::error(ErrorValue value) {
    CellValue result;
    result.data_ = value;
    return result;
}

CellKind CellValue::kind() const noexcept {
    switch (data_.index()) {
        case 1: return CellKind::Number;
        case 2: return CellKind::Text;
        case 3: return CellKind::Boolean;
        case 4: return CellKind::Error;
        default: return CellKind::Empty;
    }
}

std::optional<double> CellValue::asNumber() const {
    if (const auto* v = std::get_if<double>(&data_)) return *v;
    return std::nullopt;
}

std::optional<std::string> CellValue::asText() const {
    if (const auto* v = std::get_if<std::string>(&data_)) return *v;
    return std::nullopt;
}

std::optional<bool> CellValue::asBoolean() const {
    if (const auto* v = std::get_if<bool>(&data_)) return *v;
    return std::nullopt;
}

std::optional<ErrorValue> CellValue::asError() const {
    if (const auto* v = std::get_if<ErrorValue>(&data_)) return *v;
    return std::nullopt;
}

}  // namespace tableur
