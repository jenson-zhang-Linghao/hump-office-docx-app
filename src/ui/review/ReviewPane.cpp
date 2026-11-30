#include "ui/review/ReviewPane.h"
#include "editor/PagedEditor.h"

#include <QDateTime>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

ReviewPane::ReviewPane(PagedEditor &editor, QWidget *parent) : QWidget(parent), m_editor(editor)
{
    setObjectName(u"reviewCommentsPane"_s);
    setAccessibleName(u"文档批注"_s);
    setMinimumWidth(190);
    setMaximumWidth(420);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(9, 8, 9, 8);
    layout->setSpacing(6);
    m_header = new QWidget(this);
    m_header->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto *header = new QHBoxLayout(m_header);
    header->setContentsMargins(0, 0, 0, 0);
    header->addWidget(new QLabel(u"批注"_s, m_header), 1);
    auto *close = new QPushButton(u"×"_s, this);
    close->setFixedWidth(26);
    close->setAccessibleName(u"关闭批注窗格"_s);
    close->setToolTip(u"关闭批注窗格"_s);
    header->addWidget(close);
    layout->addWidget(m_header);
    createDraftCard();

    m_comments = new QListWidget(this);
    m_comments->setObjectName(u"reviewCommentsList"_s);
    m_comments->setAccessibleName(u"批注列表"_s);
    m_comments->setWordWrap(true);
    m_comments->setSpacing(3);
    layout->addWidget(m_comments, 1);
    m_empty = new QLabel(u"当前文档没有批注。"_s, this);
    m_empty->setAlignment(Qt::AlignTop);
    layout->addWidget(m_empty, 1);
    layout->addStretch();

    setAttribute(Qt::WA_StyledBackground);
    setStyleSheet(uR"(
        #reviewCommentsPane { background: #f7f9fc; color: #24384e; }
        #reviewCommentsList { background: transparent; border: 0; }
        #reviewCommentsList::item { background: white; border: 1px solid #d6e0eb; border-radius: 5px; padding: 8px; }
        #reviewCommentsList::item:selected { background: #e5f0fc; border-color: #84aeda; color: #17385e; }
        #reviewCommentDraft { background: white; border: 1px solid #c4d3e3; border-left: 3px solid #356baa; border-radius: 5px; }
        #reviewCommentDraftHeader { color: #24384e; font-weight: 600; }
        #reviewCommentDraftText { background: white; color: #172337; border: 1px solid #b9c7d6; border-radius: 4px; padding: 4px; }
        #reviewCommentDraftText:focus { border-color: #5583bd; }
        #reviewCommentDraftSubmit { background: #2b579a; color: white; border: 0; border-radius: 4px; padding: 5px 9px; }
        #reviewCommentDraftSubmit:disabled { background: #edf1f5; color: #526274; }
        #reviewCommentDraftError { color: #9c321e; }
    )"_s);
    connect(close, &QPushButton::clicked, this, [this] {
        setOpen(false);
        m_editor.setFocus();
    });
    const auto reveal = [this](QListWidgetItem *item) { m_editor.revealComment(item->data(Qt::UserRole).toInt()); };
    connect(m_comments, &QListWidget::itemClicked, this, reveal);
    connect(m_comments, &QListWidget::itemActivated, this, reveal);
    m_refresh.setSingleShot(true);
    connect(&m_refresh, &QTimer::timeout, this, &ReviewPane::refresh);
    connect(&editor.document(), &QTextDocument::contentsChanged, this, [this] {
        if (isOpen())
            m_refresh.start(120);
    });
    connect(&editor, &PagedEditor::editorStateChanged, this, [this] {
        if (isOpen() && !m_refresh.isActive())
            m_refresh.start(0);
    });
    connect(&editor, &PagedEditor::viewGeometryChanged, this, &ReviewPane::placeDraft);
    connect(&editor, &PagedEditor::documentLoaded, this, [this] {
        closeDraft();
        m_documentRevision = -1;
        refresh();
    });
    hide();
}

QSize ReviewPane::sizeHint() const { return {245, 350}; }

bool ReviewPane::isOpen() const { return !isHidden(); }

void ReviewPane::setOpen(bool open)
{
    if (isOpen() == open)
        return;
    setVisible(open);
    m_editor.setCommentsVisible(open);
    if (open) {
        refresh();
    } else {
        m_refresh.stop();
        m_editor.setCommentDraftRange({});
    }
    emit openChanged(open);
}

bool ReviewPane::hasDraft() const
{
    return !m_draftStart.isNull();
}

void ReviewPane::createDraftCard()
{
    auto *pane = static_cast<QVBoxLayout *>(layout());
    m_draftOffset = new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Fixed);
    pane->addItem(m_draftOffset);
    m_draftCard = new QWidget(this);
    m_draftCard->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_draftCard->setObjectName(u"reviewCommentDraft"_s);
    m_draftCard->setAccessibleName(u"新建批注"_s);
    m_draftCard->setAttribute(Qt::WA_StyledBackground);
    auto *card = new QVBoxLayout(m_draftCard);
    card->setContentsMargins(10, 7, 9, 8);
    card->setSpacing(6);
    auto *row = new QHBoxLayout;
    auto *label = new QLabel(u"新建批注"_s, m_draftCard);
    label->setObjectName(u"reviewCommentDraftHeader"_s);
    row->addWidget(label, 1);
    auto *cancel = new QPushButton(u"×"_s, m_draftCard);
    cancel->setObjectName(u"reviewCommentDraftCancel"_s);
    cancel->setAccessibleName(u"取消批注"_s);
    cancel->setToolTip(u"取消批注"_s);
    cancel->setFixedWidth(24);
    row->addWidget(cancel);
    card->addLayout(row);

    m_draftText = new QPlainTextEdit(m_draftCard);
    m_draftText->setObjectName(u"reviewCommentDraftText"_s);
    m_draftText->setAccessibleName(u"批注内容"_s);
    m_draftText->setPlaceholderText(u"输入批注"_s);
    m_draftText->setTabChangesFocus(true);
    m_draftText->setFixedHeight(76);
    m_draftText->installEventFilter(this);
    card->addWidget(m_draftText);
    m_draftError = new QLabel(m_draftCard);
    m_draftError->setObjectName(u"reviewCommentDraftError"_s);
    m_draftError->setWordWrap(true);
    m_draftError->hide();
    card->addWidget(m_draftError);
    m_submit = new QPushButton(u"提交批注"_s, m_draftCard);
    m_submit->setObjectName(u"reviewCommentDraftSubmit"_s);
    m_submit->setEnabled(false);
    card->addWidget(m_submit, 0, Qt::AlignRight);
    pane->addWidget(m_draftCard);
    m_draftCard->hide();

    const auto cancelDraft = [this] {
        closeDraft();
        m_editor.setFocus();
    };
    connect(cancel, &QPushButton::clicked, this, cancelDraft);
    connect(m_submit, &QPushButton::clicked, this, &ReviewPane::submitDraft);
    connect(m_draftText, &QPlainTextEdit::textChanged, this, [this] {
        m_submit->setEnabled(!m_draftText->toPlainText().trimmed().isEmpty());
        if (m_draftError->isVisible()) {
            m_draftError->hide();
            placeDraft();
        }
    });
    auto *cancelKey = new QShortcut(QKeySequence(Qt::Key_Escape), m_draftCard);
    cancelKey->setContext(Qt::WidgetWithChildrenShortcut);
    connect(cancelKey, &QShortcut::activated, this, cancelDraft);
}

void ReviewPane::beginDraft()
{
    if (!hasDraft()) {
        m_editor.finishComposition();
        const auto anchor = m_editor.commentRange();
        if (anchor.isNull())
            return;
        m_draftStart = anchor;
        m_draftStart.setPosition(anchor.selectionStart());
        m_draftStart.setKeepPositionOnInsert(false);
        m_draftEnd = anchor;
        m_draftEnd.setPosition(anchor.selectionEnd());
        m_draftEnd.setKeepPositionOnInsert(true);
        m_draftCard->show();
        emit draftChanged();
    }
    setOpen(true);
    refresh();
    m_draftText->setFocus(Qt::ShortcutFocusReason);
}

QTextCursor ReviewPane::draftRange() const
{
    if (!hasDraft() || m_draftStart.position() >= m_draftEnd.position())
        return {};
    auto range = m_draftStart;
    range.setPosition(m_draftEnd.position(), QTextCursor::KeepAnchor);
    return range;
}

void ReviewPane::submitDraft()
{
    if (!hasDraft() || !m_submit->isEnabled())
        return;
    const auto range = draftRange();
    if (range.isNull() || !m_editor.addComment(m_draftText->toPlainText(), range)) {
        m_draftError->setText(u"批注位置已失效。可以复制内容，再选择新的文字。"_s);
        m_draftError->show();
        placeDraft();
        m_draftText->setFocus();
        return;
    }
    closeDraft();
    m_editor.setFocus();
}

void ReviewPane::closeDraft()
{
    if (!hasDraft())
        return;
    m_draftStart = {};
    m_draftEnd = {};
    m_editor.setCommentDraftRange({});
    m_draftCard->hide();
    m_draftText->clear();
    m_draftError->hide();
    m_draftOffset->changeSize(0, 0, QSizePolicy::Minimum, QSizePolicy::Fixed);
    layout()->invalidate();
    refresh();
    emit draftChanged();
}

void ReviewPane::placeDraft()
{
    if (!isOpen() || !hasDraft())
        return;
    const auto range = draftRange();
    m_editor.setCommentDraftRange(range);
    const int anchor = qRound(m_editor.viewYForPosition(m_draftStart.position()));
    const int y = m_editor.viewport()->mapTo(this->window(), QPoint(0, anchor)).y()
        - mapTo(this->window(), QPoint(0, 0)).y();
    const auto margins = layout()->contentsMargins();
    const int gap = layout()->spacing();
    const int top = margins.top() + m_header->sizeHint().height() + gap;
    const int listRoom = m_comments->isHidden() ? 0 : m_comments->minimumSizeHint().height() + gap;
    const int room = height() - top - m_draftCard->sizeHint().height() - listRoom - margins.bottom();
    const int offset = qBound(0, y - top, qMax(0, room));
    if (m_draftOffset->sizeHint().height() != offset) {
        m_draftOffset->changeSize(0, offset, QSizePolicy::Minimum, QSizePolicy::Fixed);
        layout()->invalidate();
    }
}

bool ReviewPane::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_draftText
        && (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const auto *key = static_cast<QKeyEvent *>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && (key->modifiers() & (Qt::ControlModifier | Qt::MetaModifier))) {
            event->accept();
            if (event->type() == QEvent::KeyPress)
                submitDraft();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ReviewPane::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    placeDraft();
}

void ReviewPane::refresh()
{
    if (!isOpen())
        return;
    const int revision = m_editor.document().revision();
    if (revision != m_documentRevision) {
        m_documentRevision = revision;
        m_comments->clear();
        const auto entries = m_editor.reviewComments();
        const QLocale locale(QLocale::Chinese, QLocale::China);
        for (const auto &entry : entries) {
            auto author = entry.note.author.isEmpty() ? u"批注"_s : entry.note.author;
            if (entry.start < 0)
                author += u" · 未定位"_s;
            const auto date = QDateTime::fromString(entry.note.date, Qt::ISODate);
            if (date.isValid())
                author += u"   "_s + locale.toString(date.toLocalTime().date(), QLocale::ShortFormat);
            auto *item = new QListWidgetItem(author + u'\n' + entry.note.text, m_comments);
            item->setData(Qt::UserRole, entry.id);
            item->setToolTip(entry.note.text);
        }
    }
    const bool empty = m_comments->count() == 0;
    m_empty->setVisible(empty && !hasDraft());
    m_comments->setVisible(!empty);
    placeDraft();
    const auto id = m_editor.currentComment();
    for (int row = 0; row < m_comments->count(); ++row) {
        if (m_comments->item(row)->data(Qt::UserRole).toInt() == id) {
            m_comments->setCurrentRow(row);
            return;
        }
    }
    m_comments->setCurrentRow(-1);
}
