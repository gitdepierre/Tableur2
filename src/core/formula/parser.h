#pragma once

#include <string>
#include <string_view>

#include "ast.h"
#include "tableur/engine/result.h"

namespace tableur::formula {

// The two syntaxes of one AST (ADR-0009). A1 is used in the UI, OpenFormula is stored in files.
enum class Syntax { A1, OpenFormula };

// Parses a formula body, without the leading "=". Accepts "," or ";" between arguments in A1
// syntax. Returns InvalidFormula for syntax errors.
Result<ExprPtr> parseFormula(std::string_view body, Syntax syntax);

// Prints an AST back to text. A1 uses "," between arguments and "Sheet1.A1" references.
// OpenFormula uses ";" and bracketed references such as "[.A1:.B2]". Output has no leading "=".
std::string printFormula(const Expr& expr, Syntax syntax);

}  // namespace tableur::formula
