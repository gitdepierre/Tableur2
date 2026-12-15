// CSV and TSV parsing, encodings, and import and export through the Workbook (FR-F04, FR-F05).
#include "io/csv.h"
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace tableur {
namespace {

namespace fs = std::filesystem;

class TempFolder {
public:
    TempFolder() {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() / ("tableur-csv-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
        fs::create_directories(path_);
    }
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    fs::path file(const std::string& name) const { return path_ / name; }

private:
    fs::path path_;
};

void writeBytes(const fs::path& file, const std::string& bytes) {
    std::ofstream(file, std::ios::binary) << bytes;
}

TEST(CsvParse, HandlesQuotesSeparatorsAndLineBreaks) {
    const auto records = io::parseCsv("a,\"b,c\",\"say \"\"hi\"\"\"\r\n1,\"two\nlines\",3\n", CsvOptions{});
    ASSERT_TRUE(records.ok());
    ASSERT_EQ(records.value().size(), 2u);
    EXPECT_EQ(records.value()[0], (io::CsvRecord{"a", "b,c", "say \"hi\""}));
    EXPECT_EQ(records.value()[1], (io::CsvRecord{"1", "two\nlines", "3"}));
}

TEST(CsvParse, KeepsEmptyFields) {
    const auto records = io::parseCsv("a,,c\n,\n", CsvOptions{});
    ASSERT_TRUE(records.ok());
    EXPECT_EQ(records.value()[0], (io::CsvRecord{"a", "", "c"}));
    EXPECT_EQ(records.value()[1], (io::CsvRecord{"", ""}));
}

TEST(CsvParse, RejectsUnclosedQuote) {
    const auto records = io::parseCsv("\"open,1\n", CsvOptions{});
    ASSERT_FALSE(records.ok());
    EXPECT_EQ(records.error().code, EngineError::Code::CorruptFile);
}

TEST(CsvFormat, QuotesOnlyWhenNeeded) {
    const std::string text = io::formatCsv({{"plain", "a,b", "say \"hi\"", "two\nlines"}}, CsvOptions{});
    EXPECT_EQ(text, "plain,\"a,b\",\"say \"\"hi\"\"\",\"two\nlines\"\n");
}

TEST(CsvEncoding, DetectsUtf8AndWindows1252) {
    EXPECT_EQ(io::decodeText("caf\xC3\xA9", TextEncoding::Automatic), "caf\xC3\xA9");
    EXPECT_EQ(io::decodeText("caf\xE9", TextEncoding::Automatic), "caf\xC3\xA9");  // Latin-1 byte: é
    EXPECT_EQ(io::decodeText("\x80", TextEncoding::Windows1252), "\xE2\x82\xAC");  // euro sign
    EXPECT_EQ(io::decodeText("\xEF\xBB\xBFx", TextEncoding::Utf8), "x");           // byte order mark
}

TEST(CsvEncoding, EncodesWindows1252AndReplacesWhatItCannotShow) {
    EXPECT_EQ(io::encodeText("caf\xC3\xA9", TextEncoding::Windows1252), "caf\xE9");
    EXPECT_EQ(io::encodeText("\xE2\x82\xAC", TextEncoding::Windows1252), "\x80");
    EXPECT_EQ(io::encodeText("\xE4\xB8\xAD", TextEncoding::Windows1252), "?");
}

TEST(CsvImport, CreatesSheetWithTypedValuesAndTextFormulas) {
    TempFolder folder;
    writeBytes(folder.file("budget.csv"), "Item,Cost,Paid\nRent,1200.5,TRUE\n,=1+2,\n");
    Workbook book = Workbook::create().value();
    const SheetId imported = book.importCsv(folder.file("budget.csv")).value();

    EXPECT_EQ(book.sheets().back().name, "budget");
    EXPECT_EQ(book.cell(imported, CellAddress{0, 0}).value().text, "Item");
    const auto cost = book.cell(imported, CellAddress{1, 1}).value();
    EXPECT_EQ(cost.kind, CellKind::Number);
    EXPECT_DOUBLE_EQ(cost.number, 1200.5);
    EXPECT_EQ(book.cell(imported, CellAddress{1, 2}).value().kind, CellKind::Boolean);
    const auto text = book.cell(imported, CellAddress{2, 1}).value();
    EXPECT_EQ(text.kind, CellKind::Text);
    EXPECT_EQ(text.text, "=1+2");
    EXPECT_TRUE(text.formula.empty());
}

TEST(CsvImport, UsesDecimalCommaWhenAsked) {
    TempFolder folder;
    writeBytes(folder.file("euro.csv"), "1,5;2\n");
    Workbook book = Workbook::create().value();
    CsvOptions options;
    options.separator = ';';
    options.decimalMark = ',';
    const SheetId imported = book.importCsv(folder.file("euro.csv"), options).value();
    EXPECT_DOUBLE_EQ(book.cell(imported, CellAddress{0, 0}).value().number, 1.5);
    EXPECT_DOUBLE_EQ(book.cell(imported, CellAddress{0, 1}).value().number, 2.0);
}

TEST(CsvImport, NamesAreUniqueAndSafe) {
    TempFolder folder;
    writeBytes(folder.file("Sheet1.csv"), "x\n");
    Workbook book = Workbook::create().value();
    const SheetId first = book.importCsv(folder.file("Sheet1.csv")).value();
    EXPECT_EQ(book.sheets().back().id, first);
    EXPECT_EQ(book.sheets().back().name, "Sheet1 2");
}

TEST(CsvImport, BadFileChangesNothing) {
    TempFolder folder;
    writeBytes(folder.file("bad.csv"), "\"never closed\n");
    Workbook book = Workbook::create().value();
    EXPECT_FALSE(book.importCsv(folder.file("bad.csv")).ok());
    EXPECT_EQ(book.sheets().size(), 1u);
}

TEST(CsvExport, WritesDisplayTextAndRoundTrips) {
    TempFolder folder;
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "Name, with comma").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "3").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{1, 1}, "=B1*2").ok());
    ASSERT_TRUE(book.exportCsv(sheet, folder.file("out.csv")).ok());

    std::ifstream in(folder.file("out.csv"));
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(content, "\"Name, with comma\",3\n,6\n");

    Workbook again = Workbook::create().value();
    const SheetId imported = again.importCsv(folder.file("out.csv")).value();
    EXPECT_EQ(again.cell(imported, CellAddress{1, 1}).value().text, "6");
}

TEST(CsvExport, TsvUsesTabs) {
    TempFolder folder;
    Workbook book = Workbook::create().value();
    const SheetId sheet = book.sheets().front().id;
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 0}, "a").ok());
    ASSERT_TRUE(book.setCell(sheet, CellAddress{0, 1}, "b").ok());
    CsvOptions tsv;
    tsv.separator = '\t';
    ASSERT_TRUE(book.exportCsv(sheet, folder.file("out.tsv"), tsv).ok());
    std::ifstream in(folder.file("out.tsv"));
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(content, "a\tb\n");
}

}  // namespace
}  // namespace tableur
