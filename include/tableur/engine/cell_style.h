#pragma once

#include <cstdint>
#include <optional>

namespace tableur {

enum class HorizontalAlign { General, Left, Center, Right };

enum class NumberFormatKind { General, Fixed, Percent };

// How a number is shown. General shows the value as the engine always has. Fixed shows a fixed number of
// decimals, optionally with thousands separators. Percent multiplies by 100 and adds a percent sign.
struct NumberFormat {
    NumberFormatKind kind = NumberFormatKind::General;
    std::uint8_t decimals = 2;  // 0 to 15; ignored for General
    bool grouping = false;      // thousands separators, Fixed only

    friend bool operator==(const NumberFormat&, const NumberFormat&) = default;
};

// The formatting of one cell. Colours are 0xRRGGBB. The default is plain: black text, no fill, General
// alignment, General number format (ADR-0016).
struct CellStyle {
    bool bold = false;
    bool italic = false;
    std::uint32_t textColor = 0x000000;
    std::optional<std::uint32_t> fillColor;
    HorizontalAlign align = HorizontalAlign::General;
    NumberFormat number;

    friend bool operator==(const CellStyle&, const CellStyle&) = default;
};

}  // namespace tableur
