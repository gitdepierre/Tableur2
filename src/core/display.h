#pragma once

#include <string>

#include "tableur/engine/cell_style.h"
#include "tableur/engine/value.h"

namespace tableur {

// Display text of a value with the "General" format.
std::string displayText(const CellValue& value);

// Display text of a value with a number format. Text, booleans and errors are shown as displayText
// shows them; only numbers change.
std::string formatValue(const CellValue& value, const NumberFormat& format);

}  // namespace tableur
