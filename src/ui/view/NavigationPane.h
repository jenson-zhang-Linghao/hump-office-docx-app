#pragma once

#include "editor/PagedEditor.h"

#include <QTimer>
#include <QWidget>

class QLabel;
class QLineEdit;
class QListView;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;

class NavigationPane final : public QWidget
{
    Q_OBJECT

public:
    explicit NavigationPane(PagedEditor &editor, QWidget *parent = nullptr);

    bool isOpen() const;
    void setOpen(bool open);
    void showHeadings();
    void beginSearch(const QString &selection = {});
    QSize sizeHint() const override;

signals:
    void openChanged(bool open);

private:
    class PageList;
    class ResultList;
    enum Tab { Headings, Pages, Results };

    PagedEditor &m_editor;
    QLineEdit *m_query;
    QTabWidget *m_tabs;
    QTreeWidget *m_outline;
    QLabel *m_outlineEmpty;
    QListView *m_pages;
    QSpinBox *m_pageInput;
    QListView *m_results;
    QLabel *m_resultCount;
    QPushButton *m_previous;
    QPushButton *m_next;
    PageList *m_pageModel;
    ResultList *m_resultModel;
    QList<QPair<QTextBlock, QTreeWidgetItem *>> m_headings;
    QTimer m_refreshTimer;
    QTimer m_searchTimer;
    int m_result = -1;
    int m_resultRevision = -1;
    Tab m_browseTab = Headings;
    bool m_dirty = true;

    void refresh();
    void rebuildHeadings();
    void updatePosition();
    void search();
    void selectResult(int row);
    void resetDocument();
};
