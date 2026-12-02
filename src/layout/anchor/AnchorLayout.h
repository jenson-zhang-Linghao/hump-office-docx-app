#pragma once

#include "model/inline/Picture.h"
#include <QRectF>

class QPainter;

struct PlacedPicture
{
    PictureRef picture;
    QRectF rect;
    int position;
    int page;
    QRectF clip;
    int referencePage = -1;
};

namespace AnchorLayout {

struct ReferenceGeometry
{
    QRectF paper;
    QRectF body;
    QRectF column;
    QRectF paragraph;
    QRectF line;
    qreal characterX;
    bool insideLeft;
};

QRectF place(const Picture &picture, const ReferenceGeometry &geometry);
QRectF place(QSizeF size, const AnchorAxis &horizontal, const AnchorAxis &vertical, const ReferenceGeometry &geometry);
QRectF wrapBounds(const PlacedPicture &picture);
struct WrapBox
{
    QRectF bounds;
    int page;
};
QList<QRectF> clearSpans(const QRectF &band, int page, const QList<PlacedPicture> &pictures,
                        const QList<WrapBox> &boxes = {});
void paint(QPainter &painter, const PlacedPicture &picture);

}
