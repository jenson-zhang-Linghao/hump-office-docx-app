#pragma once

#include <QRectF>

struct Line
{
    // Positions refer to the editable document in UTF-16 units. Consecutive
    // wrapped lines share the caret position at their boundary.
    int paragraphPosition = 0;
    int startPosition = 0;
    int endPosition = 0;
    int indexInParagraph = 0;
    bool lastInParagraph = false;

    // Unscaled page coordinates, including the section's mirrored margins.
    int pageIndex = 0;
    QRectF box;
    qreal baseline = 0;
    qreal textWidth = 0;
};
