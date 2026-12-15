#include "grid_view.h"

#include <algorithm>

#include <QColor>
#include <QFont>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPen>
#include <QResizeEvent>
#include <QScrollBar>

#include "grid_geometry.h"

namespace tableur::ui {
namespace {

constexpr int kTextMargin = 4;
const QColor kGridLine(0xd0, 0xd0, 0xd0);
const QColor kHeaderFill(0xf0, 0xf0, 0xf0);
const QColor kSelection(0x1f, 0x6f, 0xeb);

QColor colourOf(std::uint32_t rgb) {
    return QColor(static_cast<int>((rgb >> 16) & 0xff), static_cast<int>((rgb >> 8) & 0xff),
                  static_cast<int>(rgb & 0xff));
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

}  // namespace

GridView::GridView(QWidget* parent) : QAbstractScrollArea(parent) {
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    horizontalScrollBar()->setSingleStep(GridGeometry::kCellWidth);
    verticalScrollBar()->setSingleStep(GridGeometry::kCellHeight);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, viewport(), qOverload<>(&QWidget::update));
    connect(verticalScrollBar(), &QScrollBar::valueChanged, viewport(), qOverload<>(&QWidget::update));
}

GridView::~GridView() {
    detach();
}

void GridView::attach(Workbook* book, SheetId sheet) {
    detach();
    book_ = book;
    sheet_ = sheet;
    listener_ = book_->addChangeListener([this](const ChangeSet&) {
        viewport()->update();
        emit workbookChanged();
    });
    updateScrollBars();
    viewport()->update();
}

void GridView::detach() {
    if (book_ && listener_) book_->removeChangeListener(*listener_);
    listener_.reset();
    book_ = nullptr;
}

void GridView::setCurrentCell(CellAddress at) {
    if (!at.isValid() || at == current_) return;
    current_ = at;
    ensureVisible(at);
    viewport()->update();
    emit currentCellChanged(at);
}

std::string GridView::cellText(CellAddress at) const {
    if (!book_) return {};
    const auto cell = book_->cell(sheet_, at);
    return cell ? cell.value().text : std::string{};
}

void GridView::updateScrollBars() {
    const int availableWidth = std::max(0, viewport()->width() - GridGeometry::kHeaderWidth);
    const int availableHeight = std::max(0, viewport()->height() - GridGeometry::kHeaderHeight);
    horizontalScrollBar()->setRange(0, std::max(0, GridGeometry::contentWidth() - availableWidth));
    horizontalScrollBar()->setPageStep(availableWidth);
    verticalScrollBar()->setRange(0, std::max(0, GridGeometry::contentHeight() - availableHeight));
    verticalScrollBar()->setPageStep(availableHeight);
}

void GridView::ensureVisible(CellAddress at) {
    const GridGeometry::Rect rect = GridGeometry::cellRect(at);
    const int availableWidth = viewport()->width() - GridGeometry::kHeaderWidth;
    const int availableHeight = viewport()->height() - GridGeometry::kHeaderHeight;
    QScrollBar* h = horizontalScrollBar();
    QScrollBar* v = verticalScrollBar();
    if (rect.x < h->value()) h->setValue(rect.x);
    if (rect.x + rect.width > h->value() + availableWidth) h->setValue(rect.x + rect.width - availableWidth);
    if (rect.y < v->value()) v->setValue(rect.y);
    if (rect.y + rect.height > v->value() + availableHeight) v->setValue(rect.y + rect.height - availableHeight);
}

void GridView::paintEvent(QPaintEvent*) {
    QPainter painter(viewport());
    painter.fillRect(viewport()->rect(), Qt::white);

    const int availableWidth = std::max(0, viewport()->width() - GridGeometry::kHeaderWidth);
    const int availableHeight = std::max(0, viewport()->height() - GridGeometry::kHeaderHeight);
    const int offsetX = horizontalScrollBar()->value();
    const int offsetY = verticalScrollBar()->value();
    const int firstColumn = offsetX / GridGeometry::kCellWidth;
    const int lastColumn = std::min<int>(kMaxColumns - 1, (offsetX + availableWidth) / GridGeometry::kCellWidth);
    const int firstRow = offsetY / GridGeometry::kCellHeight;
    const int lastRow = std::min<int>(static_cast<int>(kMaxRows) - 1, (offsetY + availableHeight) / GridGeometry::kCellHeight);

    painter.save();
    painter.setClipRect(QRect(GridGeometry::kHeaderWidth, GridGeometry::kHeaderHeight, availableWidth, availableHeight));
    paintCells(painter, firstColumn, lastColumn, firstRow, lastRow);
    painter.restore();

    paintHeaders(painter, firstColumn, lastColumn, firstRow, lastRow);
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

    painter.setPen(kGridLine);
    for (int row = firstRow; row <= lastRow; ++row) {
        for (int column = firstColumn; column <= lastColumn; ++column) {
            const GridGeometry::Rect rect = GridGeometry::cellRect(CellAddress{static_cast<std::uint32_t>(row), static_cast<std::uint16_t>(column)});
            const QRect screen(GridGeometry::kHeaderWidth + rect.x - offsetX, GridGeometry::kHeaderHeight + rect.y - offsetY,
                               rect.width, rect.height);
            painter.drawRect(screen.adjusted(0, 0, -1, -1));

            const std::size_t index = static_cast<std::size_t>((row - firstRow) * columns + (column - firstColumn));
            if (!book_ || index >= cells.size()) continue;
            const CellView& cell = cells[index];
            const CellStyle style = book_->style(cell.style);
            if (style.fillColor) painter.fillRect(screen.adjusted(1, 1, 0, 0), colourOf(*style.fillColor));

            if (cell.text.empty()) continue;
            QFont font = painter.font();
            font.setBold(style.bold);
            font.setItalic(style.italic);
            painter.setFont(font);
            painter.setPen(colourOf(style.textColor));
            const Qt::Alignment align = alignmentFor(style, cell.kind) | Qt::AlignVCenter;
            painter.drawText(screen.adjusted(kTextMargin, 0, -kTextMargin, 0), align | Qt::TextSingleLine,
                             QString::fromStdString(cell.text));
            painter.setPen(kGridLine);
        }
    }

    // The current cell has a heavier outline, when it is on screen.
    if (current_.row >= static_cast<std::uint32_t>(firstRow) && current_.row <= static_cast<std::uint32_t>(lastRow) &&
        current_.column >= firstColumn && current_.column <= lastColumn) {
        const GridGeometry::Rect rect = GridGeometry::cellRect(current_);
        painter.setPen(QPen(kSelection, 2));
        painter.drawRect(QRect(GridGeometry::kHeaderWidth + rect.x - offsetX, GridGeometry::kHeaderHeight + rect.y - offsetY,
                               rect.width, rect.height).adjusted(1, 1, -2, -2));
    }
}

void GridView::paintHeaders(QPainter& painter, int firstColumn, int lastColumn, int firstRow, int lastRow) const {
    const int offsetX = horizontalScrollBar()->value();
    const int offsetY = verticalScrollBar()->value();
    painter.setPen(kGridLine);

    // Corner and column letters, which move with the horizontal scroll only.
    painter.fillRect(QRect(0, 0, viewport()->width(), GridGeometry::kHeaderHeight), kHeaderFill);
    painter.fillRect(QRect(0, 0, GridGeometry::kHeaderWidth, viewport()->height()), kHeaderFill);
    for (int column = firstColumn; column <= lastColumn; ++column) {
        const int x = GridGeometry::kHeaderWidth + GridGeometry::columnLeft(static_cast<std::uint16_t>(column)) - offsetX;
        const QRect cell(x, 0, GridGeometry::kCellWidth, GridGeometry::kHeaderHeight);
        painter.setPen(column == current_.column ? kSelection : Qt::black);
        painter.drawText(cell, Qt::AlignCenter, columnLabel(static_cast<std::uint16_t>(column)));
    }
    for (int row = firstRow; row <= lastRow; ++row) {
        const int y = GridGeometry::kHeaderHeight + GridGeometry::rowTop(static_cast<std::uint32_t>(row)) - offsetY;
        const QRect cell(0, y, GridGeometry::kHeaderWidth, GridGeometry::kCellHeight);
        painter.setPen(static_cast<std::uint32_t>(row) == current_.row ? kSelection : Qt::black);
        painter.drawText(cell, Qt::AlignCenter, QString::number(row + 1));
    }
    painter.setPen(kGridLine);
    painter.drawLine(0, GridGeometry::kHeaderHeight, viewport()->width(), GridGeometry::kHeaderHeight);
    painter.drawLine(GridGeometry::kHeaderWidth, 0, GridGeometry::kHeaderWidth, viewport()->height());
}

void GridView::resizeEvent(QResizeEvent* event) {
    QAbstractScrollArea::resizeEvent(event);
    updateScrollBars();
}

void GridView::mousePressEvent(QMouseEvent* event) {
    const QPoint point = event->position().toPoint();
    if (point.x() < GridGeometry::kHeaderWidth || point.y() < GridGeometry::kHeaderHeight) return;
    const int x = point.x() - GridGeometry::kHeaderWidth + horizontalScrollBar()->value();
    const int y = point.y() - GridGeometry::kHeaderHeight + verticalScrollBar()->value();
    if (const auto cell = GridGeometry::cellAt(x, y)) setCurrentCell(*cell);
    setFocus();
}

void GridView::keyPressEvent(QKeyEvent* event) {
    std::uint32_t row = current_.row;
    int column = current_.column;
    switch (event->key()) {
        case Qt::Key_Left:
            column = std::max(0, column - 1);
            break;
        case Qt::Key_Right:
            column = std::min<int>(kMaxColumns - 1, column + 1);
            break;
        case Qt::Key_Up:
            row = row > 0 ? row - 1 : 0;
            break;
        case Qt::Key_Down:
        case Qt::Key_Return:
        case Qt::Key_Enter:
            row = std::min<std::uint32_t>(kMaxRows - 1, row + 1);
            break;
        default:
            QAbstractScrollArea::keyPressEvent(event);
            return;
    }
    setCurrentCell(CellAddress{row, static_cast<std::uint16_t>(column)});
}

}  // namespace tableur::ui
