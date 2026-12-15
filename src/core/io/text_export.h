// Text exports of a sheet's shown values: Markdown and HTML (FR-U02). Both take the same grid of display text.
#pragma once

#include <string>
#include <vector>

namespace tableur::io {

// Row-major grid of display text. Rows may be shorter than the widest row; missing cells are empty.
using TextGrid = std::vector<std::vector<std::string>>;

// A Markdown pipe table. The first row is the header. A grid with no rows gives an empty string.
std::string formatMarkdown(const TextGrid& grid);

// A complete HTML document holding one table. Text is escaped, so cell content cannot add markup.
std::string formatHtml(const TextGrid& grid, const std::string& title);

}  // namespace tableur::io
