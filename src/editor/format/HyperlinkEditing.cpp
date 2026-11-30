#include "editor/PagedEditor.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/PictureObject.h"
#include "io/docx/DocxFile.h"

#include <QDesktopServices>

#include <QInputDialog>
#include <QMessageBox>
#include <QUrl>

using namespace Qt::StringLiterals;

QTextCursor PagedEditor::hyperlinkRange() const
{
    if (m_selection.hasFlow() || !editableRange(m_cursor))
        return {};
    if (hasSelection()) {
        if (m_cursor.selectedText().contains(QChar::ParagraphSeparator)
            || m_cursor.selectedText().contains(QChar::ObjectReplacementCharacter))
            return {};
        return m_cursor;
    }
    const int position = m_cursor.position();
    QString target;
    int start = position;
    int end = position;
    int linkStart = position;
    int linkEnd = position;
    QString previous;
    for (auto it = m_cursor.block().begin(); !it.atEnd(); ++it) {
        const auto part = it.fragment();
        if (part.position() > position && target.isEmpty())
            break;
        const auto format = part.charFormat();
        const auto href = format.isAnchor() ? format.anchorHref() : QString{};
        if (href != previous || part.position() != linkEnd)
            linkStart = part.position();
        linkEnd = part.position() + part.length();
        if (!href.isEmpty() && part.position() <= position && position <= linkEnd) {
            start = linkStart;
            end = linkEnd;
            target = href;
        } else if (!target.isEmpty()) {
            if (href != target || part.position() != end)
                break;
            end = linkEnd;
        }
        previous = href;
    }
    auto range = m_cursor;
    range.setPosition(start);
    range.setPosition(end, QTextCursor::KeepAnchor);
    return range;
}

QString PagedEditor::hyperlinkTarget() const
{
    auto range = hyperlinkRange();
    if (range.isNull() || !range.hasSelection())
        return {};
    for (auto it = range.block().begin(); !it.atEnd(); ++it) {
        const auto part = it.fragment();
        if (part.position() >= range.selectionEnd())
            break;
        if (part.position() + part.length() > range.selectionStart() && part.charFormat().isAnchor())
            return part.charFormat().anchorHref();
    }
    return {};
}

bool PagedEditor::canLink() const
{
    return !isEditingTextBox() && !hyperlinkRange().isNull();
}

bool PagedEditor::hasHyperlink() const
{
    return !hyperlinkTarget().isEmpty();
}

void PagedEditor::editHyperlink()
{
    finishComposition();
    const auto range = hyperlinkRange();
    if (range.isNull())
        return;
    const auto previous = hyperlinkTarget();
    bool accepted = false;
    const auto text = QInputDialog::getText(this, u"超链接"_s, u"链接地址或 #书签"_s,
                                           QLineEdit::Normal, previous, &accepted).trimmed();
    if (!accepted)
        return;
    if (text.isEmpty()) {
        if (!previous.isEmpty())
            clearHyperlink();
        return;
    }
    const auto url = QUrl(text);
    const auto scheme = url.scheme().toLower();
    const bool bookmark = text.startsWith(u'#') && text.size() > 1 && !text.contains(u' ');
    const bool website = (scheme == u"http" || scheme == u"https") && !url.host().isEmpty();
    const bool email = scheme == u"mailto" && !url.path().isEmpty();
    if (!bookmark && (!url.isValid() || (!website && !email))) {
        QMessageBox::information(this, u"超链接"_s, u"请输入 http://、https://、mailto: 地址或 #书签。"_s);
        return;
    }
    auto edit = range;
    edit.beginEditBlock();
    if (edit.hasSelection()) {
        QTextCharFormat change;
        change.setAnchor(true);
        change.setAnchorHref(text);
        edit.mergeCharFormat(change);
    } else {
        auto format = PictureObject::textFormat(edit.charFormat());
        format.clearProperty(DocumentAdapter::SourceRun);
        auto link = format;
        link.setAnchor(true);
        link.setAnchorHref(text);
        edit.insertText(text, link);
        edit.setCharFormat(format);
    }
    edit.endEditBlock();
    m_selection.clearFlow();
    m_cursor = edit;
    cursorChanged();
}

void PagedEditor::followHyperlink()
{
    const auto target = hyperlinkTarget();
    if (target.startsWith(u'#')) {
        followReferenceBookmark(QStringView(target).sliced(1));
        return;
    }
    const QUrl url(target);
    if (url.isValid() && (url.scheme() == u"https" || url.scheme() == u"http" || url.scheme() == u"mailto"))
        QDesktopServices::openUrl(url);
}

void PagedEditor::clearHyperlink()
{
    auto range = hyperlinkRange();
    if (range.isNull() || !range.hasSelection())
        return;
    QTextCharFormat format;
    format.setAnchor(false);
    format.setAnchorHref({});
    range.mergeCharFormat(format);
    cursorChanged();
}
