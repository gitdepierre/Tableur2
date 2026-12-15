#pragma once

#include <filesystem>

#include "document_model.h"
#include "tableur/engine/result.h"

namespace tableur::io {

// Writes an ODS spreadsheet. The file is written to a temporary file in the same folder and then
// renamed over the target, so an interrupted save leaves the previous file intact (FR-F03).
Result<void> writeOds(const std::filesystem::path& file, const DocumentRecord& document);
// The same document as one flat XML file (.fods).
Result<void> writeFlatOds(const std::filesystem::path& file, const DocumentRecord& document);

// Reads an ODS spreadsheet. Returns CorruptFile for damaged files and UnsupportedVersion for files
// written with a newer ODF version (FR-F13).
Result<DocumentRecord> readOds(const std::filesystem::path& file);

}  // namespace tableur::io
