// Recovery copies: written while work is unsaved, removed by a save, and offered again after a crash (FR-F11).
#include "ui/document_session.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <unistd.h>

#include <QDir>

namespace tableur::ui {
namespace {

namespace fs = std::filesystem;

class RecoveryTest : public ::testing::Test {
protected:
    void SetUp() override {
        static std::atomic<int> counter{0};
        folder = fs::temp_directory_path() / ("tableur-recovery-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
        fs::create_directories(folder);
        session.setRecoveryFolder(QString::fromStdString(folder.string()));
        ASSERT_TRUE(session.newWorkbook().ok());
    }
    void TearDown() override {
        std::error_code ec;
        fs::remove_all(folder, ec);
    }

    void edit(const std::string& text) {
        const SheetId sheet = session.workbook()->sheets().front().id;
        ASSERT_TRUE(session.workbook()->setCell(sheet, CellAddress{0, 0}, text).ok());
    }

    fs::path folder;
    DocumentSession session;
};

TEST_F(RecoveryTest, NothingIsWrittenWithoutChanges) {
    ASSERT_TRUE(session.writeRecoveryCopy().ok());
    EXPECT_TRUE(session.recoveryFiles().isEmpty());
}

TEST_F(RecoveryTest, UnsavedChangesAreWrittenToOneCopy) {
    edit("draft");
    ASSERT_TRUE(session.writeRecoveryCopy().ok());
    edit("draft 2");
    ASSERT_TRUE(session.writeRecoveryCopy().ok());
    EXPECT_EQ(session.recoveryFiles().size(), 1);  // the same copy is updated
}

TEST_F(RecoveryTest, SavingRemovesTheCopy) {
    edit("draft");
    ASSERT_TRUE(session.writeRecoveryCopy().ok());
    ASSERT_TRUE(session.saveAs(QString::fromStdString((folder / "saved").string())).ok());
    EXPECT_TRUE(session.recoveryFiles().isEmpty());
}

TEST_F(RecoveryTest, ARecoveredWorkbookIsUnsavedUntilItIsSaved) {
    edit("lost work");
    ASSERT_TRUE(session.writeRecoveryCopy().ok());
    const QString copy = session.recoveryFiles().first();

    DocumentSession later;
    later.setRecoveryFolder(QString::fromStdString(folder.string()));
    ASSERT_TRUE(later.recover(copy).ok());
    EXPECT_TRUE(later.hasUnsavedChanges());
    EXPECT_TRUE(later.path().isEmpty());
    const SheetId sheet = later.workbook()->sheets().front().id;
    EXPECT_EQ(later.workbook()->cell(sheet, CellAddress{0, 0}).value().text, "lost work");
    EXPECT_EQ(later.recoveryFiles().size(), 1);  // kept until saved

    ASSERT_TRUE(later.saveAs(QString::fromStdString((folder / "kept").string())).ok());
    EXPECT_FALSE(later.hasUnsavedChanges());
    EXPECT_TRUE(later.recoveryFiles().isEmpty());
}

TEST_F(RecoveryTest, DiscardRemovesEveryCopy) {
    edit("one");
    ASSERT_TRUE(session.writeRecoveryCopy().ok());
    DocumentSession other;
    other.setRecoveryFolder(QString::fromStdString(folder.string()));
    ASSERT_TRUE(other.newWorkbook().ok());
    const SheetId sheet = other.workbook()->sheets().front().id;
    ASSERT_TRUE(other.workbook()->setCell(sheet, CellAddress{0, 0}, "two").ok());
    ASSERT_TRUE(other.writeRecoveryCopy().ok());
    EXPECT_EQ(session.recoveryFiles().size(), 2);

    session.discardRecoveryFiles();
    EXPECT_TRUE(session.recoveryFiles().isEmpty());
}

TEST_F(RecoveryTest, SavingOverAFileKeepsABackupCopy) {
    const QString backups = QString::fromStdString((folder / "backups").string());
    session.setBackupFolder(backups);
    const QString target = QString::fromStdString((folder / "budget").string());
    edit("first");
    ASSERT_TRUE(session.saveAs(target).ok());  // the file did not exist: no backup
    EXPECT_TRUE(QDir(backups).entryList(QDir::Files).isEmpty());
    edit("second");
    ASSERT_TRUE(session.save().ok());  // overwrites: the first version is kept
    EXPECT_EQ(QDir(backups).entryList({"budget-*.ods"}, QDir::Files).size(), 1);
}

TEST_F(RecoveryTest, OnlyTheNewestBackupsAreKept) {
    const QString backups = QString::fromStdString((folder / "backups").string());
    session.setBackupFolder(backups);
    const QString target = QString::fromStdString((folder / "report").string());
    edit("v0");
    ASSERT_TRUE(session.saveAs(target).ok());
    for (int i = 1; i <= 7; ++i) {
        edit("v" + std::to_string(i));
        ASSERT_TRUE(session.save().ok());
    }
    EXPECT_EQ(QDir(backups).entryList({"report-*.ods"}, QDir::Files).size(), 5);
}

}  // namespace
}  // namespace tableur::ui
