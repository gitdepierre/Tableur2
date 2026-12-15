#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../formula/ast.h"
#include "tableur/engine/address.h"
#include "tableur/engine/value.h"

namespace tableur::io {

// One non-empty cell as stored in a file. A formula cell has a formula; its value is what the file
// last showed, and it is recalculated when the file is opened (ADR-0010).
struct CellRecord {
    CellAddress at;
    CellValue value;
    formula::ExprPtr formula;  // null for a constant
};

struct SheetRecord {
    std::string name;
    std::vector<CellRecord> cells;  // row-major
};

// A zip entry Tableur does not understand. It is kept byte for byte and written back on save (ADR-0011).
struct PreservedPart {
    std::string mediaType;
    std::string bytes;
};

struct DocumentRecord {
    std::vector<SheetRecord> sheets;
    std::map<std::string, PreservedPart> preserved;  // by package path
};

}  // namespace tableur::io
