#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../formula/ast.h"
#include "tableur/engine/address.h"
#include "tableur/engine/cell_style.h"
#include "tableur/engine/value.h"

namespace tableur::io {

// One non-empty cell as stored in a file. A formula cell has a formula; its value is what the file
// last showed, and it is recalculated when the file is opened (ADR-0010).
struct CellRecord {
    CellAddress at;
    CellValue value;
    formula::ExprPtr formula;  // null for a constant
    std::uint32_t styleIndex = 0;  // index into DocumentRecord::styles; 0 is the default style
};

struct SheetRecord {
    std::string name;
    bool hidden = false;
    std::vector<CellRecord> cells;  // row-major
    std::map<std::uint16_t, std::uint32_t> columnWidths;  // pixels; only sizes other than the default
    std::map<std::uint32_t, std::uint32_t> rowHeights;
    std::set<std::uint16_t> hiddenColumns;
    std::set<std::uint32_t> hiddenRows;
};

// A zip entry Tableur does not understand. It is kept byte for byte and written back on save (ADR-0011).
struct PreservedPart {
    std::string mediaType;
    std::string bytes;
};

// Document properties, kept in the file's meta.xml (FR-W04).
struct DocumentProperties {
    std::string title;
    std::string author;
    std::string description;

    friend bool operator==(const DocumentProperties&, const DocumentProperties&) = default;
};

struct DocumentRecord {
    bool newerVersion = false;  // written by a newer ODF version than Tableur writes (FR-F13)
    DocumentProperties properties;
    std::vector<CellStyle> styles;  // styles[0] is the default style
    std::vector<SheetRecord> sheets;
    std::map<std::string, PreservedPart> preserved;  // by package path
};

}  // namespace tableur::io
