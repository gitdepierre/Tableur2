// Runs the UI tests on an offscreen Qt platform, so they need no display (QT_QPA_PLATFORM=offscreen).
#include <QApplication>
#include <QCoreApplication>
#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <gtest/gtest.h>

int main(int argc, char* argv[]) {
    qputenv("QT_QPA_PLATFORM", QByteArray("offscreen"));
    testing::InitGoogleTest(&argc, argv);
    QApplication app(argc, argv);
    // Settings written by the tests (recent files) go to a separate place from the user's own settings.
    QCoreApplication::setOrganizationName(QStringLiteral("TableurTests"));
    QCoreApplication::setApplicationName(QStringLiteral("TableurTests"));
    return RUN_ALL_TESTS();
}
