#pragma once

#include <QDockWidget>

class QListWidget;
class PagedEditor;
class QPushButton;

class SelectionPane final : public QDockWidget
{
public:
    explicit SelectionPane(PagedEditor &editor, QWidget *parent);

private:
    void refresh();

    PagedEditor &m_editor;
    QListWidget *m_items;
    QPushButton *m_raise;
    QPushButton *m_lower;
};
