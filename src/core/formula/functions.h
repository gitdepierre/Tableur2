#pragma once

#include <string_view>
#include <vector>

#include "evaluator.h"

namespace tableur::formula {

// A built-in function. Arguments are already evaluated. The result may be an error value.
using FunctionImpl = CellValue (*)(const std::vector<Operand>& args, Evaluator& ev);

// Returns the implementation for an upper-case function name, or nullptr if there is none.
FunctionImpl findFunction(std::string_view upperName);

}  // namespace tableur::formula
