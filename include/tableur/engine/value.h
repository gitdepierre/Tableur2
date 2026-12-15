#pragma once

#include <optional>
#include <string>
#include <variant>

#include "tableur/engine/error.h"

namespace tableur {

enum class CellKind { Empty, Number, Text, Boolean, Error };

// The value stored in a cell, without formatting. Display text is produced separately (F2).
class CellValue {
public:
    CellValue() = default;  // empty cell

    static CellValue number(double value);
    static CellValue text(std::string value);
    static CellValue boolean(bool value);
    static CellValue error(ErrorValue value);

    CellKind kind() const noexcept;

    // Each accessor returns nullopt when the value has a different kind.
    std::optional<double> asNumber() const;
    std::optional<std::string> asText() const;
    std::optional<bool> asBoolean() const;
    std::optional<ErrorValue> asError() const;

    friend bool operator==(const CellValue&, const CellValue&) = default;

private:
    std::variant<std::monostate, double, std::string, bool, ErrorValue> data_;
};

}  // namespace tableur
