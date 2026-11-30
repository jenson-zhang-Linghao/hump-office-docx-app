#include "ui/window/MainWindow.h"

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("HumpWord"));
    app.setApplicationDisplayName(QStringLiteral("HumpWord"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setOrganizationName(QStringLiteral("humpk-office"));

    MainWindow window;
    window.show();
    const auto arguments = app.arguments();
    if (arguments.size() > 1)
        window.openPath(arguments.at(1));
    return app.exec();
}
