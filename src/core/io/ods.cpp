#include "ods.h"

#include <pugixml.hpp>

#include <algorithm>
#include <fstream>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <utility>

#include "../cell_input.h"
#include "../date.h"
#include "../display.h"
#include "../formula/parser.h"
#include "atomic_file.h"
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
constexpr const char* kNumber = "urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0";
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

std::string hexColour(std::uint32_t rgb) {
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, "#%06x", rgb);
    return buffer;
}

// ---- Writing ----------------------------------------------------------------------------------

void writeEmptyCells(pugi::xml_node row, std::uint32_t count) {
    pugi::xml_node cell = row.append_child("table:table-cell");
    if (count > 1) {
        cell.append_attribute("table:number-columns-repeated") = std::to_string(count).c_str();
    }
}

// Style names are derived from the style index, which is unique within the file.
std::string cellStyleName(std::uint32_t index) { return "ce" + std::to_string(index); }
std::string dataStyleName(std::uint32_t index) { return "N" + std::to_string(index); }

void writeCell(pugi::xml_node row, const CellRecord& record) {
    pugi::xml_node cell = row.append_child("table:table-cell");
    if (record.styleIndex != 0) {
        cell.append_attribute("table:style-name") = cellStyleName(record.styleIndex).c_str();
    }
    if (record.formula) {
        cell.append_attribute("table:formula") =
            ("of:=" + formula::printFormula(*record.formula, formula::Syntax::OpenFormula)).c_str();
    }

    switch (record.value.kind()) {
        case CellKind::Empty:
            return;  // a styled cell with no content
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
            // Error results are stored as text, as LibreOffice does.
            cell.append_attribute("office:value-type") = "string";
            break;
    }
    // Numbers, booleans and errors are shown from their values, so the text is kept for readers that
    // do not recalculate.
    cell.append_child("text:p").append_child(pugi::node_pcdata).set_value(displayText(record.value).c_str());
}

// Writes the columns that have a width or are hidden. Runs of default columns are compressed with the repeat
// attribute. Hidden columns use table:visibility="collapse" (ODF 1.2).
void writeSheetColumns(pugi::xml_node table, const SheetRecord& sheet) {
    std::set<std::uint32_t> indexes;
    for (const auto& [column, width] : sheet.columnWidths) indexes.insert(column);
    for (std::uint16_t column : sheet.hiddenColumns) indexes.insert(column);
    std::uint32_t nextColumn = 0;
    for (std::uint32_t column : indexes) {
        if (column > nextColumn) {
            table.append_child("table:table-column").append_attribute("table:number-columns-repeated") =
                std::to_string(column - nextColumn).c_str();
        }
        pugi::xml_node node = table.append_child("table:table-column");
        if (const auto width = sheet.columnWidths.find(static_cast<std::uint16_t>(column)); width != sheet.columnWidths.end()) {
            node.append_attribute("table:style-name") = ("cw" + std::to_string(width->second)).c_str();
        }
        if (sheet.hiddenColumns.count(static_cast<std::uint16_t>(column)) != 0) {
            node.append_attribute("table:visibility") = "collapse";
        }
        nextColumn = column + 1;
    }
}

// Writes the rows that have cells, a height or are hidden, with the empty rows between them compressed.
void writeSheetContent(pugi::xml_node table, const SheetRecord& sheet) {
    const std::vector<CellRecord>& cells = sheet.cells;
    std::set<std::uint32_t> rows;
    for (const CellRecord& cell : cells) rows.insert(cell.at.row);
    for (const auto& [row, height] : sheet.rowHeights) rows.insert(row);
    for (std::uint32_t row : sheet.hiddenRows) rows.insert(row);

    std::uint32_t nextRow = 0;
    std::size_t i = 0;
    for (std::uint32_t row : rows) {
        if (row > nextRow) {
            pugi::xml_node gap = table.append_child("table:table-row");
            gap.append_attribute("table:number-rows-repeated") = std::to_string(row - nextRow).c_str();
            gap.append_child("table:table-cell");
        }
        pugi::xml_node rowNode = table.append_child("table:table-row");
        if (const auto height = sheet.rowHeights.find(row); height != sheet.rowHeights.end()) {
            rowNode.append_attribute("table:style-name") = ("rh" + std::to_string(height->second)).c_str();
        }
        if (sheet.hiddenRows.count(row) != 0) rowNode.append_attribute("table:visibility") = "collapse";

        std::uint32_t nextColumn = 0;
        while (i < cells.size() && cells[i].at.row == row) {
            const std::uint32_t column = cells[i].at.column;
            if (column > nextColumn) writeEmptyCells(rowNode, column - nextColumn);
            writeCell(rowNode, cells[i]);
            nextColumn = column + 1;
            ++i;
        }
        if (rowNode.first_child() == nullptr) rowNode.append_child("table:table-cell");
        nextRow = row + 1;
    }
}

void writeDataStyle(pugi::xml_node automatic, const NumberFormat& format, std::uint32_t index) {
    if (format.kind == NumberFormatKind::General) return;
    if (format.kind == NumberFormatKind::Date) {
        pugi::xml_node style = automatic.append_child("number:date-style");
        style.append_attribute("style:name") = dataStyleName(index).c_str();
        style.append_child("number:year").append_attribute("number:style") = "long";
        style.append_child("number:text").append_child(pugi::node_pcdata).set_value("-");
        style.append_child("number:month").append_attribute("number:style") = "long";
        style.append_child("number:text").append_child(pugi::node_pcdata).set_value("-");
        style.append_child("number:day").append_attribute("number:style") = "long";
        return;
    }
    const std::string decimals = std::to_string(format.decimals);
    if (format.kind == NumberFormatKind::Fixed) {
        pugi::xml_node style = automatic.append_child("number:number-style");
        style.append_attribute("style:name") = dataStyleName(index).c_str();
        pugi::xml_node number = style.append_child("number:number");
        number.append_attribute("number:decimal-places") = decimals.c_str();
        number.append_attribute("number:min-decimal-places") = decimals.c_str();
        if (format.grouping) number.append_attribute("number:grouping") = "true";
    } else {
        pugi::xml_node style = automatic.append_child("number:percentage-style");
        style.append_attribute("style:name") = dataStyleName(index).c_str();
        pugi::xml_node number = style.append_child("number:number");
        number.append_attribute("number:decimal-places") = decimals.c_str();
        number.append_attribute("number:min-decimal-places") = decimals.c_str();
        style.append_child("number:text").append_child(pugi::node_pcdata).set_value("%");
    }
}

// One automatic style per used style index, with its properties and number format.
// Sizes are stored in pixels at 96 per inch. ODF writes lengths with a unit, so they are converted.
std::string inchesText(std::uint32_t pixels) {
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%.4fin", static_cast<double>(pixels) / 96.0);
    return buffer;
}

std::optional<std::uint32_t> pixelsFromLength(const std::string& text) {
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    if (end == text.c_str() || value < 0) return std::nullopt;
    const std::string unit(end);
    double pixels = 0;
    if (unit == "in") {
        pixels = value * 96.0;
    } else if (unit == "cm") {
        pixels = value / 2.54 * 96.0;
    } else if (unit == "mm") {
        pixels = value / 25.4 * 96.0;
    } else if (unit == "pt") {
        pixels = value / 72.0 * 96.0;
    } else {
        return std::nullopt;
    }
    return static_cast<std::uint32_t>(std::lround(pixels));
}

void writeAutomaticStyles(pugi::xml_node automatic, const DocumentRecord& document) {
    std::set<std::uint32_t> used;
    for (const SheetRecord& sheet : document.sheets) {
        for (const CellRecord& cell : sheet.cells) {
            if (cell.styleIndex != 0 && cell.styleIndex < document.styles.size()) used.insert(cell.styleIndex);
        }
    }

    std::set<std::uint32_t> widths;
    std::set<std::uint32_t> heights;
    for (const SheetRecord& sheet : document.sheets) {
        for (const auto& [column, width] : sheet.columnWidths) widths.insert(width);
        for (const auto& [row, height] : sheet.rowHeights) heights.insert(height);
    }
    for (std::uint32_t width : widths) {
        pugi::xml_node node = automatic.append_child("style:style");
        node.append_attribute("style:name") = ("cw" + std::to_string(width)).c_str();
        node.append_attribute("style:family") = "table-column";
        node.append_child("style:table-column-properties").append_attribute("style:column-width") = inchesText(width).c_str();
    }
    for (std::uint32_t height : heights) {
        pugi::xml_node node = automatic.append_child("style:style");
        node.append_attribute("style:name") = ("rh" + std::to_string(height)).c_str();
        node.append_attribute("style:family") = "table-row";
        pugi::xml_node properties = node.append_child("style:table-row-properties");
        properties.append_attribute("style:row-height") = inchesText(height).c_str();
        properties.append_attribute("style:use-optimal-row-height") = "false";
    }

    for (std::uint32_t index : used) {
        const CellStyle& style = document.styles[index];
        if (style.number.kind != NumberFormatKind::General) writeDataStyle(automatic, style.number, index);

        pugi::xml_node node = automatic.append_child("style:style");
        node.append_attribute("style:name") = cellStyleName(index).c_str();
        node.append_attribute("style:family") = "table-cell";
        if (style.number.kind != NumberFormatKind::General) {
            node.append_attribute("style:data-style-name") = dataStyleName(index).c_str();
        }
        const Borders& borders = style.borders;
        if (style.fillColor || style.wrap || borders != Borders{}) {
            pugi::xml_node cell = node.append_child("style:table-cell-properties");
            if (style.fillColor) cell.append_attribute("fo:background-color") = hexColour(*style.fillColor).c_str();
            if (style.wrap) cell.append_attribute("fo:wrap-option") = "wrap";
            const char* line = "0.75pt solid #000000";
            if (borders.top) cell.append_attribute("fo:border-top") = line;
            if (borders.bottom) cell.append_attribute("fo:border-bottom") = line;
            if (borders.left) cell.append_attribute("fo:border-left") = line;
            if (borders.right) cell.append_attribute("fo:border-right") = line;
        }
        if (style.bold || style.italic || style.underline || style.strikethrough || style.textColor != 0 ||
            !style.fontFamily.empty() || style.fontSize != 0) {
            pugi::xml_node text = node.append_child("style:text-properties");
            if (!style.fontFamily.empty()) text.append_attribute("style:font-name") = style.fontFamily.c_str();
            if (style.fontSize != 0) text.append_attribute("fo:font-size") = (std::to_string(style.fontSize) + "pt").c_str();
            if (style.bold) text.append_attribute("fo:font-weight") = "bold";
            if (style.italic) text.append_attribute("fo:font-style") = "italic";
            if (style.underline) text.append_attribute("style:text-underline-style") = "solid";
            if (style.strikethrough) text.append_attribute("style:text-line-through-style") = "solid";
            if (style.textColor != 0) text.append_attribute("fo:color") = hexColour(style.textColor).c_str();
        }
        if (style.vertical != VerticalAlign::Middle) {
            pugi::xml_node cell = node.child("style:table-cell-properties");
            if (!cell) cell = node.append_child("style:table-cell-properties");
            cell.append_attribute("style:vertical-align") = style.vertical == VerticalAlign::Top ? "top" : "bottom";
        }
        if (style.align != HorizontalAlign::General) {
            const char* value = style.align == HorizontalAlign::Left     ? "start"
                                : style.align == HorizontalAlign::Center ? "center"
                                                                         : "end";
            node.append_child("style:paragraph-properties").append_attribute("fo:text-align") = value;
        }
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
    root.append_attribute("xmlns:number") = kNumber;
    root.append_attribute("xmlns:of") = kOf;
    root.append_attribute("office:version") = kOdfVersion;
    writeAutomaticStyles(root.append_child("office:automatic-styles"), document);

    pugi::xml_node spreadsheet = root.append_child("office:body").append_child("office:spreadsheet");
    for (const SheetRecord& sheet : document.sheets) {
        pugi::xml_node table = spreadsheet.append_child("table:table");
        table.append_attribute("table:name") = sheet.name.c_str();
        if (sheet.hidden) table.append_attribute("table:display") = "false";
        writeSheetColumns(table, sheet);
        writeSheetContent(table, sheet);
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

// Dublin Core elements carry the title, author and description.
constexpr const char* kDc = "http://purl.org/dc/elements/1.1/";

std::string metaXml(const DocumentProperties& properties) {
    pugi::xml_document xml;
    pugi::xml_node root = xml.append_child("office:document-meta");
    root.append_attribute("xmlns:office") = kOffice;
    root.append_attribute("xmlns:meta") = kMeta;
    root.append_attribute("xmlns:dc") = kDc;
    root.append_attribute("office:version") = kOdfVersion;
    pugi::xml_node meta = root.append_child("office:meta");
    meta.append_child("meta:generator").append_child(pugi::node_pcdata).set_value("Tableur");
    const auto element = [&](const char* name, const std::string& value) {
        if (value.empty()) return;
        meta.append_child(name).append_child(pugi::node_pcdata).set_value(value.c_str());
    };
    element("dc:title", properties.title);
    element("dc:description", properties.description);
    element("dc:creator", properties.author);
    return serialize(xml);
}

// The properties in a meta.xml; a damaged or missing meta part gives empty properties.
DocumentProperties readMetaXml(const std::string& data) {
    DocumentProperties properties;
    pugi::xml_document xml;
    if (!xml.load_buffer(data.data(), data.size())) return properties;
    const pugi::xml_node meta = xml.child("office:document-meta").child("office:meta");
    properties.title = meta.child_value("dc:title");
    properties.description = meta.child_value("dc:description");
    properties.author = meta.child_value("dc:creator");
    return properties;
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

}  // namespace

Result<void> writeOds(const std::filesystem::path& file, const DocumentRecord& document) {
    std::vector<ZipEntry> entries;
    entries.push_back(ZipEntry{"mimetype", kMimeType, true});
    entries.push_back(ZipEntry{"content.xml", contentXml(document), false});
    entries.push_back(ZipEntry{"styles.xml", stylesXml(), false});
    entries.push_back(ZipEntry{"meta.xml", metaXml(document.properties), false});

    std::vector<std::pair<std::string, std::string>> manifestFiles = {
        {"content.xml", "text/xml"}, {"styles.xml", "text/xml"}, {"meta.xml", "text/xml"}};
    for (const auto& [path, part] : document.preserved) {
        entries.push_back(ZipEntry{path, part.bytes, false});
        manifestFiles.emplace_back(path, part.mediaType);
    }
    entries.push_back(ZipEntry{"META-INF/manifest.xml", manifestXml(manifestFiles), false});

    return replaceFileAtomically(file, [&](const std::filesystem::path& temporary) {
        return writeZip(temporary, entries);
    });
}

// A flat ODS is one XML file holding what the package holds in separate parts (ODF 1.2, Part 3).
Result<void> writeFlatOds(const std::filesystem::path& file, const DocumentRecord& document) {
    pugi::xml_document content;
    content.load_string(contentXml(document).c_str());
    pugi::xml_document styles;
    styles.load_string(stylesXml().c_str());
    pugi::xml_document meta;
    meta.load_string(metaXml(document.properties).c_str());

    pugi::xml_document flat;
    pugi::xml_node declaration = flat.append_child(pugi::node_declaration);
    declaration.append_attribute("version") = "1.0";
    declaration.append_attribute("encoding") = "UTF-8";
    pugi::xml_node root = flat.append_child("office:document");
    // The namespace declarations of the content part are the ones the whole file needs.
    for (pugi::xml_attribute attribute : content.child("office:document-content").attributes()) {
        root.append_attribute(attribute.name()) = attribute.value();
    }
    root.append_attribute("office:version") = kOdfVersion;
    root.append_attribute("office:mimetype") = kMimeType;

    root.append_copy(meta.child("office:document-meta").child("office:meta"));
    root.append_copy(styles.child("office:document-styles").child("office:styles"));
    // Automatic styles of the styles part and the content part are merged under one element.
    pugi::xml_node automatic = root.append_child("office:automatic-styles");
    for (pugi::xml_node part : {styles.child("office:document-styles").child("office:automatic-styles"),
                                content.child("office:document-content").child("office:automatic-styles")}) {
        for (pugi::xml_node style : part.children()) automatic.append_copy(style);
    }
    root.append_copy(content.child("office:document-content").child("office:body"));

    return replaceFileAtomically(file, [&](const std::filesystem::path& temporary) -> Result<void> {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) return EngineError{EngineError::Code::IoFailed, "cannot write the file"};
        flat.save(out, "  ", pugi::format_default, pugi::encoding_utf8);
        out.close();
        if (!out) return EngineError{EngineError::Code::IoFailed, "cannot write the file"};
        return {};
    });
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
        const std::string name = child.name();
        if (child.type() == pugi::node_pcdata || child.type() == pugi::node_cdata) {
            out += child.value();
        } else if (name == "text:s") {
            const std::string count = child.attribute("text:c").value();
            out.append(count.empty() ? 1 : static_cast<std::size_t>(std::strtoul(count.c_str(), nullptr, 10)), ' ');
        } else if (name == "text:tab") {
            out += '\t';
        } else if (name == "text:line-break") {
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

// Serial number for an ODF date or time value such as "2026-12-15", "2026-12-15T12:30:00" or "PT12H30M00S".
std::optional<double> dateValue(const std::string& text) {
    long year = 0;
    unsigned month = 0;
    unsigned day = 0;
    if (std::sscanf(text.c_str(), "%ld-%u-%u", &year, &month, &day) == 3) {
        double serial = dates::serialFromDate(year, month, day);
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

std::optional<std::uint32_t> parseHexColour(const char* text) {
    if (text[0] != '#' || std::char_traits<char>::length(text) != 7) return std::nullopt;
    char* end = nullptr;
    const unsigned long value = std::strtoul(text + 1, &end, 16);
    if (*end != '\0') return std::nullopt;
    return static_cast<std::uint32_t>(value);
}

// The styles of a file's automatic styles section, resolved by name into the document's style list.
class StyleTable {
public:
    StyleTable(pugi::xml_node automatic, std::vector<CellStyle>& styles) : styles_(styles) {
        // Number formats first, because cell styles refer to them.
        for (pugi::xml_node node : automatic.children()) {
            const std::string name = node.name();
            const std::string styleName = node.attribute("style:name").value();
            if (name == "number:number-style" || name == "number:percentage-style") {
                dataStyles_[styleName] = readNumberFormat(node, name == "number:percentage-style");
            } else if (name == "number:date-style") {
                dataStyles_[styleName] = NumberFormat{NumberFormatKind::Date, 0, false};
            }
        }
        for (pugi::xml_node node : automatic.children("style:style")) {
            const std::string family = node.attribute("style:family").value();
            const std::string styleName = node.attribute("style:name").value();
            if (family == "table-cell") {
                cellStyles_[styleName] = readCellStyle(node);
            } else if (family == "table-column") {
                if (const auto width = pixelsFromLength(node.child("style:table-column-properties").attribute("style:column-width").value())) {
                    columnWidths_[styleName] = *width;
                }
            } else if (family == "table-row") {
                if (const auto height = pixelsFromLength(node.child("style:table-row-properties").attribute("style:row-height").value())) {
                    rowHeights_[styleName] = *height;
                }
            }
        }
    }

    std::optional<std::uint32_t> columnWidth(const char* name) const {
        const auto found = columnWidths_.find(name);
        return found == columnWidths_.end() ? std::nullopt : std::optional<std::uint32_t>(found->second);
    }

    std::optional<std::uint32_t> rowHeight(const char* name) const {
        const auto found = rowHeights_.find(name);
        return found == rowHeights_.end() ? std::nullopt : std::optional<std::uint32_t>(found->second);
    }

    // Index of the named style in the document's style list; 0 for the default or an unknown name.
    std::uint32_t indexOf(const char* name) {
        if (!*name) return 0;
        const auto found = cellStyles_.find(name);
        if (found == cellStyles_.end()) return 0;
        const CellStyle& style = found->second;
        if (style == CellStyle{}) return 0;
        for (std::size_t i = 1; i < styles_.size(); ++i) {
            if (styles_[i] == style) return static_cast<std::uint32_t>(i);
        }
        styles_.push_back(style);
        return static_cast<std::uint32_t>(styles_.size() - 1);
    }

private:
    static NumberFormat readNumberFormat(pugi::xml_node node, bool percent) {
        NumberFormat format;
        format.kind = percent ? NumberFormatKind::Percent : NumberFormatKind::Fixed;
        pugi::xml_node number = node.child("number:number");
        const long decimals = std::strtol(number.attribute("number:decimal-places").value(), nullptr, 10);
        format.decimals = static_cast<std::uint8_t>(std::clamp<long>(decimals, 0, 15));
        format.grouping = std::string(number.attribute("number:grouping").value()) == "true";
        return format;
    }

    CellStyle readCellStyle(pugi::xml_node node) const {
        CellStyle style;
        if (const auto dataStyle = dataStyles_.find(node.attribute("style:data-style-name").value());
            dataStyle != dataStyles_.end()) {
            style.number = dataStyle->second;
        }
        pugi::xml_node cell = node.child("style:table-cell-properties");
        if (const auto fill = parseHexColour(cell.attribute("fo:background-color").value())) style.fillColor = *fill;
        style.wrap = std::string(cell.attribute("fo:wrap-option").value()) == "wrap";
        // A border is any solid line; the width and colour are fixed (thin black) for now.
        const auto hasBorder = [&](const char* name) { return std::string(cell.attribute(name).value()).find("solid") != std::string::npos; };
        style.borders = Borders{hasBorder("fo:border-top"), hasBorder("fo:border-bottom"), hasBorder("fo:border-left"), hasBorder("fo:border-right")};
        pugi::xml_node text = node.child("style:text-properties");
        style.bold = std::string(text.attribute("fo:font-weight").value()) == "bold";
        style.italic = std::string(text.attribute("fo:font-style").value()) == "italic";
        style.underline = !std::string(text.attribute("style:text-underline-style").value()).empty() &&
                          std::string(text.attribute("style:text-underline-style").value()) != "none";
        style.strikethrough = !std::string(text.attribute("style:text-line-through-style").value()).empty() &&
                              std::string(text.attribute("style:text-line-through-style").value()) != "none";
        style.fontFamily = text.attribute("style:font-name").value();
        const std::string size = text.attribute("fo:font-size").value();
        if (!size.empty()) {
            const long points = std::strtol(size.c_str(), nullptr, 10);
            style.fontSize = static_cast<std::uint16_t>(std::clamp<long>(points, 0, 400));
        }
        if (const auto color = parseHexColour(text.attribute("fo:color").value())) style.textColor = *color;
        const std::string align = node.child("style:paragraph-properties").attribute("fo:text-align").value();
        const std::string vertical = node.child("style:table-cell-properties").attribute("style:vertical-align").value();
        if (vertical == "top") style.vertical = VerticalAlign::Top;
        if (vertical == "bottom") style.vertical = VerticalAlign::Bottom;
        if (align == "start" || align == "left") style.align = HorizontalAlign::Left;
        if (align == "center") style.align = HorizontalAlign::Center;
        if (align == "end" || align == "right") style.align = HorizontalAlign::Right;
        return style;
    }

    std::vector<CellStyle>& styles_;
    std::map<std::string, NumberFormat> dataStyles_;
    std::map<std::string, CellStyle> cellStyles_;
    std::map<std::string, std::uint32_t> columnWidths_;
    std::map<std::string, std::uint32_t> rowHeights_;
};

// Reads one cell. Formula cells keep only the formula; their value is recalculated on open.
Result<std::optional<CellRecord>> readCell(pugi::xml_node cell, CellAddress at, StyleTable& styles) {
    CellRecord record;
    record.at = at;
    record.styleIndex = styles.indexOf(cell.attribute("table:style-name").value());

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
    } else if (record.styleIndex == 0) {
        return std::optional<CellRecord>{};  // empty and unstyled: nothing to keep
    }
    // An empty cell with a style keeps the style and no content.
    return std::optional<CellRecord>(std::move(record));
}

// Reads the rows under `parent` in order, expanding the repeat attributes. `row` counts the rows
// read so far, across nested row groups.
Result<void> readRows(pugi::xml_node parent, SheetRecord& sheet, std::uint32_t& row, StyleTable& styles) {
    const auto readRow = [&](pugi::xml_node rowNode) -> Result<void> {
        const std::string repeatText = rowNode.attribute("table:number-rows-repeated").value();
        const std::uint32_t repeat = repeatText.empty() ? 1 : static_cast<std::uint32_t>(std::strtoul(repeatText.c_str(), nullptr, 10));
        if (std::string(rowNode.attribute("table:visibility").value()) == "collapse") {
            for (std::uint32_t r = 0; r < repeat && row + r < kMaxRows; ++r) sheet.hiddenRows.insert(row + r);
        }
        if (const auto height = styles.rowHeight(rowNode.attribute("table:style-name").value())) {
            for (std::uint32_t r = 0; r < repeat && row + r < kMaxRows; ++r) sheet.rowHeights[row + r] = *height;
        }
        std::vector<CellRecord> rowCells;
        std::uint32_t column = 0;
        for (pugi::xml_node cell : rowNode.children()) {
            const std::string name = cell.name();
            if (name != "table:table-cell" && name != "table:covered-table-cell") continue;
            const std::string repeatColumns = cell.attribute("table:number-columns-repeated").value();
            const std::uint32_t columns = repeatColumns.empty() ? 1 : static_cast<std::uint32_t>(std::strtoul(repeatColumns.c_str(), nullptr, 10));
            if (static_cast<std::uint64_t>(column) + columns > kMaxColumns) return corrupt("a row is wider than the sheet");
            auto read = readCell(cell, CellAddress{0, 0}, styles);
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
            if (auto ok = readRows(node, sheet, row, styles); !ok) return ok.error();
        }
    }
    return {};
}

// Column widths. Column groups may nest, so they are read recursively.
void readColumns(pugi::xml_node parent, SheetRecord& sheet, std::uint32_t& column, const StyleTable& styles) {
    for (pugi::xml_node node : parent.children()) {
        const std::string name = node.name();
        if (name == "table:table-column") {
            const std::string repeatText = node.attribute("table:number-columns-repeated").value();
            const std::uint32_t repeat = repeatText.empty() ? 1 : static_cast<std::uint32_t>(std::strtoul(repeatText.c_str(), nullptr, 10));
            if (const auto width = styles.columnWidth(node.attribute("table:style-name").value())) {
                for (std::uint32_t c = 0; c < repeat && column + c < kMaxColumns; ++c) {
                    sheet.columnWidths[static_cast<std::uint16_t>(column + c)] = *width;
                }
            }
            if (std::string(node.attribute("table:visibility").value()) == "collapse") {
                for (std::uint32_t c = 0; c < repeat && column + c < kMaxColumns; ++c) {
                    sheet.hiddenColumns.insert(static_cast<std::uint16_t>(column + c));
                }
            }
            column += repeat;
        } else if (name == "table:table-column-group" || name == "table:table-header-columns") {
            readColumns(node, sheet, column, styles);
        }
    }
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
    const ZipEntry* metaEntry = find("meta.xml");

    pugi::xml_document content;
    if (!content.load_buffer(contentEntry->data.data(), contentEntry->data.size())) {
        return corrupt("the content of the file is damaged");
    }
    pugi::xml_node root = content.child("office:document-content");
    if (!root) return corrupt("the content of the file is damaged");
    // A newer file is read as far as possible; the workbook then opens read-only (FR-F13).
    const bool newer = isNewerThanSupported(root.attribute("office:version").value());

    DocumentRecord document;
    document.newerVersion = newer;
    if (metaEntry) document.properties = readMetaXml(metaEntry->data);
    document.styles.push_back(CellStyle{});
    StyleTable styles(root.child("office:automatic-styles"), document.styles);

    for (pugi::xml_node table : root.child("office:body").child("office:spreadsheet").children("table:table")) {
        SheetRecord sheet;
        sheet.name = table.attribute("table:name").value();
        sheet.hidden = std::string(table.attribute("table:display").value()) == "false";
        std::uint32_t column = 0;
        readColumns(table, sheet, column, styles);
        std::uint32_t row = 0;
        if (auto ok = readRows(table, sheet, row, styles); !ok) return ok.error();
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
