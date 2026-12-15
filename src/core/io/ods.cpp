#include "ods.h"

#include <fcntl.h>
#include <pugixml.hpp>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

#include "../cell_input.h"
#include "../date.h"
#include "../display.h"
#include "../formula/parser.h"
#include "zip_package.h"

namespace tableur::io {
namespace {

constexpr const char* kMimeType = "application/vnd.oasis.opendocument.spreadsheet";
constexpr const char* kOdfVersion = "1.3";
constexpr const char* kOffice = "urn:oasis:names:tc:opendocument:xmlns:office:1.0";
constexpr const char* kTable = "urn:oasis:names:tc:opendocument:xmlns:table:1.0";
constexpr const char* kText = "urn:oasis:names:tc:opendocument:xmlns:text:1.0";
constexpr const char* kStyle = "urn:oasis:names:tc:opendocument:xmlns:style:1.0";
constexpr const char* kFo = "urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0";
constexpr const char* kManifest = "urn:oasis:names:tc:opendocument:xmlns:manifest:1.0";
constexpr const char* kMeta = "urn:oasis:names:tc:opendocument:xmlns:meta:1.0";
constexpr const char* kOf = "urn:oasis:names:tc:opendocument:xmlns:of:1.2";

EngineError corrupt(const char* message) {
    return EngineError{EngineError::Code::CorruptFile, message};
}

// Writes an XML document with its declaration.
std::string serialize(const pugi::xml_document& document) {
    std::ostringstream out;
    document.save(out, "", pugi::format_default | pugi::format_no_declaration);
    return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n" + out.str();
}

std::string formatDouble(double value) {
    char buffer[64];
    // 17 significant digits round-trip any double.
    std::snprintf(buffer, sizeof buffer, "%.17g", value);
    return buffer;
}

// ---- Writing ----------------------------------------------------------------------------------

void writeEmptyCells(pugi::xml_node row, std::uint32_t count) {
    pugi::xml_node cell = row.append_child("table:table-cell");
    if (count > 1) {
        cell.append_attribute("table:number-columns-repeated") = std::to_string(count).c_str();
    }
}

void writeCell(pugi::xml_node row, const CellRecord& record) {
    pugi::xml_node cell = row.append_child("table:table-cell");
    if (record.formula) {
        cell.append_attribute("table:formula") =
            ("of:=" + formula::printFormula(*record.formula, formula::Syntax::OpenFormula)).c_str();
    }

    std::string text = displayText(record.value);
    switch (record.value.kind()) {
        case CellKind::Number:
            cell.append_attribute("office:value-type") = "float";
            cell.append_attribute("office:value") = formatDouble(*record.value.asNumber()).c_str();
            break;
        case CellKind::Boolean:
            cell.append_attribute("office:value-type") = "boolean";
            cell.append_attribute("office:boolean-value") = *record.value.asBoolean() ? "true" : "false";
            break;
        case CellKind::Text:
        case CellKind::Error:
        case CellKind::Empty:
            // Error results are stored as text, as LibreOffice does.
            cell.append_attribute("office:value-type") = "string";
            break;
    }
    if (!text.empty() || record.value.kind() == CellKind::Text) {
        cell.append_child("text:p").append_child(pugi::node_pcdata).set_value(text.c_str());
    } else {
        cell.append_child("text:p");
    }
}

// Writes rows and cells, compressing runs of empty rows and columns with the repeat attributes.
void writeSheetContent(pugi::xml_node table, const std::vector<CellRecord>& cells) {
    std::uint32_t nextRow = 0;
    std::size_t i = 0;
    while (i < cells.size()) {
        const std::uint32_t row = cells[i].at.row;
        if (row > nextRow) {
            pugi::xml_node gap = table.append_child("table:table-row");
            gap.append_attribute("table:number-rows-repeated") = std::to_string(row - nextRow).c_str();
            gap.append_child("table:table-cell");
        }
        pugi::xml_node rowNode = table.append_child("table:table-row");
        std::uint32_t nextColumn = 0;
        while (i < cells.size() && cells[i].at.row == row) {
            const std::uint32_t column = cells[i].at.column;
            if (column > nextColumn) writeEmptyCells(rowNode, column - nextColumn);
            writeCell(rowNode, cells[i]);
            nextColumn = column + 1;
            ++i;
        }
        nextRow = row + 1;
    }
}

std::string contentXml(const DocumentRecord& document) {
    pugi::xml_document xml;
    pugi::xml_node root = xml.append_child("office:document-content");
    root.append_attribute("xmlns:office") = kOffice;
    root.append_attribute("xmlns:table") = kTable;
    root.append_attribute("xmlns:text") = kText;
    root.append_attribute("xmlns:style") = kStyle;
    root.append_attribute("xmlns:fo") = kFo;
    root.append_attribute("xmlns:of") = kOf;
    root.append_attribute("office:version") = kOdfVersion;
    root.append_child("office:automatic-styles");

    pugi::xml_node spreadsheet = root.append_child("office:body").append_child("office:spreadsheet");
    for (const SheetRecord& sheet : document.sheets) {
        pugi::xml_node table = spreadsheet.append_child("table:table");
        table.append_attribute("table:name") = sheet.name.c_str();
        writeSheetContent(table, sheet.cells);
    }
    return serialize(xml);
}

std::string stylesXml() {
    pugi::xml_document xml;
    pugi::xml_node root = xml.append_child("office:document-styles");
    root.append_attribute("xmlns:office") = kOffice;
    root.append_attribute("xmlns:style") = kStyle;
    root.append_attribute("xmlns:fo") = kFo;
    root.append_attribute("office:version") = kOdfVersion;
    root.append_child("office:styles");
    root.append_child("office:automatic-styles");
    root.append_child("office:master-styles");
    return serialize(xml);
}

std::string metaXml() {
    pugi::xml_document xml;
    pugi::xml_node root = xml.append_child("office:document-meta");
    root.append_attribute("xmlns:office") = kOffice;
    root.append_attribute("xmlns:meta") = kMeta;
    root.append_attribute("office:version") = kOdfVersion;
    root.append_child("office:meta").append_child("meta:generator").append_child(pugi::node_pcdata)
        .set_value("Tableur");
    return serialize(xml);
}

std::string manifestXml(const std::vector<std::pair<std::string, std::string>>& files) {
    pugi::xml_document xml;
    pugi::xml_node root = xml.append_child("manifest:manifest");
    root.append_attribute("xmlns:manifest") = kManifest;
    root.append_attribute("manifest:version") = kOdfVersion;
    pugi::xml_node rootEntry = root.append_child("manifest:file-entry");
    rootEntry.append_attribute("manifest:full-path") = "/";
    rootEntry.append_attribute("manifest:version") = kOdfVersion;
    rootEntry.append_attribute("manifest:media-type") = kMimeType;
    for (const auto& [path, mediaType] : files) {
        pugi::xml_node entry = root.append_child("manifest:file-entry");
        entry.append_attribute("manifest:full-path") = path.c_str();
        entry.append_attribute("manifest:media-type") = mediaType.c_str();
    }
    return serialize(xml);
}

// Writes the file to a temporary name next to the target, syncs it, then renames it into place.
Result<void> replaceFileAtomically(const std::filesystem::path& file, const std::vector<ZipEntry>& entries) {
    static std::atomic<unsigned> counter{0};
    const std::filesystem::path folder = file.has_parent_path() ? file.parent_path() : std::filesystem::path(".");
    const std::filesystem::path temporary =
        folder / ("." + file.filename().string() + ".tmp-" + std::to_string(::getpid()) + "-" +
                  std::to_string(counter++));

    if (auto written = writeZip(temporary, entries); !written) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return written.error();
    }

    // Make sure the bytes are on disk before the rename, so a crash cannot leave a short file.
    const int fd = ::open(temporary.c_str(), O_RDONLY);
    if (fd < 0 || ::fsync(fd) != 0) {
        if (fd >= 0) ::close(fd);
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return EngineError{EngineError::Code::IoFailed, "cannot sync the file to disk"};
    }
    ::close(fd);

    std::error_code ec;
    std::filesystem::rename(temporary, file, ec);
    if (ec) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return EngineError{EngineError::Code::IoFailed, "cannot replace the file"};
    }
    return {};
}

}  // namespace

Result<void> writeOds(const std::filesystem::path& file, const DocumentRecord& document) {
    std::vector<ZipEntry> entries;
    entries.push_back(ZipEntry{"mimetype", kMimeType, true});
    entries.push_back(ZipEntry{"content.xml", contentXml(document), false});
    entries.push_back(ZipEntry{"styles.xml", stylesXml(), false});
    entries.push_back(ZipEntry{"meta.xml", metaXml(), false});

    std::vector<std::pair<std::string, std::string>> manifestFiles = {
        {"content.xml", "text/xml"}, {"styles.xml", "text/xml"}, {"meta.xml", "text/xml"}};
    for (const auto& [path, part] : document.preserved) {
        entries.push_back(ZipEntry{path, part.bytes, false});
        manifestFiles.emplace_back(path, part.mediaType);
    }
    entries.push_back(ZipEntry{"META-INF/manifest.xml", manifestXml(manifestFiles), false});

    return replaceFileAtomically(file, entries);
}

// ---- Reading ----------------------------------------------------------------------------------

namespace {

// Parses "major.minor" and reports whether it is newer than the version Tableur writes.
bool isNewerThanSupported(const std::string& version) {
    const auto dot = version.find('.');
    if (dot == std::string::npos) return false;
    const long major = std::strtol(version.c_str(), nullptr, 10);
    const long minor = std::strtol(version.c_str() + dot + 1, nullptr, 10);
    return major > 1 || (major == 1 && minor > 3);
}

// Text of a paragraph or cell, with spaces, tabs and line breaks as ODF writes them.
void collectText(pugi::xml_node node, std::string& out) {
    for (pugi::xml_node child : node.children()) {
        if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata) {
            out += child.value();
        } else if (std::string(child.name()) == "text:s") {
            const std::string count = child.attribute("text:c").value();
            out.append(count.empty() ? 1 : static_cast<std::size_t>(std::strtoul(count.c_str(), nullptr, 10)), ' ');
        } else if (std::string(child.name()) == "text:tab") {
            out += '\t';
        } else if (std::string(child.name()) == "text:line-break") {
            out += '\n';
        } else {
            collectText(child, out);
        }
    }
}

std::string cellText(pugi::xml_node cell) {
    if (const char* stringValue = cell.attribute("office:string-value").value(); *stringValue) {
        return stringValue;
    }
    std::string text;
    bool first = true;
    for (pugi::xml_node paragraph : cell.children("text:p")) {
        if (!first) text += '\n';
        first = false;
        collectText(paragraph, text);
    }
    return text;
}

// Serial number for an ODF date or time value such as "2026-12-15" or "PT12H30M00S".
std::optional<double> dateValue(const std::string& text) {
    long year = 0;
    unsigned month = 0;
    unsigned day = 0;
    double serial = 0.0;
    if (std::sscanf(text.c_str(), "%ld-%u-%u", &year, &month, &day) == 3) {
        serial = dates::serialFromDate(year, month, day);
        const auto t = text.find('T');
        if (t != std::string::npos) {
            unsigned hour = 0, minute = 0;
            double second = 0.0;
            if (std::sscanf(text.c_str() + t + 1, "%u:%u:%lf", &hour, &minute, &second) == 3) {
                serial += (hour * 3600.0 + minute * 60.0 + second) / 86400.0;
            }
        }
        return serial;
    }
    unsigned hour = 0, minute = 0;
    double second = 0.0;
    if (text.rfind("PT", 0) == 0 && std::sscanf(text.c_str(), "PT%uH%uM%lfS", &hour, &minute, &second) == 3) {
        return (hour * 3600.0 + minute * 60.0 + second) / 86400.0;
    }
    return std::nullopt;
}

// Reads one cell. Formula cells keep only the formula; their value is recalculated on open.
Result<std::optional<CellRecord>> readCell(pugi::xml_node cell, CellAddress at) {
    CellRecord record;
    record.at = at;

    if (const char* formulaText = cell.attribute("table:formula").value(); *formulaText) {
        std::string body = formulaText;
        if (body.rfind("of:", 0) == 0) body.erase(0, 3);
        if (!body.empty() && body.front() == '=') body.erase(0, 1);
        auto parsed = formula::parseFormula(body, formula::Syntax::OpenFormula);
        if (!parsed) return corrupt("a formula in the file cannot be read");
        record.formula = std::move(parsed).value();
        return std::optional<CellRecord>(std::move(record));
    }

    const std::string type = cell.attribute("office:value-type").value();
    if (type == "float" || type == "percentage" || type == "currency") {
        record.value = CellValue::number(std::strtod(cell.attribute("office:value").value(), nullptr));
    } else if (type == "date" || type == "time") {
        const auto serial = dateValue(
            type == "date" ? cell.attribute("office:date-value").value() : cell.attribute("office:time-value").value());
        if (!serial) return corrupt("a date in the file cannot be read");
        record.value = CellValue::number(*serial);
    } else if (type == "boolean") {
        record.value = CellValue::boolean(std::string(cell.attribute("office:boolean-value").value()) == "true");
    } else if (type == "string") {
        record.value = CellValue::text(cellText(cell));
    } else {
        return std::optional<CellRecord>{};  // empty cell
    }
    return std::optional<CellRecord>(std::move(record));
}

// Reads the rows under `parent` in order, expanding the repeat attributes. `row` counts the rows
// read so far, across nested row groups.
Result<void> readRows(pugi::xml_node parent, SheetRecord& sheet, std::uint32_t& row) {
    const auto readRow = [&](pugi::xml_node rowNode) -> Result<void> {
        const std::string repeatText = rowNode.attribute("table:number-rows-repeated").value();
        const std::uint32_t repeat = repeatText.empty() ? 1 : static_cast<std::uint32_t>(std::strtoul(repeatText.c_str(), nullptr, 10));
        std::vector<CellRecord> rowCells;
        std::uint32_t column = 0;
        for (pugi::xml_node cell : rowNode.children()) {
            const std::string name = cell.name();
            if (name != "table:table-cell" && name != "table:covered-table-cell") continue;
            const std::string repeatColumns = cell.attribute("table:number-columns-repeated").value();
            const std::uint32_t columns = repeatColumns.empty() ? 1 : static_cast<std::uint32_t>(std::strtoul(repeatColumns.c_str(), nullptr, 10));
            if (static_cast<std::uint64_t>(column) + columns > kMaxColumns) return corrupt("a row is wider than the sheet");
            auto read = readCell(cell, CellAddress{0, 0});
            if (!read) return read.error();
            if (read.value()) {
                for (std::uint32_t c = 0; c < columns; ++c) {
                    CellRecord copy = *read.value();
                    copy.at = CellAddress{0, static_cast<std::uint16_t>(column + c)};
                    rowCells.push_back(std::move(copy));
                }
            }
            column += columns;
        }
        if (repeat > 0 && static_cast<std::uint64_t>(row) + repeat > kMaxRows) {
            return corrupt("the sheet has more rows than the limit");
        }
        for (std::uint32_t r = 0; r < repeat; ++r) {
            for (const CellRecord& cell : rowCells) {
                CellRecord copy = cell;
                copy.at.row = row + r;
                sheet.cells.push_back(std::move(copy));
            }
        }
        row += repeat;
        return {};
    };

    for (pugi::xml_node node : parent.children()) {
        const std::string name = node.name();
        if (name == "table:table-row") {
            if (auto ok = readRow(node); !ok) return ok.error();
        } else if (name == "table:table-header-rows" || name == "table:table-row-group" || name == "table:table-rows") {
            if (auto ok = readRows(node, sheet, row); !ok) return ok.error();
        }
    }
    return {};
}

}  // namespace

Result<DocumentRecord> readOds(const std::filesystem::path& file) {
    auto packageResult = readZip(file);
    if (!packageResult) return packageResult.error();
    const std::vector<ZipEntry> package = std::move(packageResult).value();

    const auto find = [&](const std::string& name) -> const ZipEntry* {
        for (const ZipEntry& entry : package) {
            if (entry.name == name) return &entry;
        }
        return nullptr;
    };

    const ZipEntry* mimetype = find("mimetype");
    if (!mimetype || mimetype->data != kMimeType) return corrupt("the file is not an OpenDocument spreadsheet");
    const ZipEntry* contentEntry = find("content.xml");
    if (!contentEntry) return corrupt("the file has no content");

    pugi::xml_document content;
    if (!content.load_buffer(contentEntry->data.data(), contentEntry->data.size())) {
        return corrupt("the content of the file is damaged");
    }
    pugi::xml_node root = content.child("office:document-content");
    if (!root) return corrupt("the content of the file is damaged");
    if (isNewerThanSupported(root.attribute("office:version").value())) {
        return EngineError{EngineError::Code::UnsupportedVersion, "the file was written with a newer ODF version"};
    }

    DocumentRecord document;
    for (pugi::xml_node table : root.child("office:body").child("office:spreadsheet").children("table:table")) {
        SheetRecord sheet;
        sheet.name = table.attribute("table:name").value();
        std::uint32_t row = 0;
        if (auto ok = readRows(table, sheet, row); !ok) return ok.error();
        std::sort(sheet.cells.begin(), sheet.cells.end(), [](const CellRecord& a, const CellRecord& b) {
            return a.at.row != b.at.row ? a.at.row < b.at.row : a.at.column < b.at.column;
        });
        document.sheets.push_back(std::move(sheet));
    }

    // Parts Tableur does not understand are kept (ADR-0011). Their media types come from the manifest.
    std::map<std::string, std::string> mediaTypes;
    if (const ZipEntry* manifest = find("META-INF/manifest.xml")) {
        pugi::xml_document manifestXml;
        if (manifestXml.load_buffer(manifest->data.data(), manifest->data.size())) {
            for (pugi::xml_node entry : manifestXml.child("manifest:manifest").children("manifest:file-entry")) {
                mediaTypes[entry.attribute("manifest:full-path").value()] = entry.attribute("manifest:media-type").value();
            }
        }
    }
    static const char* const kKnown[] = {"mimetype", "content.xml", "styles.xml", "meta.xml", "META-INF/manifest.xml"};
    for (const ZipEntry& entry : package) {
        const bool known = std::any_of(std::begin(kKnown), std::end(kKnown), [&](const char* k) { return entry.name == k; });
        if (known) continue;
        const auto media = mediaTypes.find(entry.name);
        document.preserved[entry.name] = PreservedPart{media == mediaTypes.end() ? "application/octet-stream" : media->second,
                                                       entry.data};
    }
    return document;
}

}  // namespace tableur::io
