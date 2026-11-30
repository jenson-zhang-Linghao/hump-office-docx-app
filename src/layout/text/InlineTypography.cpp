#include "model/inline/InlineTypography.h"
#include "editor/qt/DocumentBlock.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <algorithm>
#include <QTextCursor>

namespace {

constexpr int ObjectType = QTextFormat::UserObject + 8;
constexpr int Text = QTextFormat::UserProperty + 31;
constexpr int MaxWidth = QTextFormat::UserProperty + 32;

struct Metrics
{
    QFont base;
    QFont small;
    QString first;
    QString second;
    QString brackets;
    QSizeF size;
};

Metrics measure(QTextDocument *document, const QTextCharFormat &format)
{
    const auto *device = document->documentLayout()->paintDevice();
    Metrics result;
    result.base = format.font().resolve(document->defaultFont());
    const auto family = format.stringProperty(DocumentBlock::EastAsianFont);
    const auto text = format.stringProperty(Text);
    if (!family.isEmpty() && std::ranges::any_of(text, [](QChar ch) { return ch.script() == QChar::Script_Han; }))
        result.base.setFamilies(QStringList{family} + result.base.families());
    result.small = result.base;
    result.first = text;
    const QFontMetricsF metrics(result.base, device);
    const auto em = qMax(1.0, metrics.height());
    result.size = QSizeF(qMax(1.0, metrics.horizontalAdvance(text)), em);
    const auto kind = InlineLayout(format.intProperty(InlineTypography::Kind));
    const auto option = format.stringProperty(InlineTypography::Option);
    if (kind == InlineLayout::Combine || kind == InlineLayout::TwoLines) {
        const auto points = text.toStdU32String();
        const auto halfway = (points.size() + 1) / 2;
        result.first = QString::fromUcs4(points.data(), halfway);
        result.second = QString::fromUcs4(points.data() + halfway, points.size() - halfway);
        if (result.base.pixelSize() > 0)
            result.small.setPixelSize(qMax(1, qRound(result.base.pixelSize() * 0.5)));
        else
            result.small.setPointSizeF(qMax(1.0, result.base.pointSizeF() * 0.5));
        const QFontMetricsF small(result.small, device);
        if (kind == InlineLayout::TwoLines) {
            if (option == u"square") result.brackets = QStringLiteral("[]");
            else if (option == u"curly") result.brackets = QStringLiteral("{}");
            else if (option == u"angle") result.brackets = QStringLiteral("〈〉");
            else if (option != u"none") result.brackets = QStringLiteral("()");
        }
        result.size.setWidth(qMax(em, qMax(small.horizontalAdvance(result.first), small.horizontalAdvance(result.second))
            + metrics.horizontalAdvance(result.brackets) + 2));
        result.size.setHeight(qMax(em, small.height() * 2));
    } else if (kind == InlineLayout::FitWidth) {
        result.size.setWidth(qMax(em, option.toDouble()));
    } else if (kind == InlineLayout::Horizontal) {
        if (option != u"0")
            result.size.setWidth(qBound(em * .8, result.size.width(), em * 1.35));
    } else if (kind == InlineLayout::Enclosed) {
        if (format.boolProperty(InlineTypography::Enlarged))
            result.size.setHeight(em * 1.45);
        else if (result.base.pixelSize() > 0)
            result.small.setPixelSize(qMax(1, qRound(result.base.pixelSize() * 0.62)));
        else
            result.small.setPointSizeF(qMax(1.0, result.base.pointSizeF() * 0.62));
        result.size.setWidth(result.size.height());
    }
    const auto limit = format.doubleProperty(MaxWidth);
    if (limit > 0)
        result.size.setWidth(qMin(limit, result.size.width()));
    return result;
}

void drawLabel(QPainter &painter, const QString &text, const QRectF &rect, const QFont &font, bool stretch = false)
{
    if (text.isEmpty() || rect.width() <= 0)
        return;
    const QFontMetricsF metrics(font, painter.device());
    const auto width = qMax(1.0, metrics.horizontalAdvance(text));
    const auto scale = stretch ? rect.width() / width : qMin(1.0, rect.width() / width);
    painter.save();
    painter.setFont(font);
    painter.translate(rect.center());
    painter.scale(scale, 1);
    painter.drawText(QPointF(-width / 2, (metrics.ascent() - metrics.descent()) / 2), text);
    painter.restore();
}

class TypographyRenderer final : public QObject, public QTextObjectInterface
{
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    explicit TypographyRenderer(QTextDocument &document) : QObject(&document) {}

    QSizeF intrinsicSize(QTextDocument *document, int, const QTextFormat &format) override
    {
        return measure(document, format.toCharFormat()).size;
    }

    void drawObject(QPainter *painter, const QRectF &rect, QTextDocument *document, int, const QTextFormat &format) override
    {
        const auto style = format.toCharFormat();
        const auto kind = InlineLayout(style.intProperty(InlineTypography::Kind));
        const auto metrics = measure(document, style);
        painter->save();
        if (style.background().style() != Qt::NoBrush)
            painter->fillRect(rect, style.background());
        if (style.foreground().style() != Qt::NoBrush)
            painter->setPen(style.foreground().color());
        if (kind == InlineLayout::Enclosed) {
            painter->setRenderHint(QPainter::Antialiasing);
            const auto bounds = rect.adjusted(1.2, 1.2, -1.2, -1.2);
            const auto shape = style.stringProperty(InlineTypography::Option);
            if (shape == u"□")
                painter->drawRect(bounds);
            else if (shape == u"△")
                painter->drawPolygon(QPolygonF{QPointF(bounds.center().x(), bounds.top()), bounds.bottomRight(), bounds.bottomLeft()});
            else if (shape == u"◇")
                painter->drawPolygon(QPolygonF{QPointF(bounds.center().x(), bounds.top()), QPointF(bounds.right(), bounds.center().y()),
                    QPointF(bounds.center().x(), bounds.bottom()), QPointF(bounds.left(), bounds.center().y())});
            else
                painter->drawEllipse(bounds);
            auto inner = rect.adjusted(rect.width() * .19, 0, -rect.width() * .19, 0);
            if (shape == u"△")
                inner.translate(0, rect.height() * .14);
            drawLabel(*painter, metrics.first, inner, metrics.small);
        } else if (kind == InlineLayout::Combine || kind == InlineLayout::TwoLines) {
            QRectF inner = rect;
            if (metrics.brackets.size() == 2) {
                const QFontMetricsF font(metrics.base, painter->device());
                const qreal left = qMin(rect.width() / 3, font.horizontalAdvance(metrics.brackets.front()));
                const qreal right = qMin(rect.width() / 3, font.horizontalAdvance(metrics.brackets.back()));
                drawLabel(*painter, metrics.brackets.left(1), QRectF(rect.left(), rect.top(), left, rect.height()), metrics.base);
                drawLabel(*painter, metrics.brackets.right(1), QRectF(rect.right() - right, rect.top(), right, rect.height()), metrics.base);
                inner.adjust(left, 0, -right, 0);
            }
            const auto half = inner.height() / 2;
            drawLabel(*painter, metrics.first, QRectF(inner.topLeft(), QSizeF(inner.width(), half)), metrics.small);
            drawLabel(*painter, metrics.second, QRectF(inner.left(), inner.top() + half, inner.width(), half), metrics.small);
        } else {
            drawLabel(*painter, metrics.first, rect, metrics.base, kind == InlineLayout::FitWidth);
        }
        painter->restore();
    }
};

}

void InlineTypography::insertProjected(QTextCursor &cursor, const QString &text, QTextCharFormat format, qreal maxWidth)
{
    if (text.isEmpty())
        return;
    auto *layout = cursor.document()->documentLayout();
    if (!layout->handlerForObject(ObjectType))
        layout->registerHandler(ObjectType, new TypographyRenderer(*cursor.document()));
    auto object = format;
    object.setObjectType(ObjectType);
    object.setProperty(Text, text);
    object.setProperty(MaxWidth, maxWidth);
    cursor.insertText(QString(QChar::ObjectReplacementCharacter), object);
    if (text.size() > 1)
        cursor.insertText(QString(text.size() - 1, QChar(0x2060)), format);
}

#include "InlineTypography.moc"
