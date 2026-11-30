#include "layout/drawing/ShapeTextLayout.h"
#include "layout/drawing/ShapeGeometry.h"
#include "editor/qt/DocumentBlock.h"
#include "model/review/Revision.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QTextBoundaryFinder>
#include <QTextOption>
#include <algorithm>

namespace {

QFont logicalFont(const QTextCharFormat &format, const QFont &fallback)
{
    auto font = format.font().resolve(fallback);
    if (format.fontPointSize() > 0)
        font.setPixelSize(qMax(1, qRound(format.fontPointSize() * 96 / 72)));
    return font;
}

bool eastAsian(QStringView text, int &offset)
{
    char32_t code = text.at(offset++).unicode();
    if (QChar::isHighSurrogate(code) && offset < text.size() && text.at(offset).isLowSurrogate())
        code = QChar::surrogateToUcs4(code, text.at(offset++).unicode());
    const auto script = QChar::script(code);
    return script == QChar::Script_Han || script == QChar::Script_Hiragana
        || script == QChar::Script_Katakana || script == QChar::Script_Hangul
        || (code >= 0x3000 && code <= 0x303f) || (code >= 0xff01 && code <= 0xff60);
}

qreal leading(const QTextBlockFormat &format, qreal height)
{
    return qMax(1.0, format.lineHeight(height));
}

qreal alignmentOffset(Qt::Alignment alignment, qreal spare)
{
    if (alignment.testFlag(Qt::AlignRight))
        return spare;
    return alignment.testFlag(Qt::AlignHCenter) ? spare / 2 : 0;
}

}

QFont ShapeTextLayout::font()
{
    QFont font;
    font.setPixelSize(15); // 11.25 pt at the document's 96 dpi.
    return font;
}

QColor ShapeTextLayout::foreground(const GraphicShape &shape)
{
    const auto color = shape.fill;
    return color.isValid() && color.alpha() >= 128 && qGray(color.rgb()) < 140 ? Qt::white : QColor(32, 44, 62);
}

QTransform ShapeTextLayout::drawingTransform(const QRectF &frame, qreal rotation, bool horizontalFlip, bool verticalFlip)
{
    const auto center = frame.center();
    return QTransform().translate(center.x(), center.y()).rotate(rotation)
        .scale(horizontalFlip ? -1 : 1, verticalFlip ? -1 : 1).translate(-center.x(), -center.y());
}

ShapeTextLayout::ShapeTextLayout(ShapePreset preset, const ShapeText &text, const QRectF &frame, const QFont &font)
    : m_text(text.plainText()), m_clip(ShapeGeometry::textRect(preset, frame, text)), m_font(font),
      m_vertical(text.direction == TextBoxDirection::Vertical),
      m_width(qMax(1.0, m_vertical ? m_clip.height() : m_clip.width())),
      m_height(qMax(1.0, m_vertical ? m_clip.width() : m_clip.height()))
{
    const auto paragraphs = text.paragraphs.isEmpty() ? QList<Paragraph>{Paragraph{}} : text.paragraphs;
    int offset = 0;
    for (const auto &paragraph : paragraphs) {
        const auto base = logicalFont(paragraph.textFormat, font);
        int end = offset;
        for (const auto &run : paragraph.runs) {
            auto format = paragraph.textFormat;
            format.merge(run.format);
            displayRevision(format);
            const auto highlight = format.property(DocumentBlock::Highlight).value<QColor>();
            if (highlight.isValid())
                format.setBackground(highlight);
            const auto asian = format.stringProperty(DocumentBlock::EastAsianFont);
            const auto latin = format.stringProperty(DocumentBlock::LatinFont);
            const auto resolved = logicalFont(format, base);
            int from = 0;
            while (from < run.text.size()) {
                int to = from;
                const bool east = eastAsian(run.text, to);
                if (asian == latin) {
                    to = int(run.text.size());
                } else {
                    for (int next = to; next < run.text.size() && eastAsian(run.text, next) == east;)
                        to = next;
                }
                auto style = format;
                auto runFont = resolved;
                const auto family = east ? asian : latin;
                if (!family.isEmpty()) {
                    auto families = runFont.families();
                    families.removeAll(family);
                    families.prepend(family);
                    runFont.setFamilies(families);
                }
                style.setFont(runFont);
                m_formats.append({end + from, to - from, style});
                from = to;
            }
            end += int(run.text.size());
        }

        const qreal top = m_extent;
        m_extent += paragraph.format.topMargin();
        if (m_vertical)
            appendVertical(paragraph, offset, end, QFontMetricsF(base).lineSpacing());
        else
            appendHorizontal(paragraph, offset, base);
        m_extent += paragraph.format.bottomMargin();
        if (paragraph.format.background().style() != Qt::NoBrush)
            m_backgrounds.append({QRectF(0, top, m_width, m_extent - top), paragraph.format.background()});
        offset = end + 1;
    }
    qreal shift = qMax(0.0, m_height - m_extent);
    if (text.verticalAlignment.testFlag(Qt::AlignVCenter))
        shift /= 2;
    else if (!text.verticalAlignment.testFlag(Qt::AlignBottom))
        shift = 0;
    if (m_vertical)
        m_origin.translate(m_clip.right() - shift, m_clip.top()).rotate(90);
    else
        m_origin.translate(m_clip.left(), m_clip.top() + shift);
}

void ShapeTextLayout::appendHorizontal(const Paragraph &paragraph, int offset, const QFont &font)
{
    const auto text = paragraph.plainText();
    const auto &block = paragraph.format;
    if (text.isEmpty()) {
        const auto height = QFontMetricsF(font).lineSpacing();
        m_lines.append({offset, offset, m_extent, height, {}, {}, {block.leftMargin()}});
        m_extent += leading(block, height);
        return;
    }
    auto layout = std::make_unique<QTextLayout>(text, font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    option.setAlignment(block.alignment());
    option.setTextDirection(block.layoutDirection());
    if (!block.tabPositions().isEmpty())
        option.setTabs(block.tabPositions());
    layout->setTextOption(option);
    QList<QTextLayout::FormatRange> formats;
    for (auto it = m_formats.crbegin(); it != m_formats.crend() && it->start >= offset; ++it)
        formats.prepend({it->start - offset, it->length, it->format});
    layout->setFormats(formats);
    const int chars = block.intProperty(DocumentBlock::FirstLineChars);
    const qreal indent = chars ? QFontMetricsF(font).horizontalAdvance(QChar(0x6c49)) * chars / 100.0 : block.textIndent();
    layout->beginLayout();
    for (auto line = layout->createLine(); line.isValid(); line = layout->createLine()) {
        const qreal x = qMax(0.0, block.leftMargin() + (line.lineNumber() == 0 ? indent : 0));
        line.setLineWidth(qMax(1.0, m_width - x - block.rightMargin()));
        line.setPosition(QPointF(x, m_extent));
        const int start = offset + line.textStart();
        m_lines.append({start, start + line.textLength(), m_extent, line.height(), line, {}, {}});
        m_extent += leading(block, line.height());
    }
    layout->endLayout();
    m_paragraphs.emplace_back(offset, std::move(layout));
}

const QTextCharFormat &ShapeTextLayout::formatAt(int position) const
{
    const auto it = std::upper_bound(m_formats.cbegin(), m_formats.cend(), position,
        [](int pos, const auto &format) { return pos < format.start; });
    if (it != m_formats.cbegin()) {
        const auto &format = *std::prev(it);
        if (position < format.start + format.length)
            return format.format;
    }
    static const QTextCharFormat fallback;
    return fallback;
}

void ShapeTextLayout::appendVertical(const Paragraph &paragraph, int start, int end, qreal advance)
{
    const auto &block = paragraph.format;
    const auto width = qMax(1.0, m_width - block.leftMargin() - block.rightMargin());
    QTextBoundaryFinder breaker(QTextBoundaryFinder::Grapheme, QStringView(m_text).mid(start, end - start));
    QList<int> positions{start};
    QList<qreal> offsets{0};
    qreal height = advance;
    const auto append = [&] {
        const qreal x = block.leftMargin() + alignmentOffset(block.alignment(), qMax(0.0, width - offsets.last()));
        for (auto &offset : offsets)
            offset += x;
        m_lines.append({positions.first(), positions.last(), m_extent, height, {}, positions, offsets});
        m_extent += leading(block, height);
    };
    for (auto next = breaker.toNextBoundary(); next >= 0; next = breaker.toNextBoundary()) {
        const auto font = logicalFont(formatAt(positions.last()), m_font);
        const qreal step = QFontMetricsF(font).lineSpacing();
        if (positions.size() > 1 && offsets.last() + step > width) {
            append();
            positions = {positions.last()};
            offsets = {0};
            height = advance;
        }
        height = qMax(height, step);
        offsets.append(offsets.last() + step);
        positions.append(start + int(next));
    }
    append();
}

const ShapeTextLayout::Line &ShapeTextLayout::lineAt(int position) const
{
    const auto next = std::upper_bound(m_lines.cbegin(), m_lines.cend(), position,
                                       [](int pos, const Line &line) { return pos < line.start; });
    return next == m_lines.cbegin() ? m_lines.first() : *std::prev(next);
}

qreal ShapeTextLayout::inlinePosition(const Line &line, int position) const
{
    const int at = qBound(line.start, position, line.end);
    if (m_vertical)
        return line.offsets.at(std::lower_bound(line.clusters.cbegin(), line.clusters.cend(), at) - line.clusters.cbegin());
    return line.text.isValid() ? line.text.cursorToX(at - line.start + line.text.textStart()) : line.offsets.first();
}

int ShapeTextLayout::positionOnLine(const Line &line, qreal x) const
{
    if (m_vertical) {
        const auto right = std::lower_bound(line.offsets.cbegin(), line.offsets.cend(), x);
        const auto i = right - line.offsets.cbegin();
        if (i == 0)
            return line.start;
        if (i == line.offsets.size())
            return line.end;
        return line.clusters.at(x - line.offsets.at(i - 1) < line.offsets.at(i) - x ? i - 1 : i);
    }
    return line.text.isValid() ? qBound(line.start, line.start + line.text.xToCursor(x) - line.text.textStart(), line.end)
                               : line.start;
}

QRectF ShapeTextLayout::caretRect(int position) const
{
    const auto &line = lineAt(position);
    const auto rect = m_origin.mapRect(QRectF(inlinePosition(line, position), line.top, 1, line.height));
    if (m_clip.isEmpty())
        return {};
    const auto x = qBound(m_clip.left(), rect.x(), qMax(m_clip.left(), m_clip.right() - rect.width()));
    const auto y = qBound(m_clip.top(), rect.y(), qMax(m_clip.top(), m_clip.bottom() - rect.height()));
    return QRectF(QPointF(x, y), rect.size()).intersected(m_clip);
}

int ShapeTextLayout::positionAt(QPointF point) const
{
    const auto local = m_origin.inverted().map(point);
    const auto next = std::upper_bound(m_lines.cbegin(), m_lines.cend(), local.y(),
                                       [](qreal y, const Line &line) { return y < line.top; });
    return positionOnLine(next == m_lines.cbegin() ? m_lines.first() : *std::prev(next), local.x());
}

int ShapeTextLayout::lineEdge(int position, bool end) const
{
    const auto &line = lineAt(position);
    return end ? line.end : line.start;
}

int ShapeTextLayout::moveAcrossLines(int position, int direction) const
{
    const auto &line = lineAt(position);
    const auto next = qBound(qsizetype(0), qsizetype(&line - m_lines.constData()) + direction, m_lines.size() - 1);
    return positionOnLine(m_lines.at(next), inlinePosition(line, position));
}

void ShapeTextLayout::paint(QPainter &painter, QColor color, const Selection *selection) const
{
    if (m_clip.isEmpty())
        return;
    painter.save();
    painter.setClipRect(m_clip, Qt::IntersectClip);
    painter.setWorldTransform(m_origin, true);
    painter.setPen(color);
    painter.setFont(m_font);
    const QColor highlight(164, 202, 241);
    for (const auto &[rect, brush] : m_backgrounds)
        painter.fillRect(rect, brush);
    if (m_vertical) {
        for (const auto &line : m_lines) {
            if (line.top >= m_height)
                break;
            for (qsizetype i = 0; i + 1 < line.clusters.size(); ++i) {
                const int from = line.clusters.at(i);
                const auto value = QStringView(m_text).mid(from, line.clusters.at(i + 1) - from);
                const auto &format = formatAt(from);
                const QRectF cell(line.offsets.at(i), line.top, line.offsets.at(i + 1) - line.offsets.at(i), line.height);
                const bool selected = selection && from >= selection->start && from < selection->end;
                if (selected || format.background().style() != Qt::NoBrush)
                    painter.fillRect(cell, selected ? QBrush(highlight) : format.background());
                painter.save();
                painter.translate(cell.center());
                painter.rotate(-90);
                painter.setFont(logicalFont(format, m_font));
                painter.setPen(selected ? QColor(23, 35, 55)
                    : (format.foreground().style() == Qt::NoBrush ? color : format.foreground().color()));
                painter.drawText(QRectF(-cell.height() / 2, -cell.width() / 2, cell.height(), cell.width()),
                                 Qt::AlignCenter, value.toString());
                painter.restore();
                if (selection && from >= selection->preeditStart && from < selection->preeditStart + selection->preeditLength)
                    painter.drawLine(cell.bottomLeft(), cell.bottomRight());
            }
        }
    } else {
        for (const auto &[start, layout] : m_paragraphs) {
            QList<QTextLayout::FormatRange> formats;
            const auto addFormat = [&](int from, int to, const QTextCharFormat &format) {
                const int a = qMax(0, from - start);
                const int b = qMin(int(layout->text().size()), to - start);
                if (b > a)
                    formats.append({a, b - a, format});
            };
            if (selection) {
                QTextCharFormat selected;
                selected.setBackground(highlight);
                selected.setForeground(QColor(23, 35, 55));
                addFormat(selection->start, selection->end, selected);
                QTextCharFormat preedit;
                preedit.setFontUnderline(true);
                addFormat(selection->preeditStart, selection->preeditStart + selection->preeditLength, preedit);
            }
            layout->draw(&painter, QPointF(), formats);
        }
    }
    painter.restore();
    if (selection && selection->caret >= 0)
        painter.fillRect(caretRect(selection->caret), QColor(35, 87, 163));
}
