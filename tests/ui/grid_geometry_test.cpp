// The grid's pixel layout, which has no Qt dependency (ADR-0005).
#include "ui/grid/grid_geometry.h"

#include <gtest/gtest.h>

namespace tableur::ui {
namespace {

TEST(GridGeometry, MapsPointsToCells) {
    const GridGeometry geo;
    EXPECT_EQ(geo.cellAt(0, 0), (CellAddress{0, 0}));
    EXPECT_EQ(geo.cellAt(GridGeometry::kCellWidth - 1, GridGeometry::kCellHeight - 1), (CellAddress{0, 0}));
    EXPECT_EQ(geo.cellAt(GridGeometry::kCellWidth, GridGeometry::kCellHeight), (CellAddress{1, 1}));
}

TEST(GridGeometry, RejectsPointsOutsideTheSheet) {
    const GridGeometry geo;
    EXPECT_FALSE(geo.cellAt(-1, 0).has_value());
    EXPECT_FALSE(geo.cellAt(0, -1).has_value());
    EXPECT_FALSE(geo.cellAt(geo.contentWidth(), 0).has_value());
    EXPECT_FALSE(geo.cellAt(0, geo.contentHeight()).has_value());
}

TEST(GridGeometry, CellRectMatchesCellAt) {
    const GridGeometry geo;
    const CellAddress at{2, 3};
    const GridGeometry::Rect rect = geo.cellRect(at);
    EXPECT_EQ(rect.x, 3 * GridGeometry::kCellWidth);
    EXPECT_EQ(rect.y, 2 * GridGeometry::kCellHeight);
    EXPECT_EQ(geo.cellAt(rect.x, rect.y), at);
}

TEST(GridGeometry, ContentFitsTheSheetLimits) {
    const GridGeometry geo;
    EXPECT_EQ(geo.cellAt(geo.contentWidth() - 1, geo.contentHeight() - 1),
              (CellAddress{kMaxRows - 1, static_cast<std::uint16_t>(kMaxColumns - 1)}));
}

}  // namespace
}  // namespace tableur::ui

namespace tableur::ui {
namespace {

TEST(GridGeometryCustomSizes, PositionsFollowTheCustomSizes) {
    // Column 1 is 200 wide and row 2 is 60 high; everything else is the default.
    const GridGeometry geo({AxisSize{1, 200}}, {AxisSize{2, 60}});
    EXPECT_EQ(geo.columnLeft(0), 0);
    EXPECT_EQ(geo.columnLeft(1), GridGeometry::kCellWidth);
    EXPECT_EQ(geo.columnLeft(2), GridGeometry::kCellWidth + 200);
    EXPECT_EQ(geo.columnLeft(3), GridGeometry::kCellWidth + 200 + GridGeometry::kCellWidth);
    EXPECT_EQ(geo.rowTop(2), 2 * GridGeometry::kCellHeight);
    EXPECT_EQ(geo.rowTop(3), 2 * GridGeometry::kCellHeight + 60);
    EXPECT_EQ(geo.columnWidth(1), 200);
    EXPECT_EQ(geo.rowHeight(2), 60);
}

TEST(GridGeometryCustomSizes, HitTestingFollowsTheCustomSizes) {
    const GridGeometry geo({AxisSize{1, 200}}, {AxisSize{2, 60}});
    EXPECT_EQ(geo.cellAt(GridGeometry::kCellWidth + 199, 0), (CellAddress{0, 1}));
    EXPECT_EQ(geo.cellAt(GridGeometry::kCellWidth + 200, 0), (CellAddress{0, 2}));
    EXPECT_EQ(geo.cellAt(0, 2 * GridGeometry::kCellHeight + 59), (CellAddress{2, 0}));
    EXPECT_EQ(geo.cellAt(0, 2 * GridGeometry::kCellHeight + 60), (CellAddress{3, 0}));
}

TEST(GridGeometryCustomSizes, ContentSizeIncludesTheCustomSizes) {
    const GridGeometry geo({AxisSize{1, 200}}, {});
    EXPECT_EQ(geo.contentWidth(), static_cast<int>(kMaxColumns) * GridGeometry::kCellWidth + (200 - GridGeometry::kCellWidth));
    EXPECT_EQ(geo.contentHeight(), static_cast<int>(kMaxRows) * GridGeometry::kCellHeight);
}

}  // namespace
}  // namespace tableur::ui
