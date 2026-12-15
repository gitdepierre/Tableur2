// New, open, save and save as, through DocumentSession (FR-F01 to FR-F03).
#include "ui/document_session.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <unistd.h>

#include <QSignalSpy>

namespace tableur::ui {
namespace {

namespace fs = std::filesystem;

class TempFolder {
public:
    TempFolder() {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() / ("tableur-ui-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
        fs::create_directories(path_);
    }
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    QString file(const std::string& name) const { return QString::fromStdString((path_ / name).string()); }

private:
    fs::path path_;
};

TEST(DocumentSession, NewWorkbookHasOneSheetAndNoFile) {
    DocumentSession session;
    QSignalSpy replaced(&session, &DocumentSession::replaced);
    ASSERT_TRUE(session.newWorkbook().ok());
    ASSERT_NE(session.workbook(), nullptr);
    EXPECT_EQ(session.workbook()->sheets().size(), 1u);
    EXPECT_TRUE(session.path().isEmpty());
    EXPECT_FALSE(session.hasUnsavedChanges());
    EXPECT_EQ(replaced.count(), 1);
}

TEST(DocumentSession, ReplaceSignalsBeforeTheOldWorkbookGoes) {
    DocumentSession session;
    ASSERT_TRUE(session.newWorkbook().ok());
    Workbook* first = session.workbook();
    std::vector<QString> order;
    QObject::connect(&session, &DocumentSession::aboutToReplace, &session, [&] {
        order.push_back("about");
        EXPECT_EQ(session.workbook(), first);  // the old workbook is still alive
    });
    QObject::connect(&session, &DocumentSession::replaced, &session, [&] {
        order.push_back("replaced");
        EXPECT_NE(session.workbook(), first);
    });
    ASSERT_TRUE(session.newWorkbook().ok());
    EXPECT_EQ(order, (std::vector<QString>{"about", "replaced"}));
}

TEST(DocumentSession, SaveNeedsAPathFirst) {
    DocumentSession session;
    ASSERT_TRUE(session.newWorkbook().ok());
    const auto saved = session.save();
    ASSERT_FALSE(saved.ok());
    EXPECT_EQ(saved.error().code, EngineError::Code::IoFailed);
}

TEST(DocumentSession, SaveAsAddsTheOdsExtensionAndReopens) {
    TempFolder folder;
    DocumentSession session;
    ASSERT_TRUE(session.newWorkbook().ok());
    const SheetId sheet = session.workbook()->sheets().front().id;
    ASSERT_TRUE(session.workbook()->setCell(sheet, CellAddress{0, 0}, "42").ok());
    EXPECT_TRUE(session.hasUnsavedChanges());

    ASSERT_TRUE(session.saveAs(folder.file("budget")).ok());
    EXPECT_EQ(session.path(), folder.file("budget.ods"));
    EXPECT_FALSE(session.hasUnsavedChanges());

    ASSERT_TRUE(session.save().ok());

    DocumentSession reopened;
    ASSERT_TRUE(reopened.open(folder.file("budget.ods")).ok());
    const auto cell = reopened.workbook()->cell(reopened.workbook()->sheets().front().id, CellAddress{0, 0});
    ASSERT_TRUE(cell.ok());
    EXPECT_EQ(cell.value().text, "42");
}

TEST(DocumentSession, OpenMissingFileKeepsTheCurrentWorkbook) {
    TempFolder folder;
    DocumentSession session;
    ASSERT_TRUE(session.newWorkbook().ok());
    Workbook* before = session.workbook();
    const auto opened = session.open(folder.file("missing.ods"));
    ASSERT_FALSE(opened.ok());
    EXPECT_EQ(opened.error().code, EngineError::Code::IoFailed);
    EXPECT_EQ(session.workbook(), before);
}

}  // namespace
}  // namespace tableur::ui
