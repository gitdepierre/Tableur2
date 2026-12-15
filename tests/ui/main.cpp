// Runs the UI tests on an offscreen Qt platform, so they need no display (QT_QPA_PLATFORM=offscreen).
#include <QApplication>
#include <QByteArray>
#include <QtGlobal>

#include <gtest/gtest.h>

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", QByteArray("offscreen"));
    testing::InitGoogleTest(&argc, argv);
    QApplication app(argc, argv);
    return RUN_ALL_TESTS();
}
