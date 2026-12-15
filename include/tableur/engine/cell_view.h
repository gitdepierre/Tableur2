#pragma once

#include <string>

#include "tableur/engine/error.h"
#include "tableur/engine/style_id.h"
#include "tableur/engine/value.h"

namespace tableur {

// A copy of one cell's state, safe to keep after later edits (engine API, section 1).
struct CellView {
    CellKind kind = CellKind::Empty;
    double number = 0.0;            // valid when kind == Number
    std::string text;               // display text, formatted by the engine
    std::string input;              // the text that re-enters the cell: the formula with '=', or the value
                                    // as General text (not formatted); used to edit the cell
    std::string formula;            // A1 syntax with the leading '=', empty if not a formula
    ErrorValue error = ErrorValue::Value;  // valid when kind == Error
    StyleId style;

    friend bool operator==(const CellView&, const CellView&) = default;
};

}  // namespace tableur
