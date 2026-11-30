#pragma once

#include <QList>
#include <QString>
#include <QTextCharFormat>

// A paragraph's logical character order. Qt shapes adjacent nodes together
// so combining marks, ligatures and bidirectional scripts keep their context.
class WordStream
{
public:
    struct Word
    {
        char32_t character;
        int offset;
        int previous;
        int next = -1;
    };

    struct Span
    {
        QString text;
        QTextCharFormat format;
        int sourceOffset;
        int firstWord;
        int afterLastWord;
    };

    WordStream() = default;
    explicit WordStream(int length);
    void append(QString text, const QTextCharFormat &format, int sourceOffset);
    const QList<Span> &spans() const { return m_spans; }
    const Word &word(int index) const { return m_words.at(index); }

private:
    QList<Span> m_spans;
    QList<Word> m_words;
};
