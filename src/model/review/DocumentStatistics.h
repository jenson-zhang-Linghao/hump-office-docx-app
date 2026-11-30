#pragma once

#include <QStringView>

struct DocumentStatistics
{
    qsizetype words = 0;
    qsizetype characters = 0;
    qsizetype charactersWithSpaces = 0;
    qsizetype paragraphs = 0;

    void addParagraph(QStringView text);
    DocumentStatistics &operator+=(const DocumentStatistics &other);
};
