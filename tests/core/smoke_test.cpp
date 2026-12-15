#include "tableur/engine/version.h"

#include <gtest/gtest.h>

TEST(EngineSmoke, ReportsVersion) {
    EXPECT_EQ(tableur::engineVersion(), "0.1.0");
}
