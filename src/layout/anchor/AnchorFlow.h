#pragma once

#include "layout/anchor/AnchorLayout.h"
#include <QTextBlock>

class QTextCursor;

namespace AnchorFlow {

struct Insertion
{
    int offset;
    qreal width = 0;
    qreal height = 0;
    bool lineBreak = false;
};

QList<Insertion> reflow(const QTextBlock &block, const QRectF &origin, const QRectF &body, qreal pageHeight,
                        const QList<PlacedPicture> &pictures, const QPaintDevice &device);
void insert(QTextCursor &cursor, const Insertion &insertion);

}
