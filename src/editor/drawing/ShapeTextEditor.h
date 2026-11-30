#pragma once

#include "editor/Editor.h"
#include "model/block/Paragraph.h"

class ShapeTextEditor final : public Editor
{
public:
    ShapeTextEditor(int position, const QFont &font);
    void load(const QList<Paragraph> &paragraphs);
    QList<Paragraph> paragraphs(const QString &preedit = {}) const;

    const int position;
    QList<Paragraph> savedParagraphs;
    QString preedit;
    int preeditCursor = 0;
    bool hidePreeditCursor = false;
    bool selecting = false;
};
