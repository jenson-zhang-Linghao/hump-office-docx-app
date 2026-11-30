#pragma once

#include <QStatusBar>
#include <QTimer>

class QLabel;
class PagedEditor;
class QSlider;
class QToolButton;

class DocumentStatusBar final : public QStatusBar
{
public:
    explicit DocumentStatusBar(PagedEditor &editor, QWidget *parent);
    void setNotice(const QString &text);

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

    void applyZoom(int zoom);
    void syncView(int page, int totalPages, int zoom);
    void syncCount();
};
