#pragma once

#include "model/inline/Picture.h"

#include <QTextFormat>

enum class PageField { None, Page, PageCount, SectionPageCount };

struct Run
{
    QString text;
    QTextCharFormat format;
    PageField field = PageField::None;
    QString numberFormat;
    int sourceIndex = -1;
    PictureRef picture = {};

    bool operator==(const Run &) const = default;
};
