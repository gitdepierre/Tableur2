#pragma once

#include <optional>

#include <QAbstractScrollArea>

class QPainter;

#include "tableur/engine/address.h"
#include "tableur/engine/workbook.h"

namespace tableur::ui {

// The spreadsheet grid. It paints the visible cells of one sheet and reads them from the engine through
// the public API (ADR-0005, ADR-0018). It repaints when the engine reports a change.
class GridView : public QAbstractScrollArea {
    Q_OBJECT

public:
    explicit GridView(QWidget* parent = nullptr);
    ~GridView() override;

    // Shows a sheet of a workbook. Any previous workbook is detached first. The workbook must outlive
    // the attachment, or detach() must be called before it is destroyed.
    void attach(Workbook* book, SheetId sheet);
    void detach();

    CellAddress currentCell() const { return current_; }
    void setCurrentCell(CellAddress at);

    // The text the engine shows for a cell, or empty when there is no sheet.
    std::string cellText(CellAddress at) const;

signals:
    void currentCellChanged(CellAddress at);
    // The workbook changed, through this sheet or any other. The window updates its commands from it.
    void workbookChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void updateScrollBars();
    void ensureVisible(CellAddress at);
    void paintHeaders(QPainter& painter, int firstColumn, int lastColumn, int firstRow, int lastRow) const;
    void paintCells(QPainter& painter, int firstColumn, int lastColumn, int firstRow, int lastRow) const;

    Workbook* book_ = nullptr;
    SheetId sheet_;
    std::optional<ListenerId> listener_;
    CellAddress current_;
};

}  // namespace tableur::ui
