#pragma once

#include "model/document/Story.h"

#include <QMarginsF>
#include <array>

enum class SectionStart { NextPage, Continuous, OddPage, EvenPage };
enum class GutterPosition { Left, Right, Top };
enum class HeaderFooterType { Default, First, Even };

struct PageSection
{
    QSizeF paper;
    QMarginsF margins;
    qreal gutter = 0;
    GutterPosition gutterPosition = GutterPosition::Left;
    bool mirrorMargins = false;
    qreal headerDistance = 48;
    qreal footerDistance = 48;
    qreal lineGridPitch = 0;
    // Slots are default, first and even. Each slot inherits independently.
    std::array<std::shared_ptr<const Story>, 3> headers;
    std::array<std::shared_ptr<const Story>, 3> footers;
    SectionStart start = SectionStart::NextPage;
    bool differentFirst = false;
    bool differentEven = false;
    int firstPageNumber = -1;
    QString numberFormat;

    QMarginsF layoutMargins() const;
};
