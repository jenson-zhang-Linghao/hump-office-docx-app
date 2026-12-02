#include "ui/window/MainWindow.h"

#include <QApplication>
#include <QFileOpenEvent>
#include <QIcon>
#include <QPointer>
#include <utility>

namespace {

class WordApplication final : public QApplication
{
public:
    using QApplication::QApplication;

    void setWindow(MainWindow &window)
    {
        m_window = &window;
        if (!m_pendingFile.isEmpty())
            window.openPath(std::exchange(m_pendingFile, {}));
        else if (arguments().size() > 1)
            window.openPath(arguments().at(1));
    }

protected:
    bool event(QEvent *event) override
    {
        if (event->type() != QEvent::FileOpen)
            return QApplication::event(event);
        const auto path = static_cast<QFileOpenEvent *>(event)->file();
        if (path.isEmpty())
            return QApplication::event(event);
        if (m_window)
            m_window->openPath(path);
        else
            m_pendingFile = path;
        return true;
    }

private:
    QPointer<MainWindow> m_window;
    QString m_pendingFile;
};

}

// HumpWord 桌面程序入口，张劲涛（zhangjintao）。
int main(int argc, char *argv[])
{
    WordApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("HumpWord"));
    app.setApplicationDisplayName(QStringLiteral("HumpWord"));
    app.setApplicationVersion(QStringLiteral(HUMPWORD_VERSION));
    app.setOrganizationName(QStringLiteral("humpk-office"));
    app.setWindowIcon(QIcon(QStringLiteral(":/app/HumpWord.png")));

    MainWindow window;
    window.show();
    app.setWindow(window);
    return app.exec();
}
