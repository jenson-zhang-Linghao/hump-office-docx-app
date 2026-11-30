#pragma once

#include "model/inline/Run.h"
#include "model/style/Numbering.h"

#include <optional>

struct ParagraphBorder
{
    QColor color;
    qreal width = 0;
    qreal offset = 0;

    bool operator==(const ParagraphBorder &) const = default;
};

struct Paragraph
{
    QTextBlockFormat format;
    QList<Run> runs;
    QTextCharFormat textFormat;
    ParagraphBorder bottomBorder;
    QString styleId;
    std::optional<NumberingReference> numbering;
    int sourceIndex = -1;
    bool endsSection = false;

    bool operator==(const Paragraph &) const = default;

    QString plainText() const
    {
        QString result;
        for (const auto &run : runs)
            result += run.text;
        return result;
    }
};
