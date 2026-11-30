#pragma once

#include <QColor>
#include <QStringView>
#include <array>

namespace CoverPage {

struct Line
{
    int points;
    QRgb color;
    qreal before = 0;
    Qt::Alignment alignment = Qt::AlignLeft;
    bool bold = false;
    QRgb fill = 0;
    qreal inset = 0;
};

struct Template
{
    QStringView id;
    QStringView name;
    QStringView label;
    bool serif;
    std::array<Line, 5> lines;
};

inline constexpr QStringView BookmarkPrefix = u"HumpWordCover_";
inline constexpr std::array Templates{
    Template{u"clarity", u"清简", u"文档", false, {{{12, 0xff52667c, 0, Qt::AlignLeft, true}, {36, 0xff243954, 115, Qt::AlignLeft, true},
        {16, 0xff52667c, 9}, {12, 0xff26384b, 255, Qt::AlignLeft, true}, {11, 0xff52667c, 8}}}},
    Template{u"grove", u"青墨", u"项目文档", false, {{{12, 0xff245b4b, 0, Qt::AlignRight, true},
        {35, 0xff153d31, 86, Qt::AlignLeft, true, 0xffddede4, 18}, {15, 0xff245b4b, 16, Qt::AlignLeft, false, 0, 18},
        {12, 0xff26384b, 230, Qt::AlignLeft, true, 0, 18}, {11, 0xff527568, 7, Qt::AlignLeft, false, 0, 18}}}},
    Template{u"folio", u"书页", u"文稿", true, {{{12, 0xff866348, 0, Qt::AlignHCenter}, {36, 0xff3b2d29, 140, Qt::AlignHCenter},
        {15, 0xff7a5841, 13, Qt::AlignHCenter}, {12, 0xff26384b, 173, Qt::AlignHCenter}, {11, 0xff866348, 8, Qt::AlignHCenter}}}},
    Template{u"tide", u"潮汐", u"工作报告", false, {{{12, 0xff215874, 0, Qt::AlignLeft, true},
        {34, 0xffffffff, 94, Qt::AlignHCenter, true, 0xff235573}, {15, 0xff215874, 0, Qt::AlignHCenter, false, 0xffdbebf3},
        {12, 0xff26384b, 235, Qt::AlignRight, true}, {11, 0xff215874, 8, Qt::AlignRight}}}},
    Template{u"ember", u"暖调", u"方案", false, {{{12, 0xff804427, 0, Qt::AlignRight, true}, {35, 0xff432e28, 106, Qt::AlignRight, true},
        {15, 0xff804427, 12, Qt::AlignRight}, {12, 0xff6e3822, 248, Qt::AlignHCenter, true, 0xfff4e1d3},
        {11, 0xff804427, 8, Qt::AlignHCenter}}}},
    Template{u"graphite", u"石墨", u"简报", false, {{{12, 0xffffffff, 0, Qt::AlignHCenter, true, 0xff333e4c},
        {34, 0xff262d38, 77, Qt::AlignLeft, true, 0, 24}, {16, 0xff5f6d7f, 8, Qt::AlignLeft, false, 0, 24},
        {12, 0xff26384b, 261, Qt::AlignLeft, true, 0, 24}, {11, 0xff5f6d7f, 8, Qt::AlignLeft, false, 0, 24}}}},
};

inline const Template *find(QStringView id)
{
    for (const auto &entry : Templates) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

}
