#pragma once

#include <optional>
#include <string_view>

#include "tableur/engine/result.h"
#include "tableur/engine/value.h"

namespace tableur {

// Interprets what the user typed in a cell (PRD FR-E01). Numbers use "." as the decimal mark
// for now; locale-aware parsing comes with the document locale.
// Empty input gives an empty value. Input starting with "=" is rejected until formulas exist.
Result<CellValue> parseCellInput(std::string_view input);

// Reads a plain decimal number such as "-3.5" or "1e3". Returns nullopt for anything else.
std::optional<double> parseNumber(std::string_view text);

}  // namespace tableur
