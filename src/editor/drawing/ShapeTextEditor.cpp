#include "editor/drawing/ShapeTextEditor.h"
#include "editor/qt/DocumentAdapter.h"

#include <QTextBlock>

ShapeTextEditor::ShapeTextEditor(int position, const QFont &font) : position(position)
{
    m_document.setDefaultFont(font);
    m_document.setUndoRedoEnabled(false);
}

void ShapeTextEditor::load(const QList<Paragraph> &paragraphs)
{
    m_document.clear();
    Story story;
    for (const auto &paragraph : paragraphs)
        story.blocks.append(paragraph);
    DocumentAdapter::populateFragment(m_document, story);
    savedParagraphs = paragraphs;
    m_cursor = QTextCursor(&m_document);
}

QList<Paragraph> ShapeTextEditor::paragraphs(const QString &preedit) const
{
    std::unique_ptr<QTextDocument> preview;
    if (!preedit.isEmpty()) {
        preview.reset(m_document.clone());
        QTextCursor cursor(preview.get());
        cursor.setPosition(m_cursor.selectionStart());
        cursor.setPosition(m_cursor.selectionEnd(), QTextCursor::KeepAnchor);
        cursor.insertText(preedit, m_cursor.charFormat());
    }
    const auto &document = preview ? *preview : m_document;
    QList<Paragraph> result;
    for (auto block = document.firstBlock(); block.isValid(); block = block.next())
        result.append(DocumentAdapter::captureParagraph(block));
    return result;
}
