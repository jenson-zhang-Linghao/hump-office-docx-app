#pragma once

#include <QTextCursor>
#include <QTextDocument>

class Editor
{
public:
    QTextDocument &document() { return m_document; }
    const QTextDocument &document() const { return m_document; }
    QTextCursor &cursor() { return m_cursor; }
    const QTextCursor &cursor() const { return m_cursor; }
    QList<QTextCursor> paragraphRanges() const;
    static void mergeTextFormat(QTextCursor &cursor, const QTextCharFormat &format);

protected:
    Editor() = default;
    ~Editor() = default;

    QTextDocument m_document;
    QTextCursor m_cursor{&m_document};
};
