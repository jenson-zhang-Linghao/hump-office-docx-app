#pragma once


#include <QTextFormat>
#include <memory>

struct Drawing;

enum class PageField { None, Page, PageCount, SectionPageCount };

struct Run
{
    QString text;
    QTextCharFormat format;
    PageField field = PageField::None;
    QString numberFormat;
    int sourceIndex = -1;
    std::shared_ptr<const Drawing> picture;

    bool operator==(const Run &) const = default;
};
