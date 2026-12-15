#pragma once

#include <cstdint>
#include <optional>

#include <QAbstractScrollArea>
#include <QColor>
#include <QString>

#include "tableur/engine/address.h"
#include "tableur/engine/result.h"
#include "tableur/engine/workbook.h"
#include "grid_geometry.h"

class QLineEdit;

namespace tableur::ui {

// The spreadsheet grid. It paints the visible cells of one sheet and reads them from the engine through the
// public API (ADR-0005, ADR-0018). It selects ranges, edits cells in place, and copies and pastes. It
// repaints when the engine reports a change.
// Colours of the grid in each appearance (View > Dark Appearance, FR-U04).
struct GridPalette {
    QColor background;
    QColor gridLine;
    QColor headerFill;
    QColor text;  // the default text colour, and the header labels
};

class GridView : public QAbstractScrollArea {
    Q_OBJECT

public:
    explicit GridView(QWidget* parent = nullptr);
    ~GridView() override;

    // Shows a sheet of a workbook. Any previous workbook is detached first. The workbook must outlive
    // the attachment, or detach() must be called before it is destroyed.
    void attach(Workbook* book, SheetId sheet);
    void detach();

    // The active cell (the one the cursor is on) and the selected range that contains it.
    CellAddress currentCell() const { return current_; }
    RangeAddress selection() const;
    void setCurrentCell(CellAddress at);  // selects one cell

    // The text the engine shows for a cell, or empty when there is no sheet.
    std::string cellText(CellAddress at) const;

    // Editing. Typing on a selected cell starts an edit, F2 or a double click edits the current content.
    bool isEditing() const { return editing_; }
    void startEditing(std::optional<QString> replacement = std::nullopt);
    void setEditText(const QString& text);  // from the formula bar
    QString editText() const;
    // Writes the edit to the engine. Returns false, and keeps the edit open, when the engine refuses it.
    bool commitEdit();
    void cancelEdit();

    // Clipboard and clearing. The selection is copied as text for other applications, and as cells with
    // formulas and styles for paste inside the application (FR-E05).
    void copySelection();
    void cutSelection();
    void pasteAtCursor();
    // Paste Special (FR-E06): values, formulas or formats of the copied cells. Other text is pasted as values.
    void pasteSpecialAtCursor(PasteMode mode);
    void clearSelection();
    // Selects every cell of the sheet. The active cell stays where it was, as in spreadsheets.
    void selectAll();
    // View options (FR-U04). Formulas are shown instead of values; gridlines can be hidden.
    void setShowGridlines(bool show);
    // Light or dark colours for the grid (View > Dark Appearance, FR-U04). Cells whose text colour is the default
    // black show the palette's text colour instead.
    void setDarkAppearance(bool dark);
    bool darkAppearance() const { return darkAppearance_; }
    // The gridline colour chosen by the user (View > Gridline Colour). An invalid colour restores the palette's.
    void setGridlineColour(const QColor& colour);
    QColor gridlineColour() const { return gridlineOverride_.isValid() ? gridlineOverride_ : palette().gridLine; }
    // The row and column headers (View > Show Headers). Hidden headers take no space; the grid starts at the edge.
    void setShowHeaders(bool show);
    bool showHeaders() const { return showHeaders_; }
    int headerWidth() const { return showHeaders_ ? GridGeometry::kHeaderWidth : 0; }
    int headerHeight() const { return showHeaders_ ? GridGeometry::kHeaderHeight : 0; }
    // Zoom from 10% to 400% (FR-P05). The grid is painted scaled; positions are converted back for mouse input.
    static constexpr double kMinZoom = 0.1;
    static constexpr double kMaxZoom = 4.0;
    void setZoom(double zoom);
    double zoom() const { return zoom_; }
    // The width of a column on screen, in pixels at 100% zoom.
    int columnPixelWidth(std::uint16_t column) const { return geometry_.columnWidth(column); }
    void setShowFormulas(bool show);
    // Selects a range, with its first cell as the active cell.
    void selectRange(RangeAddress area);

signals:
    void currentCellChanged(CellAddress at);
    void zoomChanged(double zoom);
    void editTextChanged(const QString& text);
    // A command the engine refused. The window shows it.
    void commandFailed(const QString& action, const tableur::EngineError& error);
    // The workbook changed, through this sheet or any other. The window updates its commands from it.
    void workbookChanged();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateScrollBars();
    // Mouse positions in grid units, which are independent of the zoom factor.
    QPoint gridPoint(const QPointF& position) const;
    double zoom_ = 1.0;
    bool showHeaders_ = true;
    bool darkAppearance_ = false;
    QColor gridlineOverride_;
    const GridPalette& palette() const;
    void ensureVisible(CellAddress at);
    void moveCursor(int rowStep, int columnStep, bool extend);
    void extendSelectionTo(CellAddress at);
    void updateEditorGeometry();
    void finishEditing();
    void paintHeaders(QPainter& painter, int firstColumn, int lastColumn, int firstRow, int lastRow) const;
    void paintCells(QPainter& painter, int firstColumn, int lastColumn, int firstRow, int lastRow) const;
    void reportFailure(const QString& action, const EngineError& error);

    Workbook* book_ = nullptr;
    GridGeometry geometry_;  // the sizes of the attached sheet's columns and rows
    void refreshGeometry();
    bool isColumnHidden(std::uint16_t column) const;
    // Sizes a column or row to its contents. Double-clicking the header edge calls it (FR-S11).
    void autoFitColumn(std::uint16_t column);
    void autoFitRow(std::uint32_t row);
    bool isRowHidden(std::uint32_t row) const;
    bool showGridlines_ = true;
    bool showFormulas_ = false;
    SheetId sheet_;
    std::optional<ListenerId> listener_;
    CellAddress current_;
    CellAddress anchor_;          // the other corner of the selection; equal to current_ when one cell is selected
    // Dragging a column or row edge in the headers to resize it. The new size is set when the mouse is released.
    enum class ResizeKind { None, Column, Row };
    ResizeKind resizeKind_ = ResizeKind::None;
    std::uint32_t resizeIndex_ = 0;
    int resizeStart_ = 0;   // pointer position when the drag started
    int resizeSize_ = 0;    // size when the drag started
    int resizePointer_ = 0; // pointer position now, drawn as a guide line
    bool startResize(const QPoint& point);
    void finishResize();

    bool dragging_ = false;

    bool editing_ = false;
    bool forwardingKey_ = false;  // a key is being passed to the editor; stops the key from looping back
    CellAddress editCell_;
    QLineEdit* editor_ = nullptr;

    // The last copy made inside the application. Pasted as it is while the system clipboard still holds its text.
    std::optional<ClipboardPayload> copied_;
};

}  // namespace tableur::ui
