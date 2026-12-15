// Borders (FR-S01, FR-S04 in part) and hidden rows and columns (FR-E12): changes, undo and the ODS round trip.
#include "tableur/engine/workbook.h"

#include "date.h"

#include <gtest/gtest.h>

#include <atomic>
#include <fstream>
#include <iterator>
#include <filesystem>
#include <unistd.h>

namespace tableur {
namespace {

namespace fs = std::filesystem;

TEST(Borders, PatchSetsTheEdges) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    StylePatch edges;
    edges.borders = Borders{false, true, false, false};  // bottom only
    ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, edges).ok());
    const CellStyle style = book.style(book.cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.borders, (Borders{false, true, false, false}));
}

TEST(VerticalAlign, DefaultsToMiddleAndPatchSetsIt) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    const RangeAddress cell{CellAddress{0, 0}, CellAddress{0, 0}};
    EXPECT_EQ(book.style(book.cell(sheet, CellAddress{0, 0}).value().style).vertical, VerticalAlign::Middle);
    StylePatch top;
    top.vertical = VerticalAlign::Top;
    ASSERT_TRUE(book.formatRange(sheet, cell, top).ok());
    EXPECT_EQ(book.style(book.cell(sheet, CellAddress{0, 0}).value().style).vertical, VerticalAlign::Top);
}

TEST(SheetOps, MoveDuplicateAndHide) {
    Workbook book = Workbook::create().value();
    const SheetId first = book.sheets().front().id;
    const SheetId second = book.addSheet("Two").value();
    ASSERT_TRUE(book.moveSheet(second, 0).ok());
    EXPECT_EQ(book.sheets().front().id, second);
    ASSERT_TRUE(book.undo().ok());
    EXPECT_EQ(book.sheets().front().id, first);

    ASSERT_TRUE(book.setCell(first, CellAddress{0, 0}, "kept").ok());
    const SheetId copy = book.duplicateSheet(first).value();
    EXPECT_EQ(book.sheets().back().name, "Sheet1 (2)");
    EXPECT_EQ(book.cell(copy, CellAddress{0, 0}).value().text, "kept");

    ASSERT_TRUE(book.setSheetHidden(first, true).ok());
    EXPECT_TRUE(book.sheets().front().hidden);
    EXPECT_EQ(book.cell(first, CellAddress{0, 0}).value().text, "kept");
}

TEST(SheetOps, LastVisibleSheetCannotBeHidden) {
    Workbook book = Workbook::create().value();
    const SheetId only = book.sheets().front().id;
    EXPECT_EQ(book.setSheetHidden(only, true).error().code, EngineError::Code::LastSheet);
}

TEST(SheetOps, HiddenSheetSurvivesASave) {
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-sheets-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    {
        Workbook book = Workbook::create().value();
        const SheetId extra = book.addSheet("Extra").value();
        ASSERT_TRUE(book.setSheetHidden(extra, true).ok());
        ASSERT_TRUE(book.save(folder / "sheets.ods").ok());
    }
    Workbook reopened = Workbook::open(folder / "sheets.ods").value();
    const auto sheets = reopened.sheets();
    ASSERT_EQ(sheets.size(), 2u);
    EXPECT_FALSE(sheets[0].hidden);
    EXPECT_TRUE(sheets[1].hidden);
    std::error_code ec;
    fs::remove_all(folder, ec);
}

TEST(PasteSpecial, ValuesKeepDestinationFormatsAndFormatsKeepContent) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "=A1*3").ok());
    StylePatch bold;
    bold.bold = true;
    ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 1}}, bold).ok());
    const ClipboardPayload payload = book.copy(sheet, RangeAddress{CellAddress{0, 1}, CellAddress{0, 1}}).value();

    // Destination with its own text and italic style.
    ASSERT_TRUE(book.setCell(sheet, CellAddress{5, 5}, "old").ok());
    StylePatch italic;
    italic.italic = true;
    ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{5, 5}, CellAddress{5, 5}}, italic).ok());

    ASSERT_TRUE(book.pasteSpecial(sheet, CellAddress{5, 5}, payload, PasteMode::Values).ok());
    const CellView values = book.cell(sheet, CellAddress{5, 5}).value();
    EXPECT_EQ(values.text, "6");
    EXPECT_TRUE(book.style(values.style).italic);  // formatting of the destination stays

    ASSERT_TRUE(book.pasteSpecial(sheet, CellAddress{6, 5}, payload, PasteMode::Formats).ok());
    EXPECT_TRUE(book.cell(sheet, CellAddress{6, 5}).value().text.empty());   // content is not pasted
    EXPECT_TRUE(book.style(book.cell(sheet, CellAddress{6, 5}).value().style).bold);
}

TEST(FindReplace, ReplacesInTextAndFormulasAsOneUndoStep) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "Apple pie").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "apple").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{2, 0}, "pear").ok());

    EXPECT_EQ(book.replaceAll(sheet, "apple", "fig", FindOptions{}).value(), 2u);  // ignores case by default
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().input, "fig pie");
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().input, "fig");

    ASSERT_TRUE(book.undo().ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().input, "Apple pie");
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().input, "apple");

    FindOptions whole;
    whole.wholeCell = true;
    whole.matchCase = true;
    EXPECT_EQ(book.replaceAll(sheet, "apple", "fig", whole).value(), 1u);  // only the exact cell
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().input, "fig");
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().input, "Apple pie");
}

TEST(FindReplace, EmptySearchChangesNothing) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "x").ok());
    EXPECT_EQ(book.replaceAll(sheet, "", "y", FindOptions{}).value(), 0u);
}

TEST(Export, MarkdownHasAHeaderAndEscapesPipes) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "Item").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "Cost").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "a | b").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 1}, "2.5").ok());
    const fs::path folder = fs::temp_directory_path() / ("tableur-md-" + std::to_string(::getpid()));
    fs::create_directories(folder);
    ASSERT_TRUE(book.exportMarkdown(sheet, folder / "out.md").ok());
    std::ifstream in(folder / "out.md");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "| Item | Cost |\n| --- | --- |\n| a \\| b | 2.5 |\n");
    std::error_code ec;
    fs::remove_all(folder, ec);
}

TEST(Export, HtmlEscapesCellText) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "<b>&</b>").ok());
    const std::string html = book.sheetAsHtml(sheet).value();
    EXPECT_NE(html.find("<td>&lt;b&gt;&amp;&lt;/b&gt;</td>"), std::string::npos);
    EXPECT_EQ(html.find("<b>&"), std::string::npos);
}

TEST(DocumentProperties, SetUndoAndSaveRoundTrip) {
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-props-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    Workbook book = Workbook::create().value();
    EXPECT_TRUE(book.properties().title.empty());
    ASSERT_TRUE(book.setProperties(Workbook::DocumentProperties{"Budget", "Pierre", "Quarterly <numbers> & notes"}).ok());
    EXPECT_EQ(book.properties().author, "Pierre");
    ASSERT_TRUE(book.undo().ok());
    EXPECT_TRUE(book.properties().title.empty());
    ASSERT_TRUE(book.redo().ok());
    ASSERT_TRUE(book.save(folder / "props.ods").ok());
    Workbook reopened = Workbook::open(folder / "props.ods").value();
    EXPECT_EQ(reopened.properties().title, "Budget");
    EXPECT_EQ(reopened.properties().description, "Quarterly <numbers> & notes");
    std::error_code ec;
    fs::remove_all(folder, ec);
}

TEST(Dates, ParseAndFormatIsoDates) {
    const double serial = dates::serialFromDate(2026, 12, 15);
    EXPECT_EQ(dates::parseIsoDate("2026-12-15"), serial);
    EXPECT_EQ(dates::formatIsoDate(serial), "2026-12-15");
    EXPECT_FALSE(dates::parseIsoDate("2026-02-30").has_value());   // no such day
    EXPECT_FALSE(dates::parseIsoDate("2026-13-01").has_value());
    EXPECT_FALSE(dates::parseIsoDate("2026/12/15").has_value());
    EXPECT_FALSE(dates::parseIsoDate("1850-01-01").has_value());   // before 1900
    EXPECT_TRUE(dates::parseIsoDate("2024-02-29").has_value());    // leap day
    EXPECT_FALSE(dates::parseIsoDate("2025-02-29").has_value());
}

TEST(Dates, TypedDateIsAStoredSerialWithADateFormat) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2026-12-15").ok());
    const CellView view = book.cell(sheet, CellAddress{0, 0}).value();
    EXPECT_EQ(view.kind, CellKind::Number);
    EXPECT_EQ(view.text, "2026-12-15");
    EXPECT_EQ(view.input, "2026-12-15");
    const double serial = dates::serialFromDate(2026, 12, 15);
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "=A1+1").ok());
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().number, serial + 1);  // the new cell has no date format
}

TEST(Dates, DateFormatSurvivesASave) {
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-dates-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    {
        Workbook book = Workbook::create().value();
        const SheetId sheet = book.sheets().front().id;
        ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "2026-12-15").ok());
        ASSERT_TRUE(book.save(folder / "dates.ods").ok());
    }
    Workbook reopened = Workbook::open(folder / "dates.ods").value();
    EXPECT_EQ(reopened.cell(reopened.sheets().front().id, CellAddress{0, 0}).value().text, "2026-12-15");
    std::error_code ec;
    fs::remove_all(folder, ec);
}

TEST(FindReplace, RegexReplacesWithGroupsAndRejectsBadPatterns) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "order 12").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 0}, "order 7").ok());
    FindOptions regex;
    regex.regex = true;
    EXPECT_EQ(book.replaceAll(sheet, "order (\\d+)", "item $1", regex).value(), 2u);
    EXPECT_EQ(book.cell(sheet, CellAddress{0, 0}).value().input, "item 12");
    EXPECT_EQ(book.cell(sheet, CellAddress{1, 0}).value().input, "item 7");
    EXPECT_EQ(book.replaceAll(sheet, "(unclosed", "x", regex).error().code, EngineError::Code::InvalidFormula);
}

TEST(Export, FlatOdsIsOneXmlFileWithTheSheetContent) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "hello").ok());
    ASSERT_TRUE(book.setProperties(Workbook::DocumentProperties{"Flat", "", ""}).ok());
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-fods-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    ASSERT_TRUE(book.exportFlatOds(folder / "out.fods").ok());
    std::ifstream in(folder / "out.fods");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text.rfind("<?xml", 0), 0u);
    EXPECT_NE(text.find("<office:document "), std::string::npos);
    EXPECT_NE(text.find("application/vnd.oasis.opendocument.spreadsheet"), std::string::npos);
    EXPECT_NE(text.find("<dc:title>Flat</dc:title>"), std::string::npos);
    EXPECT_NE(text.find("table:table table:name=\"Sheet1\""), std::string::npos);
    EXPECT_NE(text.find("hello"), std::string::npos);
    std::error_code ec;
    fs::remove_all(folder, ec);
}

TEST(Fit, ListsTheFilledRowsAndColumns) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "a").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{4, 1}, "b").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{4, 3}, "c").ok());
    EXPECT_EQ(book.rowsWithContent(sheet, 1).value(), (std::vector<std::uint32_t>{0, 4}));
    const std::vector<std::uint16_t> filled{1, 3};
    EXPECT_EQ(book.columnsWithContent(sheet, 4).value(), filled);
}

TEST(Hidden, HideAndShowRowsAndColumns) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setRowHidden(sheet, 3, true).ok());
    ASSERT_TRUE(book.setColumnHidden(sheet, 1, true).ok());
    EXPECT_EQ(book.hiddenRows(sheet).value(), std::vector<std::uint32_t>{3});
    EXPECT_EQ(book.hiddenColumns(sheet).value(), std::vector<std::uint16_t>{1});
    ASSERT_TRUE(book.setRowHidden(sheet, 3, false).ok());
    EXPECT_TRUE(book.hiddenRows(sheet).value().empty());
}

TEST(Hidden, UndoRestoresVisibility) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setColumnHidden(sheet, 2, true).ok());
    ASSERT_TRUE(book.undo().ok());
    EXPECT_TRUE(book.hiddenColumns(sheet).value().empty());
}

TEST(Hidden, OutOfRangeIsRejected) {
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    EXPECT_EQ(book.setRowHidden(sheet, kMaxRows, true).error().code, EngineError::Code::OutOfRange);
    EXPECT_EQ(book.setColumnHidden(sheet, kMaxColumns, true).error().code, EngineError::Code::OutOfRange);
}

TEST(Layout, BordersAndHiddenRowsSurviveASave) {
    static std::atomic<int> counter{0};
    const fs::path folder = fs::temp_directory_path() / ("tableur-layout-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
    fs::create_directories(folder);
    {
        Workbook book = Workbook::create().value();
        const SheetId sheet = book.sheets().front().id;
        ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "boxed").ok());
        StylePatch box;
        box.borders = Borders{true, true, true, true};
        ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{0, 0}, CellAddress{0, 0}}, box).ok());
        ASSERT_TRUE(book.setRowHidden(sheet, 5, true).ok());   // a hidden row with no cells
        ASSERT_TRUE(book.setColumnHidden(sheet, 2, true).ok());
        StylePatch bottom;
        bottom.vertical = VerticalAlign::Top;
        ASSERT_TRUE(book.formatRange(sheet, RangeAddress{CellAddress{1, 0}, CellAddress{1, 0}}, bottom).ok());
        ASSERT_TRUE(book.save(folder / "layout.ods").ok());
    }
    Workbook reopened = Workbook::open(folder / "layout.ods").value();
    const SheetId sheet = reopened.sheets().front().id;
    const CellStyle style = reopened.style(reopened.cell(sheet, CellAddress{0, 0}).value().style);
    EXPECT_EQ(style.borders, (Borders{true, true, true, true}));
    EXPECT_EQ(reopened.hiddenRows(sheet).value(), std::vector<std::uint32_t>{5});
    EXPECT_EQ(reopened.hiddenColumns(sheet).value(), std::vector<std::uint16_t>{2});
    EXPECT_EQ(reopened.style(reopened.cell(sheet, CellAddress{1, 0}).value().style).vertical, VerticalAlign::Top);
    std::error_code ec;
    fs::remove_all(folder, ec);
}

}  // namespace
}  // namespace tableur
