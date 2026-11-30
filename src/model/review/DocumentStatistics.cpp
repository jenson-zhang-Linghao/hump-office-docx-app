#include "model/review/DocumentStatistics.h"

void DocumentStatistics::addParagraph(QStringView text)
{
    ++paragraphs;
    bool inWord = false;
    bool afterApostrophe = false;
    for (qsizetype offset = 0; offset < text.size();) {
        char32_t code = text.at(offset++).unicode();
        if (QChar::isHighSurrogate(code) && offset < text.size() && text.at(offset).isLowSurrogate())
            code = QChar::surrogateToUcs4(code, text.at(offset++).unicode());
        if (code == 0xfeff || code == QChar::ObjectReplacementCharacter)
            continue;
        ++charactersWithSpaces;
        if (!QChar::isSpace(code))
            ++characters;
        if (QChar::script(code) == QChar::Script_Han && QChar::isLetterOrNumber(code)) {
            ++words;
            inWord = false;
        } else if (QChar::isLetterOrNumber(code)) {
            if (!inWord)
                ++words;
            inWord = true;
        } else if (!QChar::isMark(code) && (!inWord || afterApostrophe || (code != U'\'' && code != 0x2019))) {
            inWord = false;
        }
        afterApostrophe = code == U'\'' || code == 0x2019;
    }
}

DocumentStatistics &DocumentStatistics::operator+=(const DocumentStatistics &other)
{
    words += other.words;
    characters += other.characters;
    charactersWithSpaces += other.charactersWithSpaces;
    paragraphs += other.paragraphs;
    return *this;
}
