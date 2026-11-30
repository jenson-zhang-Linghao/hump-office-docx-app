#pragma once

#include <QStringView>
#include <QTextFormat>

struct GalleryStyle
{
    QStringView id;
    QStringView name;
    QStringView label;
    bool character = false;
    int points = 0;
    QRgb ink = 0;
    bool bold = false;
    bool italic = false;
    bool smallCaps = false;
    int heading = 0;

    QTextBlockFormat paragraphFormat() const;
    QTextCharFormat textFormat() const;
};

inline constexpr GalleryStyle GalleryStyles[] = {
    {u"Normal", u"Normal", u"正文", false, 12, 0xff111111},
    {u"NoSpacing", u"No Spacing", u"无间隔"},
    {u"Heading1", u"heading 1", u"标题 1", false, 18, 0xff1f4e79, true, false, false, 1},
    {u"Heading2", u"heading 2", u"标题 2", false, 16, 0xff2e75b6, true, false, false, 2},
    {u"Heading3", u"heading 3", u"标题 3", false, 14, 0xff5b9bd5, true, false, false, 3},
    {u"Title", u"Title", u"标题", false, 26, 0xff252a30},
    {u"Subtitle", u"Subtitle", u"副标题", false, 15, 0xff626a73},
    {u"SubtleEmphasis", u"Subtle Emphasis", u"不明显强调", true, 0, 0xff626a73, false, true},
    {u"Emphasis", u"Emphasis", u"强调", true, 0, 0, false, true},
    {u"IntenseEmphasis", u"Intense Emphasis", u"明显强调", true, 0, 0xff1f4e79, true, true},
    {u"Strong", u"Strong", u"要点", true, 0, 0, true},
    {u"Quote", u"Quote", u"引用", false, 0, 0xff626a73, false, true},
    {u"IntenseQuote", u"Intense Quote", u"明显引用", false, 0, 0xff1f4e79, false, true},
    {u"SubtleReference", u"Subtle Reference", u"不明显参考", true, 0, 0xff626a73, false, false, true},
    {u"IntenseReference", u"Intense Reference", u"明显参考", true, 0, 0xff1f4e79, true, false, true},
    {u"BookTitle", u"Book Title", u"书籍标题", true, 0, 0, true, true, true},
    {u"ListParagraph", u"List Paragraph", u"列表段落"},
    {u"TOCHeading", u"TOC Heading", u"TOC 标题", false, 18, 0xff1f4e79, true},
};
