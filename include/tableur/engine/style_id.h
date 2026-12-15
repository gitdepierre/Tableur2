#pragma once

#include <cstdint>

namespace tableur {

// Handle into a workbook's style pool (ADR-0016). Valid only for the workbook that issued it.
// Id 0 is the default style, which every new cell has.
struct StyleId {
    std::uint32_t value = 0;

    friend bool operator==(const StyleId&, const StyleId&) = default;
};

}  // namespace tableur
