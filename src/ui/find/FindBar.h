#pragma once

#include <QWidget>

class PagedEditor;
class QCheckBox;
class QLabel;
class QLineEdit;

class FindBar final : public QWidget
{
public:
    FindBar(PagedEditor &editor, QWidget *parent);
    void begin(bool replace);

private:
    PagedEditor &m_editor;
    QLineEdit *m_query;
    QLineEdit *m_replacement;
    QWidget *m_replaceRow;
    QCheckBox *m_matchCase;
    QCheckBox *m_wholeWords;
    QLabel *m_feedback;
};
