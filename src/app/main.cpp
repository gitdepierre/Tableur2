#include <QApplication>

#include "ui/main_window.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    QApplication::setApplicationName("Tableur");
    QApplication::setOrganizationName("Tableur");

    tableur::ui::MainWindow window;
    window.show();
    window.startRecoveryService();
    return QApplication::exec();
}
