#pragma once

#include <string_view>

#include "tableur/engine/result.h"
#include "tableur/engine/value.h"

namespace tableur {

// Interprets what the user typed in a cell (PRD FR-E01). Numbers use "." as the decimal mark
// for now; locale-aware parsing comes with the document locale.
// Empty input gives an empty value. Input starting with "=" is rejected until formulas exist.
Result<CellValue> parseCellInput(std::string_view input);

}  // namespace tableur
