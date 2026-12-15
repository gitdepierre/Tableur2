#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "tableur/engine/result.h"
#include "tableur/engine/workbook.h"

namespace tableur::io {

using CsvRecord = std::vector<std::string>;

// Converts file bytes to UTF-8. Automatic reads UTF-8 (a byte order mark is removed) when the bytes are
// valid UTF-8, and Windows-1252 otherwise.
std::string decodeText(std::string_view bytes, TextEncoding encoding);

// Converts UTF-8 to the given encoding. Characters that Windows-1252 cannot show become '?'.
std::string encodeText(std::string_view utf8, TextEncoding encoding);

// Splits CSV text into records (RFC 4180). Quoted fields may contain separators and line breaks,
// and a doubled text delimiter stands for one. CRLF and LF both end a record. Returns CorruptFile
// for an unterminated quoted field.
Result<std::vector<CsvRecord>> parseCsv(std::string_view text, const CsvOptions& options);

// Joins records into CSV text, quoting fields that need it. Each record ends with a line feed.
std::string formatCsv(const std::vector<CsvRecord>& records, const CsvOptions& options);

}  // namespace tableur::io
