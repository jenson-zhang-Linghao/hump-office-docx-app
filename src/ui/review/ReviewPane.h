#pragma once

#include <QTextCursor>
#include <QTimer>
#include <QWidget>

class QLabel;
class QListWidget;
class PagedEditor;
class QPlainTextEdit;
class QPushButton;
class QSpacerItem;

class ReviewPane final : public QWidget
{
    Q_OBJECT

public:
    ReviewPane(PagedEditor &editor, QWidget *parent = nullptr);
    bool isOpen() const;
    void setOpen(bool open);
    bool hasDraft() const;
    void beginDraft();
    QSize sizeHint() const override;

signals:
    void openChanged(bool open);
    void draftChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void refresh();
    void createDraftCard();
    void submitDraft();
    void closeDraft();
    void placeDraft();
    QTextCursor draftRange() const;

    PagedEditor &m_editor;
    QWidget *m_header;
    QListWidget *m_comments;
    QLabel *m_empty;
    QWidget *m_draftCard;
    QPlainTextEdit *m_draftText;
    QLabel *m_draftError;
    QPushButton *m_submit;
    QSpacerItem *m_draftOffset;
    QTextCursor m_draftStart;
    QTextCursor m_draftEnd;
    QTimer m_refresh;
    int m_documentRevision = -1;
};
