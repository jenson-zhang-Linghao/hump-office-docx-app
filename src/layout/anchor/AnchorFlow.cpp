#include "layout/anchor/AnchorFlow.h"
#include "editor/qt/PictureObject.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QTextCursor>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>

namespace {

constexpr int GapObject = QTextFormat::UserObject + 3;
constexpr int GapSize = QTextFormat::UserProperty + 20;

class GapRenderer final : public QObject, public QTextObjectInterface
{
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    explicit GapRenderer(QTextDocument *owner) : QObject(owner) {}
    QSizeF intrinsicSize(QTextDocument *, int, const QTextFormat &format) override
    {
        return format.property(GapSize).toSizeF();
    }

    void drawObject(QPainter *, const QRectF &, QTextDocument *, int, const QTextFormat &) override {}
};

}

namespace AnchorFlow {

QList<Insertion> reflow(const QTextBlock &block, const QRectF &origin, const QRectF &body, qreal pageHeight,
                        const QList<PlacedPicture> &pictures, const QList<AnchorLayout::WrapBox> &boxes,
                        const QPaintDevice &device)
{
    auto text = block.text();
    if (text.isEmpty() || block.textDirection() == Qt::RightToLeft || block.textList())
        return {};
    const auto format = block.blockFormat();
    auto option = block.layout()->textOption();
    option.setAlignment(format.alignment().testFlag(Qt::AlignJustify) ? Qt::AlignLeft : format.alignment());
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    QList<QTextLayout::FormatRange> formats;
    for (auto entry = block.begin(); !entry.atEnd(); ++entry) {
        const auto fragment = entry.fragment();
        auto style = fragment.charFormat();
        if (const auto picture = PictureObject::fromFormat(style)) {
            if (!picture->anchor)
                return {}; // The stand-alone shaping layout has no inline picture handler.
            const auto start = fragment.position() - block.position();
            for (int i = start; i < start + fragment.length(); ++i)
                text[i] = QChar(0x2060);
            style = PictureObject::textFormat(style);
        }
        formats.append({fragment.position() - block.position(), fragment.length(), style});
    }

    const auto font = block.charFormat().font().resolve(block.document()->defaultFont());
    QTextLayout shape(text, font, &device);
    shape.setTextOption(option);
    shape.setFormats(formats);
    shape.beginLayout();
    QList<Insertion> result;
    const auto first = block.layout()->lineAt(0);
    const qreal left = origin.left();
    const qreal right = origin.right();
    const qreal height = qMax(1.0, first.height());
    const bool fixedHeight = format.lineHeightType() == QTextBlockFormat::FixedHeight;
    const qreal step = !fixedHeight && block.layout()->lineCount() > 1
        ? qBound(height / 2, block.layout()->lineAt(1).y() - first.y(), height * 5)
        : qMax(1.0, format.lineHeight(height));
    const qreal minimumSpan = qMax(12.0, QFontMetricsF(font, &device).averageCharWidth() * 2);
    qreal y = origin.top() + first.y();
    int offset = 0;
    bool firstBand = true;
    bool affected = false;
    while (offset < text.size()) {
        const qreal pageTop = qFloor(qMax(0.0, y) / pageHeight) * pageHeight;
        if (y + height > pageTop + body.bottom())
            y = pageTop + pageHeight + body.top();
        const auto x = firstBand ? left + format.textIndent() : left;
        firstBand = false;
        const QRectF band(x, y, qMax(1.0, right - x), height);
        const int page = qFloor(qMax(0.0, y) / pageHeight);
        auto clear = AnchorLayout::clearSpans(band, page, pictures, boxes);
        clear.removeIf([&](const QRectF &span) { return span.width() + 0.01 < qMin(minimumSpan, band.width()); });
        if (clear.isEmpty()) {
            const qreal limit = qFloor(qMax(0.0, y) / pageHeight) * pageHeight + body.bottom();
            qreal bottom = y + step;
            for (const auto &placed : pictures) {
                const auto box = AnchorLayout::wrapBounds(placed);
                if (placed.page == page && box.top() < band.bottom() && box.bottom() > y)
                    bottom = qMax(bottom, box.bottom());
            }
            for (const auto &box : boxes) {
                if (box.page == page && box.bounds.intersects(band))
                    bottom = qMax(bottom, box.bounds.bottom());
            }
            const auto skip = qMax(step, qMin(bottom, limit) - y);
            if (fixedHeight) {
                // A tall inline spacer cannot expand a fixed-height line.
                const int lines = qCeil(skip / step);
                result.append({offset, 0, 0, lines});
                y += lines * step;
            } else {
                result.append({offset, 0, skip, 1});
                y += skip + first.descent();
            }
            affected = true;
            continue;
        }
        affected |= clear.size() > 1 || qAbs(clear.first().width() - band.width()) > 0.01;
        qreal lastX = x;
        for (const auto &span : clear) {
            auto line = shape.createLine();
            if (!line.isValid())
                break;
            line.setLineWidth(qMax(1.0, span.width() - 0.5));
            const qreal gap = span.left() + line.cursorToX(line.textStart()) - lastX;
            if (gap > 0.01)
                result.append({offset, gap});
            offset = line.textStart() + line.textLength();
            lastX = span.left() + line.cursorToX(offset);
            if (offset >= text.size() || text.at(offset - 1) == QChar::LineSeparator)
                break;
        }
        if (offset < text.size() && text.at(offset - 1) != QChar::LineSeparator)
            result.append({offset, 0, 0, 1});
        y += step;
    }
    shape.endLayout();
    return affected ? result : QList<Insertion>{};
}

void insert(QTextCursor &cursor, const Insertion &insertion)
{
    if (insertion.width > 0 || insertion.height > 0) {
        auto *document = cursor.document();
        auto *layout = document->documentLayout();
        if (!layout->handlerForObject(GapObject))
            layout->registerHandler(GapObject, new GapRenderer(document));
        QTextCharFormat gap;
        gap.setObjectType(GapObject);
        gap.setProperty(GapSize, QSizeF(insertion.width, insertion.height));
        cursor.insertText(QString(QChar::ObjectReplacementCharacter), gap);
    }
    if (insertion.lineBreaks > 0)
        cursor.insertText(QString(insertion.lineBreaks, QChar::LineSeparator), QTextCharFormat{});
}

}

#include "AnchorFlow.moc"
