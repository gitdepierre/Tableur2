#pragma once

#include <string>

#include "tableur/engine/value.h"

namespace tableur {

// Display text of a value with the "General" format (the default for every cell in F2).
// Number formats and dates arrive with styles (F8).
std::string displayText(const CellValue& value);

}  // namespace tableur
