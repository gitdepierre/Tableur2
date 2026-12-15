// Saving and opening ODS files through the Workbook facade (FR-F02, FR-F03, FR-F11, FR-F13, ADR-0011).
#include "tableur/engine/workbook.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unistd.h>

#include "io/zip_package.h"

namespace tableur {
namespace {

namespace fs = std::filesystem;

// A fresh folder for each test, removed when the test ends.
class TempFolder {
public:
    TempFolder() {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() / ("tableur-test-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
        fs::create_directories(path_);
    }
    ~TempFolder() {
        std::error_code ec;
        fs::permissions(path_, fs::perms::owner_all, ec);
        fs::remove_all(path_, ec);
    }
    fs::path file(const std::string& name) const { return path_ / name; }
    const fs::path& path() const { return path_; }

private:
    fs::path path_;
};

Workbook sampleBook() {
    auto created = Workbook::create();
    Workbook book = std::move(created).value();
    const SheetId first = book.sheets().front().id;
    EXPECT_TRUE(book.setCell(first, CellAddress{0, 0}, "2").ok());
    EXPECT_TRUE(book.setCell(first, CellAddress{0, 1}, "=A1*3").ok());
    EXPECT_TRUE(book.setCell(first, CellAddress{1, 0}, "Total").ok());
    EXPECT_TRUE(book.setCell(first, CellAddress{1, 1}, "=SUM(B1:B1)").ok());
    EXPECT_TRUE(book.setCell(first, CellAddress{2, 0}, "TRUE").ok());
    EXPECT_TRUE(book.setCell(first, CellAddress{2, 1}, "=1/0").ok());
    EXPECT_TRUE(book.setCell(first, CellAddress{5, 3}, "0.1").ok());
    const SheetId other = book.addSheet("Costs").value();
    EXPECT_TRUE(book.setCell(other, CellAddress{0, 0}, "=Sheet1.B1+100").ok());
    return book;
}

std::string textAt(const Workbook& book, SheetId sheet, CellAddress at) {
    return book.cell(sheet, at).value().text;
}

TEST(OdsRoundTrip, KeepsValuesFormulasAndSheets) {
    TempFolder folder;
    Workbook book = sampleBook();
    ASSERT_TRUE(book.save(folder.file("budget.ods")).ok());

    auto opened = Workbook::open(folder.file("budget.ods"));
    ASSERT_TRUE(opened.ok()) << opened.error().message;
    Workbook loaded = std::move(opened).value();

    const auto sheets = loaded.sheets();
    ASSERT_EQ(sheets.size(), 2u);
    EXPECT_EQ(sheets[0].name, "Sheet1");
    EXPECT_EQ(sheets[1].name, "Costs");

    const SheetId first = sheets[0].id;
    EXPECT_EQ(textAt(loaded, first, CellAddress{0, 0}), "2");
    EXPECT_EQ(loaded.cell(first, CellAddress{0, 1}).value().formula, "=A1*3");
    EXPECT_EQ(textAt(loaded, first, CellAddress{0, 1}), "6");
    EXPECT_EQ(textAt(loaded, first, CellAddress{1, 0}), "Total");
    EXPECT_EQ(textAt(loaded, first, CellAddress{2, 0}), "TRUE");
    EXPECT_EQ(textAt(loaded, first, CellAddress{2, 1}), "#DIV/0!");
    EXPECT_EQ(loaded.cell(first, CellAddress{5, 3}).value().number, 0.1);
    EXPECT_EQ(textAt(loaded, sheets[1].id, CellAddress{0, 0}), "106");
}

TEST(OdsRoundTrip, RecalculatesFormulasOnOpen) {
    TempFolder folder;
    Workbook book = sampleBook();
    ASSERT_TRUE(book.save(folder.file("a.ods")).ok());
    Workbook loaded = Workbook::open(folder.file("a.ods")).value();
    const SheetId first = loaded.sheets().front().id;
    ASSERT_TRUE(loaded.setCell(first, CellAddress{0, 0}, "10").ok());
    EXPECT_EQ(textAt(loaded, first, CellAddress{0, 1}), "30");
}

TEST(OdsSave, LeavesNoTemporaryFilesAndOverwrites) {
    TempFolder folder;
    Workbook book = sampleBook();
    ASSERT_TRUE(book.save(folder.file("doc.ods")).ok());
    ASSERT_TRUE(book.setCell(book.sheets().front().id, CellAddress{0, 0}, "9").ok());
    ASSERT_TRUE(book.save(folder.file("doc.ods")).ok());

    int entries = 0;
    for (const auto& entry : fs::directory_iterator(folder.path())) {
        ++entries;
        EXPECT_EQ(entry.path().filename(), "doc.ods");
    }
    EXPECT_EQ(entries, 1);
    EXPECT_EQ(textAt(Workbook::open(folder.file("doc.ods")).value(), Workbook::open(folder.file("doc.ods")).value().sheets().front().id, CellAddress{0, 0}), "9");
}

TEST(OdsSave, FailedSaveKeepsThePreviousFile) {
    TempFolder folder;
    Workbook book = sampleBook();
    ASSERT_TRUE(book.save(folder.file("keep.ods")).ok());

    // A read-only folder refuses the temporary file, so the save fails and the old file stays.
    fs::permissions(folder.path(), fs::perms::owner_read | fs::perms::owner_exec);
    ASSERT_TRUE(book.setCell(book.sheets().front().id, CellAddress{0, 0}, "99").ok());
    const auto result = book.save(folder.file("keep.ods"));
    fs::permissions(folder.path(), fs::perms::owner_all);

    EXPECT_FALSE(result.ok());
    EXPECT_EQ(result.error().code, EngineError::Code::IoFailed);
    EXPECT_TRUE(book.hasUnsavedChanges());
    Workbook previous = Workbook::open(folder.file("keep.ods")).value();
    EXPECT_EQ(textAt(previous, previous.sheets().front().id, CellAddress{0, 0}), "2");
}

TEST(OdsSave, UnsavedChangesFollowSaveAndEdits) {
    TempFolder folder;
    Workbook book = sampleBook();
    EXPECT_TRUE(book.hasUnsavedChanges());
    ASSERT_TRUE(book.save(folder.file("s.ods")).ok());
    EXPECT_FALSE(book.hasUnsavedChanges());
    ASSERT_TRUE(book.setCell(book.sheets().front().id, CellAddress{0, 0}, "3").ok());
    EXPECT_TRUE(book.hasUnsavedChanges());
}

TEST(OdsRecovery, CopyDoesNotChangeTheSavedState) {
    TempFolder folder;
    Workbook book = sampleBook();
    ASSERT_TRUE(book.saveRecoveryCopy(folder.file("recovery.ods")).ok());
    EXPECT_TRUE(book.hasUnsavedChanges());
    EXPECT_TRUE(fs::exists(folder.file("recovery.ods")));
}

TEST(OdsOpen, MissingFileIsIoFailed) {
    TempFolder folder;
    EXPECT_EQ(Workbook::open(folder.file("none.ods")).error().code, EngineError::Code::IoFailed);
}

TEST(OdsOpen, DamagedFileIsCorrupt) {
    TempFolder folder;
    std::ofstream(folder.file("bad.ods")) << "this is not a zip file";
    EXPECT_EQ(Workbook::open(folder.file("bad.ods")).error().code, EngineError::Code::CorruptFile);
}

TEST(OdsOpen, OtherOpenDocumentTypeIsCorrupt) {
    TempFolder folder;
    std::vector<io::ZipEntry> entries = {
        {"mimetype", "application/vnd.oasis.opendocument.text", true},
        {"content.xml", "<x/>", false},
    };
    ASSERT_TRUE(io::writeZip(folder.file("doc.odt"), entries).ok());
    EXPECT_EQ(Workbook::open(folder.file("doc.odt")).error().code, EngineError::Code::CorruptFile);
}

TEST(OdsOpen, NewerOdfVersionIsRefused) {
    TempFolder folder;
    ASSERT_TRUE(sampleBook().save(folder.file("v.ods")).ok());
    auto package = io::readZip(folder.file("v.ods")).value();
    for (auto& entry : package) {
        if (entry.name == "content.xml") {
            const auto pos = entry.data.find("office:version=\"1.3\"");
            ASSERT_NE(pos, std::string::npos);
            entry.data.replace(pos, std::string("office:version=\"1.3\"").size(), "office:version=\"1.4\"");
        }
    }
    ASSERT_TRUE(io::writeZip(folder.file("newer.ods"), package).ok());
    // A newer file opens read-only: it can be read and exported, but not changed or saved (FR-F13).
    Workbook book = Workbook::open(folder.file("newer.ods")).value();
    EXPECT_TRUE(book.isReadOnly());
    EXPECT_EQ(book.setCell(book.sheets().front().id, CellAddress{0, 0}, "x").error().code, EngineError::Code::ReadOnly);
    EXPECT_EQ(book.save(folder.file("copy.ods")).error().code, EngineError::Code::ReadOnly);
    EXPECT_TRUE(book.exportCsv(book.sheets().front().id, folder.file("copy.csv")).ok());
}

TEST(OdsPreservation, UnknownPartsAreWrittenBackOnSave) {
    TempFolder folder;
    ASSERT_TRUE(sampleBook().save(folder.file("base.ods")).ok());
    auto package = io::readZip(folder.file("base.ods")).value();
    package.push_back(io::ZipEntry{"Custom/data.bin", std::string("\x00\x01\x02payload", 10), false});
    ASSERT_TRUE(io::writeZip(folder.file("extra.ods"), package).ok());

    Workbook loaded = Workbook::open(folder.file("extra.ods")).value();
    ASSERT_TRUE(loaded.save(folder.file("again.ods")).ok());

    const auto saved = io::readZip(folder.file("again.ods")).value();
    bool found = false;
    for (const auto& entry : saved) {
        if (entry.name == "Custom/data.bin") {
            found = true;
            EXPECT_EQ(entry.data, std::string("\x00\x01\x02payload", 10));
        }
    }
    EXPECT_TRUE(found);
}

TEST(OdsPackage, MimetypeIsFirstAndStored) {
    TempFolder folder;
    ASSERT_TRUE(sampleBook().save(folder.file("m.ods")).ok());
    const auto package = io::readZip(folder.file("m.ods")).value();
    ASSERT_FALSE(package.empty());
    EXPECT_EQ(package.front().name, "mimetype");
    EXPECT_EQ(package.front().data, "application/vnd.oasis.opendocument.spreadsheet");
}

}  // namespace
}  // namespace tableur
