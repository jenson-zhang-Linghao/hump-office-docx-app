#include "layout/DocumentLayout.h"
#include "editor/qt/PictureObject.h"
#include "layout/text/WordFont.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QTextLayout>

namespace {
QString formatPageNumber(qint64 number, const QString &format)
{
    if ((format == u"upperLetter" || format == u"lowerLetter") && number > 0) {
        QString label;
        for (qint64 value = number; value > 0; value = (value - 1) / 26)
            label.prepend(QChar(char16_t(u'A' + (value - 1) % 26)));
        return format == u"lowerLetter" ? label.toLower() : label;
    }
    if ((format == u"upperRoman" || format == u"lowerRoman") && number > 0 && number < 4000) {
        static constexpr int values[] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
        static constexpr QStringView labels[] = {u"M", u"CM", u"D", u"CD", u"C", u"XC", u"L", u"XL", u"X", u"IX", u"V", u"IV", u"I"};
        QString label;
        for (std::size_t i = 0; i < std::size(values); ++i) {
            for (; number >= values[i]; number -= values[i])
                label += labels[i];
        }
        return format == u"lowerRoman" ? label.toLower() : label;
    }
    if (format == u"decimalZero")
        return QString::number(number).rightJustified(2, u'0');
    return QString::number(number);
}
}

QString DocumentLayout::pageLabel(int index) const
{
    const auto &list = pages();
    if (index < 0 || index >= list.size())
        return {};
    const auto &page = list.at(index);
    return formatPageNumber(page.number, m_sections.at(page.section).numberFormat);
}

std::unique_ptr<QTextDocument> DocumentLayout::createBandLayout(const PageSection &section, const Story &band,
                                                            qint64 number, int sectionPages, int totalPages) const
{
    auto document = std::make_unique<QTextDocument>();
    document->setUndoRedoEnabled(false);
    document->setLayoutEnabled(false);
    document->setDefaultFont(m_body.defaultFont());
    auto textOption = m_body.defaultTextOption();
    if (m_showEditingMarks)
        textOption.setFlags(textOption.flags() | QTextOption::ShowTabsAndSpaces | QTextOption::ShowLineAndParagraphSeparators);
    textOption.setTabStopDistance(m_geometry.length(textOption.tabStopDistance()));
    document->setDefaultTextOption(textOption);
    document->setUseDesignMetrics(m_body.useDesignMetrics());
    document->setDocumentMargin(0);
    document->documentLayout()->setPaintDevice(&m_device);
    const auto margins = section.layoutMargins();
    const auto width = section.paper.width() - margins.left() - margins.right();
    document->setTextWidth(qMax(1.0, width));
    const auto compression = WordFont::spacingControl(m_body);
    QTextCursor cursor(document.get());
    bool first = true;
    for (const auto &block : band.blocks) {
        const auto *paragraph = std::get_if<Paragraph>(&block);
        if (!paragraph)
            continue;
        auto format = paragraph->format;
        WordFont::applyParagraphSpacing(format, paragraph->textFormat, m_body.defaultFont(), &m_device, section.lineGridPitch);
        if (first) {
            cursor.setBlockFormat(m_geometry.paragraph(format));
            cursor.setBlockCharFormat(paragraph->textFormat);
            first = false;
        } else {
            cursor.insertBlock(m_geometry.paragraph(format), paragraph->textFormat);
        }
        for (const auto &run : paragraph->runs) {
            if (run.picture) {
                const auto distance = band.kind == StoryKind::Header ? section.headerDistance : section.footerDistance;
                const auto margin = band.kind == StoryKind::Header ? margins.top() : margins.bottom();
                const auto usable = width - paragraph->format.leftMargin() - paragraph->format.rightMargin();
                PictureObject::insert(cursor, run.picture, run.format,
                                      QSizeF(qMax(1.0, usable), margin > distance ? margin - distance : section.paper.height()));
                continue;
            }
            QString text = run.text;
            if (run.field == PageField::Page)
                text = formatPageNumber(number, run.numberFormat.isEmpty() ? section.numberFormat : run.numberFormat);
            else if (run.field == PageField::PageCount)
                text = formatPageNumber(totalPages, run.numberFormat);
            else if (run.field == PageField::SectionPageCount)
                text = formatPageNumber(sectionPages, run.numberFormat);
            WordFont::insertText(cursor, text, run.format, compression, &m_device);
        }
    }
    document->setLayoutEnabled(true);
    return document;
}

QMarginsF DocumentLayout::bodyMargins(const PageSection &section) const
{
    auto margins = section.layoutMargins();
    for (int slot = 0; slot < 3; ++slot) {
        if ((slot == 1 && !section.differentFirst) || (slot == 2 && !section.differentEven))
            continue;
        // Measure with room for multiple digits so field updates usually fit the same layout.
        const auto reserve = [&](const Story &band, qreal distance, qreal minimum, qreal opposite) {
            const auto document = createBandLayout(section, band, 888, 888, 888);
            const auto *last = std::get_if<Paragraph>(&band.blocks.last());
            const qreal border = last ? last->bottomBorder.offset + last->bottomBorder.width : 0;
            const auto limit = qMin(section.paper.height() * 0.45, section.paper.height() - opposite - 1);
            return qMax(minimum, qMin(limit, distance + document->size().height() + border + 2));
        };
        if (const auto &header = section.headers[slot]; header && !header->blocks.isEmpty() && section.margins.top() >= 0)
            margins.setTop(reserve(*header, section.headerDistance, margins.top(), margins.bottom()));
        if (const auto &footer = section.footers[slot]; footer && !footer->blocks.isEmpty() && section.margins.bottom() >= 0)
            margins.setBottom(reserve(*footer, section.footerDistance, margins.bottom(), margins.top()));
    }
    return margins;
}

std::optional<DocumentLayout::PageBandLayout> DocumentLayout::pageBand(const Page &page, bool header) const
{
    const auto &section = m_sections.at(page.section);
    const int slot = section.differentFirst && page.pageInSection == 1 ? 1
        : section.differentEven && page.pageInSection % 2 == 0 ? 2 : 0;
    const auto &band = (header ? section.headers : section.footers)[slot];
    if (!band || band->blocks.isEmpty())
        return {};
    auto document = createBandLayout(section, *band, page.number, m_sectionPageCounts.at(page.section), int(m_pages.size()));
    const qreal y = header ? section.headerDistance : page.paper.height() - section.footerDistance - document->size().height();
    return PageBandLayout{std::move(document), band.get(), y, header};
}

std::optional<DocumentLayout::BandText> DocumentLayout::bandText(int index, bool header) const
{
    ensurePages();
    if (index < 0 || index >= m_pages.size() || !m_pages.at(index).hasBody())
        return {};
    auto band = pageBand(m_pages.at(index), header);
    if (!band)
        return {};
    return BandText{std::move(band->document), band->story->partName, band->header};
}

std::optional<DocumentLayout::BandText> DocumentLayout::bandTextAt(int index, QPointF point) const
{
    ensurePages();
    if (index < 0 || index >= m_pages.size() || !m_pages.at(index).hasBody())
        return {};
    const auto &page = m_pages.at(index);
    if (page.body.contains(point))
        return {};
    auto band = pageBand(page, point.y() < page.body.top());
    if (!band || !QRectF(QPointF(page.body.left(), band->y), band->document->size()).contains(point))
        return {};
    return BandText{std::move(band->document), band->story->partName, band->header};
}

QList<PlacedPicture> DocumentLayout::bandPictures(const Page &page, const PageBandLayout &band) const
{
    QList<PlacedPicture> pictures;
    const auto *layout = band.document->documentLayout();
    const QPointF origin(page.body.left(), band.y);
    const bool insideLeft = (m_groups.at(page.group).firstPage + page.localPage) % 2 == 0;
    for (auto block = band.document->begin(); block.isValid(); block = block.next()) {
        for (auto entry = block.begin(); !entry.atEnd(); ++entry) {
            const auto fragment = entry.fragment();
            const auto picture = PictureObject::fromFormat(fragment.charFormat());
            if (!picture || !picture->anchor || picture->hidden)
                continue;
            const auto paragraph = layout->blockBoundingRect(block).translated(origin);
            const int offset = fragment.position() - block.position();
            const auto line = block.layout()->lineForTextPosition(offset);
            const auto rect = AnchorLayout::place(*picture, {QRectF(QPointF(), page.paper), page.body,
                page.body, paragraph, line.rect().translated(paragraph.topLeft()),
                paragraph.left() + line.cursorToX(offset), insideLeft});
            pictures.append({picture, rect, -1, page.localPage});
        }
    }
    return pictures;
}

void DocumentLayout::drawPageBand(QPainter &painter, const Page &page, const PageBandLayout &band,
                                  const QPalette &palette) const
{
    const auto &section = m_sections.at(page.section);
    auto *layout = band.document->documentLayout();
    const bool header = band.header;
    painter.save();
    const qreal margin = header ? section.margins.top() : section.margins.bottom();
    if (margin >= 0) {
        const qreal bandTop = header ? 0 : page.body.bottom();
        const qreal bandBottom = header ? page.body.top() : page.paper.height();
        painter.setClipRect(QRectF(0, bandTop, page.paper.width(), bandBottom - bandTop), Qt::IntersectClip);
    }
    painter.translate(page.body.left(), band.y);
    QAbstractTextDocumentLayout::PaintContext context;
    context.palette = palette;
    layout->draw(&painter, context);
    auto block = band.document->begin();
    const auto width = page.body.width();
    for (const auto &entry : band.story->blocks) {
        const auto *paragraph = std::get_if<Paragraph>(&entry);
        if (!paragraph)
            continue;
        if (const auto &border = paragraph->bottomBorder; border.color.isValid()) {
            const auto rect = layout->blockBoundingRect(block);
            const qreal line = rect.bottom() + border.offset + border.width / 2;
            painter.setPen(QPen(border.color, border.width));
            painter.drawLine(QPointF(rect.left(), line), QPointF(width - paragraph->format.rightMargin(), line));
        }
        block = block.next();
    }
    painter.restore();
}
