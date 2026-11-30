#include "editor/qt/PictureObject.h"
#include "layout/drawing/PictureGeometry.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QTextDocument>

Q_DECLARE_METATYPE(PictureRef)

namespace {

constexpr int ObjectType = QTextFormat::UserObject + 2;
constexpr int PictureData = QTextFormat::UserProperty + 18;
constexpr int DisplaySize = QTextFormat::UserProperty + 19;

class PictureRenderer final : public QObject, public QTextObjectInterface
{
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    explicit PictureRenderer(QTextDocument *document) : QObject(document) {}

    QSizeF intrinsicSize(QTextDocument *, int, const QTextFormat &format) override
    {
        const auto style = format.toCharFormat();
        const auto picture = PictureObject::fromFormat(style);
        const auto size = PictureObject::displaySize(style);
        return picture ? PictureGeometry::bounds(QRectF(QPointF(), size), picture->rotation).size() : QSizeF(0, 0);
    }

    void drawObject(QPainter *painter, const QRectF &rect, QTextDocument *, int, const QTextFormat &format) override
    {
        const auto picture = PictureObject::fromFormat(format.toCharFormat());
        if (picture && !rect.isEmpty()) {
            QRectF frame(QPointF(), PictureObject::displaySize(format.toCharFormat()));
            frame.moveCenter(rect.center());
            PictureGeometry::paint(*painter, frame, *picture);
        }
    }
};

}

namespace PictureObject {

PictureRef fromFormat(const QTextCharFormat &format)
{
    return format.objectType() == ObjectType ? format.property(PictureData).value<PictureRef>() : nullptr;
}

QTextCharFormat textFormat(QTextCharFormat format)
{
    if (format.objectType() == ObjectType) {
        format.clearProperty(QTextFormat::ObjectType);
        format.clearProperty(PictureData);
        format.clearProperty(DisplaySize);
    }
    return format;
}

QSizeF displaySize(const QTextCharFormat &format)
{
    return format.property(DisplaySize).toSizeF();
}

void registerRenderer(QTextDocument &document)
{
    auto *layout = document.documentLayout();
    if (!layout->handlerForObject(ObjectType))
        layout->registerHandler(ObjectType, new PictureRenderer(&document));
}

void insert(QTextCursor &cursor, const PictureRef &picture, QTextCharFormat format, QSizeF limit, bool drawAnchored)
{
    registerRenderer(*cursor.document());
    format.setObjectType(ObjectType);
    format.setProperty(PictureData, QVariant::fromValue(picture));
    const auto size = (picture->anchor && !drawAnchored) || picture->hidden
        ? QSizeF(0, 0) : PictureGeometry::fittedSize(picture->size, limit, picture->rotation);
    format.setProperty(DisplaySize, size);
    cursor.insertText(QString(QChar::ObjectReplacementCharacter), format);
}

}

#include "PictureObject.moc"
