#pragma once

#include <QElapsedTimer>
#include <QStatusBar>
#include <QTimer>

class QLabel;
class PagedEditor;
class QSlider;
class QToolButton;

class DocumentStatusBar final : public QStatusBar
{
    Q_OBJECT

public:
    explicit DocumentStatusBar(PagedEditor &editor, QWidget *parent);
    void setNotice(const QString &text);

signals:
    void easterEggRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    PagedEditor &m_editor;
    QLabel *m_page;
    QLabel *m_characters;
    QLabel *m_notice;
    QSlider *m_zoom;
    QToolButton *m_zoomOut;
    QToolButton *m_zoomIn;
    QToolButton *m_zoomReset;
    QTimer m_countTimer;
    QTimer m_zoomTimer;
    QElapsedTimer m_pageClickTime;
    int m_pageClickCount = 0;

    void applyZoom(int zoom);
    void syncView(int page, int totalPages, int zoom);
    void syncCount();
};
