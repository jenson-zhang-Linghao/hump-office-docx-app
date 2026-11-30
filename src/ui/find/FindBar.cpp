#include "ui/find/FindBar.h"
#include "editor/PagedEditor.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QShortcut>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

FindBar::FindBar(PagedEditor &editor, QWidget *parent)
    : QWidget(parent), m_editor(editor), m_query(new QLineEdit(this)),
      m_replacement(new QLineEdit(this)), m_replaceRow(new QWidget(this)),
      m_matchCase(new QCheckBox(u"区分大小写"_s, this)), m_wholeWords(new QCheckBox(u"全字匹配"_s, this)),
      m_feedback(new QLabel(this))
{
    setObjectName(u"findBar"_s);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 6, 14, 6);
    layout->setSpacing(4);
    auto *searchRow = new QHBoxLayout;
    layout->addLayout(searchRow);
    m_query->setObjectName(u"findQuery"_s);
    m_query->setPlaceholderText(u"查找正文"_s);
    m_query->setAccessibleName(u"查找正文"_s);
    m_query->setMinimumWidth(160);
    searchRow->addWidget(m_query, 1);
    auto *previous = new QPushButton(u"上一处"_s, this);
    auto *next = new QPushButton(u"下一处"_s, this);
    searchRow->addWidget(previous);
    searchRow->addWidget(next);
    searchRow->addWidget(m_matchCase);
    searchRow->addWidget(m_wholeWords);
    searchRow->addWidget(m_feedback);
    auto *close = new QPushButton(u"关闭"_s, this);
    searchRow->addWidget(close);

    auto *replacementRow = new QHBoxLayout(m_replaceRow);
    replacementRow->setContentsMargins(0, 0, 0, 0);
    m_replacement->setObjectName(u"replaceQuery"_s);
    m_replacement->setPlaceholderText(u"替换为（留空则删除）"_s);
    m_replacement->setAccessibleName(u"替换为"_s);
    replacementRow->addWidget(m_replacement, 1);
    auto *replace = new QPushButton(u"替换"_s, m_replaceRow);
    auto *replaceAll = new QPushButton(u"全部替换"_s, m_replaceRow);
    replacementRow->addWidget(replace);
    replacementRow->addWidget(replaceAll);
    layout->addWidget(m_replaceRow);

    const auto flags = [this] {
        QTextDocument::FindFlags options;
        options.setFlag(QTextDocument::FindCaseSensitively, m_matchCase->isChecked());
        options.setFlag(QTextDocument::FindWholeWords, m_wholeWords->isChecked());
        return options;
    };
    const auto search = [this, flags](bool backward) {
        if (m_query->text().isEmpty())
            return;
        auto options = flags();
        options.setFlag(QTextDocument::FindBackward, backward);
        const bool found = m_editor.findText(m_query->text(), options);
        m_feedback->setText(found ? QString() : u"未找到"_s);
    };
    const auto replaceCurrent = [this, flags] {
        if (m_query->text().isEmpty())
            return;
        const bool found = m_editor.replaceText(m_query->text(), m_replacement->text(), flags());
        m_feedback->setText(found ? u"已替换 1 处"_s : u"未找到"_s);
    };
    connect(previous, &QPushButton::clicked, this, [search] { search(true); });
    connect(next, &QPushButton::clicked, this, [search] { search(false); });
    connect(m_query, &QLineEdit::returnPressed, this, [search] { search(false); });
    connect(replace, &QPushButton::clicked, this, replaceCurrent);
    connect(m_replacement, &QLineEdit::returnPressed, this, replaceCurrent);
    connect(replaceAll, &QPushButton::clicked, this, [this, flags] {
        const int count = m_editor.replaceAllText(m_query->text(), m_replacement->text(), flags());
        m_feedback->setText(u"已替换 %1 处"_s.arg(count));
    });
    connect(m_query, &QLineEdit::textChanged, this, [this, previous, next, replace, replaceAll](const QString &text) {
        for (auto *button : {previous, next, replace, replaceAll})
            button->setEnabled(!text.isEmpty());
        m_feedback->clear();
    });
    for (auto *button : {previous, next, replace, replaceAll})
        button->setEnabled(false);
    connect(m_matchCase, &QCheckBox::toggled, m_feedback, &QLabel::clear);
    connect(m_wholeWords, &QCheckBox::toggled, m_feedback, &QLabel::clear);
    connect(&m_editor.document(), &QTextDocument::contentsChanged, m_feedback, &QLabel::clear);
    const auto dismiss = [this] {
        hide();
        m_editor.setFocus(Qt::ShortcutFocusReason);
    };
    connect(close, &QPushButton::clicked, this, dismiss);
    auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, dismiss);
    hide();
}

void FindBar::begin(bool replace)
{
    m_editor.finishComposition();
    if (isHidden() && m_editor.canEdit()) {
        const auto selection = m_editor.selectedText();
        if (!selection.isEmpty() && !selection.contains(QChar::ParagraphSeparator) && !selection.contains(QChar::LineSeparator))
            m_query->setText(selection);
    }
    m_feedback->clear();
    m_replaceRow->setVisible(replace);
    show();
    m_query->setFocus(Qt::ShortcutFocusReason);
    m_query->selectAll();
}
