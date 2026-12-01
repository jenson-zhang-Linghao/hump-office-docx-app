#include "ui/window/MainWindow.h"

#include <QApplication>
#include <QIcon>

// HumpWord 桌面程序入口，张劲涛（zhangjintao）。
int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("HumpWord"));
    app.setApplicationDisplayName(QStringLiteral("HumpWord"));
    app.setApplicationVersion(QStringLiteral("0.1.0"));
    app.setOrganizationName(QStringLiteral("humpk-office"));
    app.setWindowIcon(QIcon(QStringLiteral(":/app/HumpWord.png")));

    MainWindow window;
    window.show();
    const auto arguments = app.arguments();
    if (arguments.size() > 1)
        window.openPath(arguments.at(1));
    return app.exec();
}
