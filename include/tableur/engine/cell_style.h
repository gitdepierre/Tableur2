#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace tableur {

enum class HorizontalAlign { General, Left, Center, Right };
// Where text sits vertically in a cell. Middle is the default (FR-S04).
enum class VerticalAlign { Top, Middle, Bottom };

enum class NumberFormatKind { General, Fixed, Percent, Date };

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
// Which edges of a cell have a thin black border (FR-S01 and FR-S04 in part).
struct Borders {
    bool top = false;
    bool bottom = false;
    bool left = false;
    bool right = false;

    friend bool operator==(const Borders&, const Borders&) = default;
};

struct CellStyle {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool strikethrough = false;
    bool wrap = false;             // wrap text inside the cell
    Borders borders;
    std::string fontFamily;        // empty: the application's default font
    std::uint16_t fontSize = 0;    // points; 0: the default size. Valid values are 0 and 1 to 400.
    std::uint32_t textColor = 0x000000;
    std::optional<std::uint32_t> fillColor;
    HorizontalAlign align = HorizontalAlign::General;
    VerticalAlign vertical = VerticalAlign::Middle;
    NumberFormat number;

    friend bool operator==(const CellStyle&, const CellStyle&) = default;
};

// A change to some properties of a cell's style. A property that is not set keeps its value (FR-S01 to FR-S04).
struct StylePatch {
    std::optional<bool> bold;
    std::optional<bool> italic;
    std::optional<std::uint32_t> textColor;
    std::optional<std::uint32_t> fillColor;
    bool clearFill = false;  // removes the fill; checked after fillColor
    std::optional<HorizontalAlign> align;
    std::optional<VerticalAlign> vertical;
    std::optional<NumberFormat> number;
    std::optional<bool> underline;
    std::optional<bool> strikethrough;
    std::optional<bool> wrap;
    std::optional<std::string> fontFamily;
    std::optional<std::uint16_t> fontSize;
    std::optional<Borders> borders;

    friend bool operator==(const StylePatch&, const StylePatch&) = default;
};

// Applies a patch to a style and returns the result.
inline CellStyle applyPatch(CellStyle style, const StylePatch& patch) {
    if (patch.bold) style.bold = *patch.bold;
    if (patch.italic) style.italic = *patch.italic;
    if (patch.textColor) style.textColor = *patch.textColor;
    if (patch.fillColor) style.fillColor = *patch.fillColor;
    if (patch.clearFill) style.fillColor.reset();
    if (patch.align) style.align = *patch.align;
    if (patch.number) style.number = *patch.number;
    if (patch.underline) style.underline = *patch.underline;
    if (patch.strikethrough) style.strikethrough = *patch.strikethrough;
    if (patch.wrap) style.wrap = *patch.wrap;
    if (patch.vertical) style.vertical = *patch.vertical;
    if (patch.fontFamily) style.fontFamily = *patch.fontFamily;
    if (patch.fontSize) style.fontSize = *patch.fontSize;
    if (patch.borders) style.borders = *patch.borders;
    return style;
}

}  // namespace tableur
