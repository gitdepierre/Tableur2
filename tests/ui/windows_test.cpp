// Documents in their own windows (FR-W03), the Window menu, and Save a Copy.
#include "ui/main_window.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <unistd.h>

#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>

#include "ui/document_session.h"

namespace tableur::ui {
namespace {

namespace fs = std::filesystem;

class QuietWindow : public MainWindow {
public:
    int failures = 0;

protected:
    void reportError(const QString&, const EngineError&) override { ++failures; }
};

class TempFolder {
public:
    TempFolder() {
        static std::atomic<int> counter{0};
        path_ = fs::temp_directory_path() / ("tableur-windows-" + std::to_string(::getpid()) + "-" + std::to_string(counter++));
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

// The Window menu's entries for open documents: checkable items, after the Minimise and Zoom commands.
QList<QAction*> documentEntries(MainWindow& window) {
    QMenu* menu = nullptr;
    for (QAction* top : window.menuBar()->actions()) {
        if (top->text() == "&Window") menu = top->menu();
    }
    if (!menu) return {};
    QMetaObject::invokeMethod(menu, "aboutToShow");  // the menu is built when it opens
    QList<QAction*> entries;
    for (QAction* action : menu->actions()) {
        if (action->isCheckable()) entries.append(action);
    }
    return entries;
}

TEST(Windows, NewDocumentOpensAWindowAndTheWindowMenuListsIt) {
    QuietWindow first;
    first.show();
    first.newDocument();  // a second window, shown on top
    const auto entries = documentEntries(first);
    EXPECT_EQ(entries.size(), 2);
    int checked = 0;
    for (QAction* entry : entries) checked += entry->isChecked() ? 1 : 0;
    EXPECT_EQ(checked, 1);  // the window that built the menu
}

TEST(Windows, SaveACopyWritesTheFileAndKeepsTheDocumentUnsaved) {
    TempFolder folder;
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "copy me").ok());
    ASSERT_TRUE(window.session()->saveCopy(folder.file("copy")).ok());
    EXPECT_TRUE(fs::exists(folder.file("copy.ods").toStdString()));
    EXPECT_TRUE(window.session()->path().isEmpty());  // the document has no file yet
    EXPECT_TRUE(window.session()->hasUnsavedChanges());
}

TEST(Windows, OpeningAFileInAnEmptyWindowReusesIt) {
    TempFolder folder;
    {
        QuietWindow writer;
        ASSERT_TRUE(writer.session()->saveAs(folder.file("budget")).ok());
    }
    QuietWindow window;
    window.openPath(folder.file("budget.ods"));
    EXPECT_EQ(window.session()->path(), folder.file("budget.ods"));
    EXPECT_EQ(window.failures, 0);
}

TEST(Windows, OpeningAFileWhileAnotherIsChangedUsesANewWindow) {
    TempFolder folder;
    {
        QuietWindow writer;
        ASSERT_TRUE(writer.session()->saveAs(folder.file("other")).ok());
    }
    QuietWindow window;
    const SheetId sheet = window.session()->workbook()->sheets().front().id;
    ASSERT_TRUE(window.session()->workbook()->setCell(sheet, CellAddress{0, 0}, "unsaved").ok());
    window.openPath(folder.file("other.ods"));
    EXPECT_TRUE(window.session()->path().isEmpty());  // this window keeps its unsaved work
    EXPECT_TRUE(window.session()->hasUnsavedChanges());
}

}  // namespace
}  // namespace tableur::ui
