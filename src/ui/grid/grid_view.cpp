#include "grid_view.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

#include <QClipboard>
#include <QColor>
#include <QCoreApplication>
#include <QEvent>
#include <QFontMetrics>
#include <QFont>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QPen>
#include <QResizeEvent>
#include <QScrollBar>

#include "grid_geometry.h"

namespace tableur::ui {
namespace {

constexpr int kTextMargin = 4;
const QColor kSelection(0x1f, 0x6f, 0xeb);

const GridPalette kLightPalette{QColor(Qt::white), QColor(0xd0, 0xd0, 0xd0), QColor(0xf0, 0xf0, 0xf0), QColor(Qt::black)};
const GridPalette kDarkPalette{QColor(0x1e, 0x1e, 0x1e), QColor(0x3c, 0x3c, 0x3c), QColor(0x2a, 0x2a, 0x2a),
                               QColor(0xe6, 0xe6, 0xe6)};
const QColor kSelectionTint(0x1f, 0x6f, 0xeb, 40);

QColor colourOf(std::uint32_t rgb) {
    return QColor(static_cast<int>((rgb >> 16) & 0xff), static_cast<int>((rgb >> 8) & 0xff),
                  static_cast<int>(rgb & 0xff));
}

// The font a cell's text is drawn and measured with: the base font with the cell's font properties.
QFont fontFor(const CellStyle& style, QFont base) {
    if (!style.fontFamily.empty()) base.setFamily(QString::fromStdString(style.fontFamily));
    if (style.fontSize != 0) base.setPointSize(style.fontSize);
    base.setBold(style.bold);
    base.setItalic(style.italic);
    base.setUnderline(style.underline);
    base.setStrikeOut(style.strikethrough);
    return base;
}

// Alignment when the style leaves it General: text to the left, numbers to the right, the rest centred.
Qt::Alignment alignmentFor(const CellStyle& style, CellKind kind) {
    switch (style.align) {
        case HorizontalAlign::Left:
            return Qt::AlignLeft;
        case HorizontalAlign::Center:
            return Qt::AlignHCenter;
        case HorizontalAlign::Right:
            return Qt::AlignRight;
        case HorizontalAlign::General:
            break;
    }
    switch (kind) {
        case CellKind::Number:
            return Qt::AlignRight;
        case CellKind::Boolean:
        case CellKind::Error:
            return Qt::AlignHCenter;
        case CellKind::Text:
        case CellKind::Empty:
            return Qt::AlignLeft;
    }
    return Qt::AlignLeft;
}

// Column letters as the engine writes them, for example "AB" for column 27.
QString columnLabel(std::uint16_t column) {
    const std::string a1 = toA1(CellAddress{0, column});
    return QString::fromStdString(a1.substr(0, a1.find_first_of("0123456789")));
}

CellAddress clampedTo(std::int64_t row, std::int64_t column) {
    row = std::clamp<std::int64_t>(row, 0, static_cast<std::int64_t>(kMaxRows) - 1);
    column = std::clamp<std::int64_t>(column, 0, static_cast<std::int64_t>(kMaxColumns) - 1);
    return CellAddress{static_cast<std::uint32_t>(row), static_cast<std::uint16_t>(column)};
}

bool contains(const RangeAddress& area, CellAddress at) {
    return at.row >= area.first.row && at.row <= area.last.row && at.column >= area.first.column &&
           at.column <= area.last.column;
}

}  // namespace

GridView::GridView(QWidget* parent) : QAbstractScrollArea(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    horizontalScrollBar()->setSingleStep(GridGeometry::kCellWidth);
    verticalScrollBar()->setSingleStep(GridGeometry::kCellHeight);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        updateEditorGeometry();
        viewport()->update();
    });
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        updateEditorGeometry();
        viewport()->update();
    });
}

GridView::~GridView() {
    detach();
}

void GridView::attach(Workbook* book, SheetId sheet) {
    detach();
    book_ = book;
    sheet_ = sheet;
    refreshGeometry();
    listener_ = book_->addChangeListener([this](const ChangeSet&) {
        refreshGeometry();
        viewport()->update();
        emit workbookChanged();
    });
    updateScrollBars();
    viewport()->update();
}

// Column widths and row heights can change with any edit, so the layout is read again after each change.
void GridView::refreshGeometry() {
    if (!book_) {
        geometry_ = GridGeometry{};
        return;
    }
    const auto columns = book_->columnWidths(sheet_);
    const auto rows = book_->rowHeights(sheet_);
    // A hidden column or row has zero size; it replaces any custom size it has.
    std::map<std::uint32_t, std::uint32_t> colSizes;
    std::map<std::uint32_t, std::uint32_t> rowSizes;
    if (columns) for (const AxisSize& size : columns.value()) colSizes[size.index] = size.size;
    if (rows) for (const AxisSize& size : rows.value()) rowSizes[size.index] = size.size;
    if (const auto hidden = book_->hiddenColumns(sheet_)) for (std::uint16_t c : hidden.value()) colSizes[c] = 0;
    if (const auto hidden = book_->hiddenRows(sheet_)) for (std::uint32_t r : hidden.value()) rowSizes[r] = 0;
    std::vector<AxisSize> colList;
    std::vector<AxisSize> rowList;
    for (const auto& [index, size] : colSizes) colList.push_back(AxisSize{index, size});
    for (const auto& [index, size] : rowSizes) rowList.push_back(AxisSize{index, size});
    geometry_ = GridGeometry(colList, rowList);
}

bool GridView::isColumnHidden(std::uint16_t column) const {
    return geometry_.columnWidth(column) == 0;
}

bool GridView::isRowHidden(std::uint32_t row) const {
    return geometry_.rowHeight(row) == 0;
}

void GridView::detach() {
    if (editing_) cancelEdit();
    if (book_ && listener_) book_->removeChangeListener(*listener_);
    listener_.reset();
    book_ = nullptr;
    geometry_ = GridGeometry{};
}

RangeAddress GridView::selection() const {
    return RangeAddress{
        CellAddress{std::min(current_.row, anchor_.row), std::min(current_.column, anchor_.column)},
        CellAddress{std::max(current_.row, anchor_.row), std::max(current_.column, anchor_.column)}};
}

void GridView::setCurrentCell(CellAddress at) {
    if (!at.isValid()) return;
    const bool changed = at != current_ || at != anchor_;
    current_ = at;
    anchor_ = at;
    ensureVisible(at);
    if (changed) {
        viewport()->update();
        emit currentCellChanged(at);
    }
}

std::string GridView::cellText(CellAddress at) const {
    if (!book_) return {};
    const auto cell = book_->cell(sheet_, at);
    return cell ? cell.value().text : std::string{};
}

// ---- Selection and scrolling ------------------------------------------------------------------

void GridView::moveCursor(int rowStep, int columnStep, bool extend) {
    CellAddress target = clampedTo(static_cast<std::int64_t>(current_.row) + rowStep,
                                   static_cast<std::int64_t>(current_.column) + columnStep);
    // Hidden rows and columns are skipped in the direction of the move. The bound keeps a long hidden run from
    // stalling the key handler; the cursor then stops on the hidden cell.
    for (int guard = 0; guard < 1000 && (isRowHidden(target.row) || isColumnHidden(target.column)); ++guard) {
        const CellAddress next = clampedTo(static_cast<std::int64_t>(target.row) + rowStep,
                                           static_cast<std::int64_t>(target.column) + columnStep);
        if (next == target) break;  // at the edge of the sheet
        target = next;
    }
    if (extend) {
        extendSelectionTo(target);
    } else {
        setCurrentCell(target);
    }
}

// Moves the cursor and keeps the anchor, so the range runs from the anchor to the cursor.
void GridView::setZoom(double zoom) {
    zoom_ = std::clamp(zoom, kMinZoom, kMaxZoom);
    emit zoomChanged(zoom_);
    updateScrollBars();
    updateEditorGeometry();
    viewport()->update();
}

QPoint GridView::gridPoint(const QPointF& position) const {
    return QPoint(static_cast<int>(std::floor(position.x() / zoom_)), static_cast<int>(std::floor(position.y() / zoom_)));
}

void GridView::setGridlineColour(const QColor& colour) {
    gridlineOverride_ = colour;
    viewport()->update();
}

const GridPalette& GridView::palette() const {
    return darkAppearance_ ? kDarkPalette : kLightPalette;
}

void GridView::setDarkAppearance(bool dark) {
    darkAppearance_ = dark;
    viewport()->update();
}

void GridView::setShowHeaders(bool show) {
    showHeaders_ = show;
    updateScrollBars();
    updateEditorGeometry();
    viewport()->update();
}

void GridView::setShowGridlines(bool show) {
    showGridlines_ = show;
    viewport()->update();
}

void GridView::setShowFormulas(bool show) {
    showFormulas_ = show;
    viewport()->update();
}

void GridView::selectRange(RangeAddress area) {
    setCurrentCell(area.first);
    extendSelectionTo(area.last);
}

void GridView::selectAll() {
    if (!book_) return;
    const CellAddress last{kMaxRows - 1, kMaxColumns - 1};
    const CellAddress first{0, 0};
    if (current_ == first && anchor_ == last) return;
    // The anchor is the far corner and the active cell stays at A1, so the selection covers the whole sheet.
    anchor_ = last;
    current_ = first;
    ensureVisible(first);
    viewport()->update();
    emit currentCellChanged(first);
}

void GridView::extendSelectionTo(CellAddress at) {
    if (at == current_) return;
    const CellAddress anchor = anchor_;
    current_ = at;
    anchor_ = anchor;
    ensureVisible(at);
    viewport()->update();
    emit currentCellChanged(at);
}

void GridView::updateScrollBars() {
    const int availableWidth = std::max(0, static_cast<int>(viewport()->width() / zoom_) - headerWidth());
    const int availableHeight = std::max(0, static_cast<int>(viewport()->height() / zoom_) - headerHeight());
    horizontalScrollBar()->setRange(0, std::max(0, geometry_.contentWidth() - availableWidth));
    horizontalScrollBar()->setPageStep(availableWidth);
    verticalScrollBar()->setRange(0, std::max(0, geometry_.contentHeight() - availableHeight));
    verticalScrollBar()->setPageStep(availableHeight);
}

void GridView::ensureVisible(CellAddress at) {
    const GridGeometry::Rect rect = geometry_.cellRect(at);
    const int availableWidth = static_cast<int>(viewport()->width() / zoom_) - headerWidth();
    const int availableHeight = static_cast<int>(viewport()->height() / zoom_) - headerHeight();
    QScrollBar* h = horizontalScrollBar();
    QScrollBar* v = verticalScrollBar();
    if (rect.x < h->value()) h->setValue(rect.x);
    if (rect.x + rect.width > h->value() + availableWidth) h->setValue(rect.x + rect.width - availableWidth);
    if (rect.y < v->value()) v->setValue(rect.y);
    if (rect.y + rect.height > v->value() + availableHeight) v->setValue(rect.y + rect.height - availableHeight);
}

// ---- Painting ---------------------------------------------------------------------------------

void GridView::paintEvent(QPaintEvent*) {
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), palette().background);
    painter.scale(zoom_, zoom_);

    const int availableWidth = std::max(0, static_cast<int>(viewport()->width() / zoom_) - headerWidth());
    const int availableHeight = std::max(0, static_cast<int>(viewport()->height() / zoom_) - headerHeight());
    const int offsetX = horizontalScrollBar()->value();
    const int offsetY = verticalScrollBar()->value();
    const int firstColumn = static_cast<int>(geometry_.columnAt(offsetX));
    const int lastColumn = static_cast<int>(geometry_.columnAt(static_cast<std::int64_t>(offsetX) + availableWidth));
    const int firstRow = static_cast<int>(geometry_.rowAt(offsetY));
    const int lastRow = static_cast<int>(geometry_.rowAt(static_cast<std::int64_t>(offsetY) + availableHeight));

    painter.save();
    painter.setClipRect(QRect(headerWidth(), headerHeight(), availableWidth, availableHeight));
    paintCells(painter, firstColumn, lastColumn, firstRow, lastRow);
    painter.restore();

    paintHeaders(painter, firstColumn, lastColumn, firstRow, lastRow);

    // While a column or row is being resized, a guide line shows where its edge will be.
    if (resizeKind_ != ResizeKind::None) {
        const int guide = resizePointer_;
        painter.setPen(QPen(kSelection, 1));
        if (resizeKind_ == ResizeKind::Column) {
            painter.drawLine(guide, 0, guide, viewport()->height());
        } else {
            painter.drawLine(0, guide, viewport()->width(), guide);
        }
    }
}

void GridView::paintCells(QPainter& painter, int firstColumn, int lastColumn, int firstRow, int lastRow) const {
    const int offsetX = horizontalScrollBar()->value();
    const int offsetY = verticalScrollBar()->value();
    std::vector<CellView> cells;
    if (book_) {
        const RangeAddress area{CellAddress{static_cast<std::uint32_t>(firstRow), static_cast<std::uint16_t>(firstColumn)},
                                CellAddress{static_cast<std::uint32_t>(lastRow), static_cast<std::uint16_t>(lastColumn)}};
        if (auto read = book_->range(sheet_, area)) cells = std::move(read).value();
    }
    const int columns = lastColumn - firstColumn + 1;
    const RangeAddress selected = selection();

    painter.setPen(gridlineColour());
    for (int row = firstRow; row <= lastRow; ++row) {
        for (int column = firstColumn; column <= lastColumn; ++column) {
            const CellAddress at{static_cast<std::uint32_t>(row), static_cast<std::uint16_t>(column)};
            const GridGeometry::Rect rect = geometry_.cellRect(at);
            const QRect screen(headerWidth() + rect.x - offsetX, headerHeight() + rect.y - offsetY,
                               rect.width, rect.height);
            if (showGridlines_) painter.drawRect(screen.adjusted(0, 0, -1, -1));


            const std::size_t index = static_cast<std::size_t>((row - firstRow) * columns + (column - firstColumn));
            if (!book_ || index >= cells.size()) continue;
            const CellView& cell = cells[index];
            const CellStyle style = book_->style(cell.style);
            if (style.fillColor) painter.fillRect(screen.adjusted(1, 1, 0, 0), colourOf(*style.fillColor));
            if (contains(selected, at)) painter.fillRect(screen.adjusted(1, 1, 0, 0), kSelectionTint);
            if (style.borders != Borders{}) {
                painter.setPen(QPen(palette().text, 1));
                if (style.borders.top) painter.drawLine(screen.topLeft(), screen.topRight());
                if (style.borders.bottom) painter.drawLine(screen.bottomLeft(), screen.bottomRight());
                if (style.borders.left) painter.drawLine(screen.topLeft(), screen.bottomLeft());
                if (style.borders.right) painter.drawLine(screen.topRight(), screen.bottomRight());
                painter.setPen(gridlineColour());
            }

            // With Show Formulas on, a formula cell shows its formula rather than its value.
            const std::string& shown = showFormulas_ && !cell.formula.empty() ? cell.formula : cell.text;
            if (shown.empty()) continue;
            painter.setFont(fontFor(style, painter.font()));
            painter.setPen(style.textColor == 0 ? palette().text : colourOf(style.textColor));
            const Qt::Alignment vertical = style.vertical == VerticalAlign::Top      ? Qt::AlignTop
                                           : style.vertical == VerticalAlign::Bottom ? Qt::AlignBottom
                                                                                      : Qt::AlignVCenter;
            const Qt::Alignment align = alignmentFor(style, cell.kind) | vertical;
            // Wrapped text is clipped to the cell; the row height is fixed, so only the first lines show.
            const Qt::TextFlag layout = style.wrap ? Qt::TextWordWrap : Qt::TextSingleLine;
            painter.drawText(screen.adjusted(kTextMargin, 0, -kTextMargin, 0), align | layout,
                             QString::fromStdString(shown));
            painter.setPen(gridlineColour());
        }
    }

    // The active cell has a heavier outline, when it is on screen.
    if (current_.row >= static_cast<std::uint32_t>(firstRow) && current_.row <= static_cast<std::uint32_t>(lastRow) &&
        current_.column >= firstColumn && current_.column <= lastColumn) {
        const GridGeometry::Rect rect = geometry_.cellRect(current_);
        painter.setPen(QPen(kSelection, 2));
        painter.drawRect(QRect(headerWidth() + rect.x - offsetX, headerHeight() + rect.y - offsetY,
                               rect.width, rect.height).adjusted(1, 1, -2, -2));
    }
}

void GridView::paintHeaders(QPainter& painter, int firstColumn, int lastColumn, int firstRow, int lastRow) const {
    if (!showHeaders_) return;
    const int offsetX = horizontalScrollBar()->value();
    const int offsetY = verticalScrollBar()->value();
    painter.setPen(gridlineColour());

    // The corner and the headers stay in place while the cells scroll.
    painter.fillRect(QRect(0, 0, viewport()->width(), headerHeight()), palette().headerFill);
    painter.fillRect(QRect(0, 0, headerWidth(), viewport()->height()), palette().headerFill);
    for (int column = firstColumn; column <= lastColumn; ++column) {
        const int x = headerWidth() + geometry_.columnLeft(static_cast<std::uint16_t>(column)) - offsetX;
        const QRect cell(x, 0, geometry_.columnWidth(static_cast<std::uint16_t>(column)), headerHeight());
        const bool active = column >= selection().first.column && column <= selection().last.column;
        painter.setPen(active ? kSelection : palette().text);
        painter.drawText(cell, Qt::AlignCenter, columnLabel(static_cast<std::uint16_t>(column)));
    }
    for (int row = firstRow; row <= lastRow; ++row) {
        const int y = headerHeight() + geometry_.rowTop(static_cast<std::uint32_t>(row)) - offsetY;
        const QRect cell(0, y, headerWidth(), geometry_.rowHeight(static_cast<std::uint32_t>(row)));
        const bool active = static_cast<std::uint32_t>(row) >= selection().first.row &&
                            static_cast<std::uint32_t>(row) <= selection().last.row;
        painter.setPen(active ? kSelection : palette().text);
        painter.drawText(cell, Qt::AlignCenter, QString::number(row + 1));
    }
    painter.setPen(gridlineColour());
    painter.drawLine(0, headerHeight(), viewport()->width(), headerHeight());
    painter.drawLine(headerWidth(), 0, headerWidth(), viewport()->height());
}

void GridView::resizeEvent(QResizeEvent* event) {
    QAbstractScrollArea::resizeEvent(event);
    updateScrollBars();
    updateEditorGeometry();
}

// ---- Mouse ------------------------------------------------------------------------------------

namespace {

// The cell under a point of the viewport, or nothing on the headers or outside the sheet.
std::optional<CellAddress> cellUnder(const GridGeometry& geometry, const QPoint& point, int offsetX, int offsetY,
                                     int headerW, int headerH) {
    if (point.x() < headerW || point.y() < headerH) return std::nullopt;
    return geometry.cellAt(point.x() - headerW + offsetX, point.y() - headerH + offsetY);
}

}  // namespace

// Starts a resize when the press is on the edge of a column header or a row header (within a few pixels).
bool GridView::startResize(const QPoint& point) {
    constexpr int kGrip = 4;
    if (!book_) return false;
    const int offsetX = horizontalScrollBar()->value();
    const int offsetY = verticalScrollBar()->value();
    if (point.y() < headerHeight() && point.x() >= headerWidth()) {
        // The edge belongs to the column on its left: near a column's start, that is the previous column.
        const std::int64_t position = point.x() - headerWidth() + offsetX;
        std::uint16_t column = static_cast<std::uint16_t>(geometry_.columnAt(position));
        if (column > 0 && position - geometry_.columnLeft(column) <= kGrip) column = static_cast<std::uint16_t>(column - 1);
        const int edge = headerWidth() + geometry_.columnLeft(column) + geometry_.columnWidth(column) - offsetX;
        if (std::abs(point.x() - edge) > kGrip) return false;
        resizeKind_ = ResizeKind::Column;
        resizeIndex_ = column;
        resizeSize_ = geometry_.columnWidth(column);
        resizeStart_ = point.x();
        resizePointer_ = point.x();
        return true;
    }
    if (point.x() < headerWidth() && point.y() >= headerHeight()) {
        const std::int64_t position = point.y() - headerHeight() + offsetY;
        std::uint32_t row = geometry_.rowAt(position);
        if (row > 0 && position - geometry_.rowTop(row) <= kGrip) row -= 1;
        const int edge = headerHeight() + geometry_.rowTop(row) + geometry_.rowHeight(row) - offsetY;
        if (std::abs(point.y() - edge) > kGrip) return false;
        resizeKind_ = ResizeKind::Row;
        resizeIndex_ = row;
        resizeSize_ = geometry_.rowHeight(row);
        resizeStart_ = point.y();
        resizePointer_ = point.y();
        return true;
    }
    return false;
}

// Sets the size from the drag distance. Sizes outside the allowed range are clamped by the engine's limits.
void GridView::finishResize() {
    const bool columns = resizeKind_ == ResizeKind::Column;
    const int size = std::max(1, resizeSize_ + (resizePointer_ - resizeStart_));
    resizeKind_ = ResizeKind::None;
    viewport()->update();
    // A press on the edge without a move changes nothing, so it writes nothing and adds no undo step.
    if (!book_ || size == resizeSize_) return;
    if (columns) {
        const auto width = static_cast<std::uint32_t>(std::clamp<int>(size, static_cast<int>(kMinColumnWidth), static_cast<int>(kMaxColumnWidth)));
        if (auto set = book_->setColumnWidth(sheet_, static_cast<std::uint16_t>(resizeIndex_), width); !set) {
            emit commandFailed(tr("Column width"), set.error());
        }
    } else {
        const auto height = static_cast<std::uint32_t>(std::clamp<int>(size, static_cast<int>(kMinRowHeight), static_cast<int>(kMaxRowHeight)));
        if (auto set = book_->setRowHeight(sheet_, resizeIndex_, height); !set) {
            emit commandFailed(tr("Row height"), set.error());
        }
    }
}

void GridView::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (editing_ && !commitEdit()) return;
    if (event->button() == Qt::LeftButton && startResize(gridPoint(event->position()))) return;
    const auto cell = cellUnder(geometry_, gridPoint(event->position()), horizontalScrollBar()->value(), verticalScrollBar()->value(), headerWidth(), headerHeight());
    if (!cell) return;
    if (event->modifiers() & Qt::ShiftModifier) {
        extendSelectionTo(*cell);
    } else {
        setCurrentCell(*cell);
    }
    dragging_ = true;
}

void GridView::mouseMoveEvent(QMouseEvent* event) {
    if (resizeKind_ != ResizeKind::None) {
        const QPoint point = gridPoint(event->position());
        resizePointer_ = resizeKind_ == ResizeKind::Column ? point.x() : point.y();
        viewport()->update();
        return;
    }
    if (!dragging_ || !(event->buttons() & Qt::LeftButton)) return;
    const auto cell = cellUnder(geometry_, gridPoint(event->position()), horizontalScrollBar()->value(), verticalScrollBar()->value(), headerWidth(), headerHeight());
    if (cell) extendSelectionTo(*cell);
}

void GridView::mouseReleaseEvent(QMouseEvent*) {
    if (resizeKind_ != ResizeKind::None) {
        finishResize();
        return;
    }
    dragging_ = false;
}

// Padding added to the widest text so it does not touch the grid lines.
constexpr int kTextPadding = 10;

void GridView::autoFitColumn(std::uint16_t column) {
    if (!book_) return;
    const auto rows = book_->rowsWithContent(sheet_, column);
    if (!rows) return;
    int widest = 0;
    for (std::uint32_t row : rows.value()) {
        const auto view = book_->cell(sheet_, CellAddress{row, column});
        if (!view.ok() || view.value().text.empty()) continue;
        const QFontMetrics metrics(fontFor(book_->style(view.value().style), font()));
        widest = std::max(widest, metrics.horizontalAdvance(QString::fromStdString(view.value().text)));
    }
    const int width = widest == 0 ? static_cast<int>(kMinColumnWidth) : widest + kTextPadding;
    if (auto set = book_->setColumnWidth(sheet_, column,
                                         static_cast<std::uint32_t>(std::clamp(width, static_cast<int>(kMinColumnWidth),
                                                                               static_cast<int>(kMaxColumnWidth)))); !set) {
        emit commandFailed(tr("Column width"), set.error());
    }
}

void GridView::autoFitRow(std::uint32_t row) {
    if (!book_) return;
    const auto columns = book_->columnsWithContent(sheet_, row);
    if (!columns) return;
    int tallest = 0;
    for (std::uint16_t column : columns.value()) {
        const auto view = book_->cell(sheet_, CellAddress{row, column});
        if (!view.ok() || view.value().text.empty()) continue;
        const QFontMetrics metrics(fontFor(book_->style(view.value().style), font()));
        // A wrapped cell is as tall as its text at the column's width; other cells need one line.
        const int width = geometry_.columnWidth(column) - kTextPadding;
        const QRect fit = metrics.boundingRect(QRect(0, 0, std::max(1, width), 0),
                                               Qt::TextWordWrap | Qt::AlignLeft, QString::fromStdString(view.value().text));
        tallest = std::max(tallest, fit.height() + 4);
    }
    const int height = tallest == 0 ? static_cast<int>(kDefaultRowHeight) : tallest;
    if (auto set = book_->setRowHeight(sheet_, row,
                                       static_cast<std::uint32_t>(std::clamp(height, static_cast<int>(kMinRowHeight),
                                                                             static_cast<int>(kMaxRowHeight)))); !set) {
        emit commandFailed(tr("Row height"), set.error());
    }
}

void GridView::mouseDoubleClickEvent(QMouseEvent* event) {
    // Double-clicking a header edge fits that column or row to its contents (FR-S11).
    if (event->button() == Qt::LeftButton && startResize(gridPoint(event->position()))) {
        const ResizeKind kind = resizeKind_;
        const std::uint32_t index = resizeIndex_;
        resizeKind_ = ResizeKind::None;
        if (kind == ResizeKind::Column) {
            autoFitColumn(static_cast<std::uint16_t>(index));
        } else {
            autoFitRow(index);
        }
        viewport()->update();
        return;
    }
    const auto cell = cellUnder(geometry_, gridPoint(event->position()), horizontalScrollBar()->value(), verticalScrollBar()->value(), headerWidth(), headerHeight());
    if (!cell) return;
    setCurrentCell(*cell);
    startEditing();
}

// ---- Keyboard ---------------------------------------------------------------------------------

// Tab moves focus between widgets by default. In the grid it moves the cursor, so the key is handled here
// before Qt's focus handling sees it.
bool GridView::event(QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Tab || key == Qt::Key_Backtab) {
            keyPressEvent(static_cast<QKeyEvent*>(event));
            return true;
        }
    }
    return QAbstractScrollArea::event(event);
}

void GridView::keyPressEvent(QKeyEvent* event) {
    // While a cell is being edited, the editor takes the keys. A key the editor does not accept comes back
    // here through Qt's propagation, so it is not sent again.
    if (editing_) {
        if (!forwardingKey_) {
            forwardingKey_ = true;
            QCoreApplication::sendEvent(editor_, event);
            forwardingKey_ = false;
        }
        return;
    }
    const bool extend = event->modifiers() & Qt::ShiftModifier;
    switch (event->key()) {
        case Qt::Key_Left:
            moveCursor(0, -1, extend);
            return;
        case Qt::Key_Right:
            moveCursor(0, 1, extend);
            return;
        case Qt::Key_Up:
            moveCursor(-1, 0, extend);
            return;
        case Qt::Key_Down:
        case Qt::Key_Return:
        case Qt::Key_Enter:
            moveCursor(1, 0, extend);
            return;
        case Qt::Key_Tab:
            moveCursor(0, 1, false);
            return;
        case Qt::Key_Backtab:
            moveCursor(0, -1, false);
            return;
        case Qt::Key_F2:
            startEditing();
            return;
        case Qt::Key_Delete:
        case Qt::Key_Backspace:
            clearSelection();
            return;
        default:
            break;
    }
    // A printable key starts an edit that replaces the cell's content, as in spreadsheets.
    const QString text = event->text();
    const bool printable = !text.isEmpty() && text.at(0).isPrint() &&
                           !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
    if (printable) {
        startEditing(text);
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

// ---- Editing ----------------------------------------------------------------------------------

void GridView::startEditing(std::optional<QString> replacement) {
    if (!book_ || editing_) return;
    if (!editor_) {
        editor_ = new QLineEdit(viewport());
        editor_->setFrame(false);
        editor_->setObjectName("cellEditor");
        editor_->installEventFilter(this);
        connect(editor_, &QLineEdit::textChanged, this, &GridView::editTextChanged);
    }
    editCell_ = current_;
    QString text;
    if (replacement) {
        text = *replacement;
    } else if (const auto cell = book_->cell(sheet_, current_)) {
        text = QString::fromUtf8(cell.value().input.data(), static_cast<qsizetype>(cell.value().input.size()));
    }
    ensureVisible(current_);
    editing_ = true;
    editor_->setText(text);
    editor_->setCursorPosition(text.size());
    updateEditorGeometry();
    editor_->show();
    editor_->setFocus();
    emit editTextChanged(text);
}

void GridView::setEditText(const QString& text) {
    if (!editing_) {
        startEditing(text);
    } else {
        editor_->setText(text);
        editor_->setCursorPosition(text.size());
    }
}

QString GridView::editText() const {
    return editing_ ? editor_->text() : QString();
}

bool GridView::commitEdit() {
    if (!editing_) return true;
    const std::string input = editor_->text().toUtf8().toStdString();
    if (auto written = book_->setCell(sheet_, editCell_, input); !written) {
        reportFailure(tr("Edit cell"), written.error());
        return false;
    }
    finishEditing();
    return true;
}

void GridView::cancelEdit() {
    if (!editing_) return;
    finishEditing();
}

void GridView::finishEditing() {
    editing_ = false;
    editor_->hide();
    setFocus();
    viewport()->update();
    // Tell the window that the cell now shows its stored input, so the formula bar is refreshed.
    emit currentCellChanged(current_);
}

void GridView::updateEditorGeometry() {
    if (!editor_ || !editing_) return;
    const GridGeometry::Rect rect = geometry_.cellRect(editCell_);
    const auto device = [this](int value) { return static_cast<int>(std::lround(value * zoom_)); };
    editor_->setGeometry(device(headerWidth() + rect.x - horizontalScrollBar()->value()),
                         device(headerHeight() + rect.y - verticalScrollBar()->value()), device(rect.width),
                         device(rect.height));
}

// Keys inside the cell editor. Escape cancels. Enter, Tab and the up and down arrows commit and move the
// cursor. The keys are consumed here, so they do not reach the grid.
bool GridView::eventFilter(QObject* watched, QEvent* event) {
    if (watched != editor_ || event->type() != QEvent::KeyPress) return QAbstractScrollArea::eventFilter(watched, event);
    const auto* key = static_cast<QKeyEvent*>(event);
    int rowStep = 0;
    int columnStep = 0;
    switch (key->key()) {
        case Qt::Key_Escape:
            cancelEdit();
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Down:
            rowStep = 1;
            break;
        case Qt::Key_Up:
            rowStep = -1;
            break;
        case Qt::Key_Tab:
            columnStep = 1;
            break;
        case Qt::Key_Backtab:
            columnStep = -1;
            break;
        default:
            return QAbstractScrollArea::eventFilter(watched, event);
    }
    if (commitEdit()) moveCursor(rowStep, columnStep, false);
    return true;
}

// ---- Clipboard and clearing -------------------------------------------------------------------

void GridView::reportFailure(const QString& action, const EngineError& error) {
    emit commandFailed(action, error);
}

void GridView::copySelection() {
    if (editing_) {
        editor_->copy();
        return;
    }
    if (!book_) return;
    auto payload = book_->copy(sheet_, selection());
    if (!payload) {
        reportFailure(tr("Copy"), payload.error());
        return;
    }
    copied_ = std::move(payload).value();
    QGuiApplication::clipboard()->setText(QString::fromUtf8(copied_->text.data(), static_cast<qsizetype>(copied_->text.size())));
}

void GridView::cutSelection() {
    if (editing_) {
        editor_->cut();
        return;
    }
    copySelection();
    clearSelection();
}

void GridView::pasteSpecialAtCursor(PasteMode mode) {
    if (editing_ || !book_) return;
    const QString text = QGuiApplication::clipboard()->text();
    const QString copiedText = copied_ ? QString::fromUtf8(copied_->text.data(), static_cast<qsizetype>(copied_->text.size())) : QString();
    const auto written = (copied_ && text == copiedText)
                             ? book_->pasteSpecial(sheet_, current_, *copied_, mode)
                             : book_->pasteText(sheet_, current_, text.toUtf8().toStdString());
    if (!written) reportFailure(tr("Paste Special"), written.error());
}

void GridView::pasteAtCursor() {
    if (editing_) {
        editor_->paste();
        return;
    }
    if (!book_) return;
    const QString text = QGuiApplication::clipboard()->text();
    // A copy from this application is pasted with its formulas and styles while the system clipboard still
    // holds it. Other text is read as tab-separated values.
    const QString copiedText = copied_ ? QString::fromUtf8(copied_->text.data(), static_cast<qsizetype>(copied_->text.size())) : QString();
    const auto written = (copied_ && text == copiedText)
                             ? book_->paste(sheet_, current_, *copied_)
                             : book_->pasteText(sheet_, current_, text.toUtf8().toStdString());
    if (!written) reportFailure(tr("Paste"), written.error());
}

void GridView::clearSelection() {
    if (editing_) {
        editor_->clear();
        return;
    }
    if (!book_) return;
    if (auto cleared = book_->clearRange(sheet_, selection()); !cleared) reportFailure(tr("Clear"), cleared.error());
}

}  // namespace tableur::ui
