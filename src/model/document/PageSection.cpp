#include "model/document/PageSection.h"

QMarginsF PageSection::layoutMargins() const
{
    qreal left = qMax(0.0, margins.left());
    qreal right = qMax(0.0, margins.right());
    qreal top = qAbs(margins.top());
    qreal bottom = qAbs(margins.bottom());
    switch (gutterPosition) {
    case GutterPosition::Left:
        left += gutter;
        break;
    case GutterPosition::Right:
        right += gutter;
        break;
    case GutterPosition::Top:
        top += gutter;
        break;
    }
    const auto keepBodySpace = [](qreal extent, qreal &first, qreal &second) {
        const qreal limit = qMax(0.0, extent - 1);
        const qreal total = first + second;
        if (total > limit) {
            first *= limit / total;
            second *= limit / total;
        }
    };
    keepBodySpace(paper.width(), left, right);
    keepBodySpace(paper.height(), top, bottom);
    return QMarginsF(left, top, right, bottom);
}
