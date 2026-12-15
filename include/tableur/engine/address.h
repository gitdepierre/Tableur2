#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "tableur/engine/result.h"

namespace tableur {

// Limits of one sheet (NFR-02, same as LibreOffice Calc).
inline constexpr std::uint32_t kMaxRows = 1'048'576;
inline constexpr std::uint16_t kMaxColumns = 16'384;

// A zero-based cell position. A1 is {0, 0}.
struct CellAddress {
    std::uint32_t row = 0;
    std::uint16_t column = 0;

    bool isValid() const noexcept { return row < kMaxRows && column < kMaxColumns; }

    friend bool operator==(const CellAddress&, const CellAddress&) = default;
};

// An inclusive rectangle of cells.
struct RangeAddress {
    CellAddress first;
    CellAddress last;

    bool isValid() const noexcept { return first.isValid() && last.isValid(); }

    friend bool operator==(const RangeAddress&, const RangeAddress&) = default;
};

// Formats an address in A1 notation, for example {0, 0} -> "A1" and {0, 26} -> "AA1".
// The address must be valid.
std::string toA1(CellAddress address);

// Parses A1 notation (case-insensitive, no "$" markers). Returns InvalidFormula for syntax
// errors and OutOfRange when the column or row is beyond the sheet limits.
Result<CellAddress> parseA1(std::string_view text);

}  // namespace tableur
