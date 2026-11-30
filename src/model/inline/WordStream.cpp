#include "model/inline/WordStream.h"

#include <utility>

WordStream::WordStream(int length)
{
    m_words.reserve(length);
}

void WordStream::append(QString text, const QTextCharFormat &format, int sourceOffset)
{
    const int firstWord = int(m_words.size());
    for (int offset = 0; offset < text.size();) {
        const int start = offset;
        char32_t character = text.at(offset++).unicode();
        if (QChar::isHighSurrogate(character) && offset < text.size() && text.at(offset).isLowSurrogate())
            character = QChar::surrogateToUcs4(character, text.at(offset++).unicode());
        const int index = int(m_words.size());
        if (index)
            m_words.last().next = index;
        m_words.append({character, start, index - 1});
    }
    m_spans.append({std::move(text), format, sourceOffset, firstWord, int(m_words.size())});
}
