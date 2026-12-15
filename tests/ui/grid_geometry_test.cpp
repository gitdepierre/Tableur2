// The grid's pixel layout, which has no Qt dependency (ADR-0005).
#include "ui/grid/grid_geometry.h"

#include <gtest/gtest.h>

namespace tableur::ui {
namespace {

TEST(GridGeometry, MapsPointsToCells) {
    EXPECT_EQ(GridGeometry::cellAt(0, 0), (CellAddress{0, 0}));
    EXPECT_EQ(GridGeometry::cellAt(GridGeometry::kCellWidth - 1, GridGeometry::kCellHeight - 1), (CellAddress{0, 0}));
    EXPECT_EQ(GridGeometry::cellAt(GridGeometry::kCellWidth, GridGeometry::kCellHeight), (CellAddress{1, 1}));
}

TEST(GridGeometry, RejectsPointsOutsideTheSheet) {
    EXPECT_FALSE(GridGeometry::cellAt(-1, 0).has_value());
    EXPECT_FALSE(GridGeometry::cellAt(0, -1).has_value());
    EXPECT_FALSE(GridGeometry::cellAt(GridGeometry::contentWidth(), 0).has_value());
    EXPECT_FALSE(GridGeometry::cellAt(0, GridGeometry::contentHeight()).has_value());
}

TEST(GridGeometry, CellRectMatchesCellAt) {
    const CellAddress at{2, 3};
    const GridGeometry::Rect rect = GridGeometry::cellRect(at);
    EXPECT_EQ(rect.x, 3 * GridGeometry::kCellWidth);
    EXPECT_EQ(rect.y, 2 * GridGeometry::kCellHeight);
    EXPECT_EQ(GridGeometry::cellAt(rect.x, rect.y), at);
}

TEST(GridGeometry, ContentFitsTheSheetLimits) {
    EXPECT_EQ(GridGeometry::cellAt(GridGeometry::contentWidth() - 1, GridGeometry::contentHeight() - 1),
              (CellAddress{kMaxRows - 1, static_cast<std::uint16_t>(kMaxColumns - 1)}));
}

}  // namespace
}  // namespace tableur::ui
