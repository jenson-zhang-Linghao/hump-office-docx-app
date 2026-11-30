#pragma once

#include <QWidget>

class PagedEditor;

class DocumentRulers final : public QWidget
{
public:
    DocumentRulers(PagedEditor &editor, QWidget *parent);
    void setRulersVisible(bool visible);

private:
    QWidget *m_horizontal;
    QWidget *m_vertical;
    QWidget *m_corner;
};
