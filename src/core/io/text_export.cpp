#include "text_export.h"

#include <algorithm>

namespace tableur::io {
namespace {

// Pads a short row so every row has the same number of cells.
std::size_t widest(const TextGrid& grid) {
    std::size_t columns = 0;
    for (const auto& row : grid) columns = std::max(columns, row.size());
    return columns;
}

// Markdown table cells hold one line, and a pipe would end the cell, so both are replaced.
std::string markdownCell(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '|') {
            out += "\\|";
        } else if (c == '\n' || c == '\r') {
            out += ' ';
        } else {
            out += c;
        }
    }
    return out;
}

std::string htmlEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c;
        }
    }
    return out;
}

}  // namespace

std::string formatMarkdown(const TextGrid& grid) {
    const std::size_t columns = widest(grid);
    if (grid.empty() || columns == 0) return "";
    std::string out;
    const auto writeRow = [&](const std::vector<std::string>& row) {
        out += '|';
        for (std::size_t c = 0; c < columns; ++c) {
            out += ' ';
            out += c < row.size() ? markdownCell(row[c]) : std::string();
            out += " |";
        }
        out += '\n';
    };
    writeRow(grid.front());
    out += '|';
    for (std::size_t c = 0; c < columns; ++c) out += " --- |";
    out += '\n';
    for (std::size_t r = 1; r < grid.size(); ++r) writeRow(grid[r]);
    return out;
}

std::string formatHtml(const TextGrid& grid, const std::string& title) {
    const std::size_t columns = widest(grid);
    std::string out = "<!DOCTYPE html>\n<html>\n<head>\n<meta charset=\"utf-8\">\n<title>" + htmlEscape(title) +
                      "</title>\n</head>\n<body>\n<table>\n";
    for (const auto& row : grid) {
        out += "<tr>";
        for (std::size_t c = 0; c < columns; ++c) {
            out += "<td>";
            if (c < row.size()) out += htmlEscape(row[c]);
            out += "</td>";
        }
        out += "</tr>\n";
    }
    out += "</table>\n</body>\n</html>\n";
    return out;
}

}  // namespace tableur::io
