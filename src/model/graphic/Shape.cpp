#include "model/graphic/Shape.h"

QString ShapeText::plainText() const
{
    QStringList lines;
    for (const auto &paragraph : paragraphs)
        lines.append(paragraph.plainText());
    return lines.join(u'\n');
}

void ShapeText::setPlainText(const QString &text)
{
    paragraphs.clear();
    for (const auto &line : text.split(u'\n')) {
        Paragraph paragraph;
        if (!line.isEmpty())
            paragraph.runs.append({line, {}});
        paragraphs.append(std::move(paragraph));
    }
}
