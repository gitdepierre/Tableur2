#include "tableur/engine/error.h"

namespace tableur {

std::string_view errorValueText(ErrorValue error) noexcept {
    switch (error) {
        case ErrorValue::Div0: return "#DIV/0!";
        case ErrorValue::Value: return "#VALUE!";
        case ErrorValue::Ref: return "#REF!";
        case ErrorValue::Name: return "#NAME?";
        case ErrorValue::NA: return "#N/A";
        case ErrorValue::Num: return "#NUM!";
        case ErrorValue::Null: return "#NULL!";
        case ErrorValue::Circ: return "#CIRC!";
    }
    return "#VALUE!";
}

}  // namespace tableur
