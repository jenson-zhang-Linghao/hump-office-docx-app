#include "layout/DocumentLayout.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/DocumentAdapter.h"

#include <QAbstractTextDocumentLayout>
#include <QTextFrame>
#include <QTextLayout>
#include <QtMath>
#include <algorithm>
#include <utility>

namespace {

qreal lastLineTop(const QTextDocument &document, const QTextBlock &block)
{
    const auto top = document.documentLayout()->blockBoundingRect(block).top();
    const auto *layout = block.layout();
    return top + (layout->lineCount() > 0 ? layout->lineAt(layout->lineCount() - 1).y() : 0);
}

}

DocumentLayout::DocumentLayout(QTextDocument &body, QPaintDevice &device)
    : m_body(body), m_device(device), m_geometry(device)
{
    connect(&m_body, &QTextDocument::contentsChange, this, [this](int position, int removed, int added) {
        if (m_textChange)
            m_rebuildProjection = true;
        m_textChange = TextChange{position, removed, added};
        m_pagesDirty = true;
    });
    connect(&m_body, &QTextDocument::contentsChanged, this, [this] {
        if (!m_textChange)
            m_rebuildProjection = true;
        m_pagesDirty = true;
    });
}

void DocumentLayout::setSections(const QList<PageSection> &sections)
{
    m_sections = sections;
    m_bodyMargins.clear();
    for (const auto &section : m_sections)
        m_bodyMargins.append(bodyMargins(section));
    m_pagesDirty = true;
    m_rebuildProjection = true;
}

void DocumentLayout::setTables(const QList<Table> &tables)
{
    m_tables = tables;
    m_pagesDirty = true;
    m_rebuildProjection = true;
}

void DocumentLayout::invalidateProjection()
{
    m_rebuildProjection = true;
    m_pagesDirty = true;
}

void DocumentLayout::setShowEditingMarks(bool show)
{
    if (m_showEditingMarks == show)
        return;
    m_showEditingMarks = show;
    m_pagesDirty = true;
    m_rebuildProjection = true;
}

void DocumentLayout::setShowComments(bool show)
{
    if (m_showComments == show)
        return;
    m_showComments = show;
    m_pagesDirty = true;
    m_rebuildProjection = true;
}

void DocumentLayout::setPreedit(std::optional<Preedit> preedit)
{
    if (preedit && (!preedit->block.isValid() || preedit->block.document() != &m_body || preedit->text.isEmpty()))
        preedit.reset();
    if (preedit)
        preedit->offset = qBound(0, preedit->offset, preedit->block.length() - 1);
    m_preedit = std::move(preedit);
    m_preeditDirty = m_preedit.has_value();
    m_preeditParagraph.reset();
    m_preeditPreview.reset();
}

const QList<DocumentLayout::Page> &DocumentLayout::pages(bool commitParagraph) const
{
    ensurePages(commitParagraph);
    return m_pages;
}

qreal DocumentLayout::widestPage() const
{
    ensurePages();
    return m_widestPage;
}

void DocumentLayout::shiftSourcePositions(qsizetype index, int paragraph, int shift) const
{
    if (!shift)
        return;
    for (qsizetype i = index; i < qsizetype(m_groups.size()); ++i) {
        auto &group = m_groups.at(i);
        if (i != index)
            group.start += shift;
        group.end += shift;
        const auto first = i == index ? group.paragraphAt(paragraph) + 1 : 0;
        for (auto entry = first; entry < group.paragraphIndex.size(); ++entry)
            group.paragraphIndex.at(entry)->source += shift;
        for (auto &entry : group.editableTables) {
            if (entry.position > paragraph)
                entry.position += shift;
        }
    }
    for (qsizetype i = m_groups.at(index).firstPage; i < m_pages.size(); ++i) {
        auto &page = m_pages[i];
        for (auto &handle : page.tableHandles) {
            if (handle.position > paragraph)
                handle.position += shift;
        }
        for (auto &picture : page.pictures) {
            if (picture.position > paragraph)
                picture.position += shift;
        }
        for (auto &table : page.floatingTables) {
            if (table.position > paragraph)
                table.position += shift;
        }
    }
}

void DocumentLayout::ensurePages(bool commitParagraph) const
{
    if (!m_pagesDirty && !(commitParagraph && (m_pageParagraph || m_pageCell)))
        return;
    m_pagesDirty = false;
    m_preeditDirty = m_preedit.has_value();
    m_preeditParagraph.reset();
    m_preeditPreview.reset();
    std::optional<ProjectionUpdate> update;
    bool changedCellHeight = false;
    qsizetype groupIndex = 0;
    if (!m_rebuildProjection && m_cellHighlights.isEmpty() && !m_groups.empty() && m_textChange) {
        const auto index = &groupAtPosition(m_textChange->position) - m_groups.data();
        if (!commitParagraph && !m_pageCell && updatePageParagraph(index)) {
            m_textChange.reset();
            return;
        }
        if (!commitParagraph || m_pageCell) {
            switch (updatePageCell(index)) {
            case CellUpdate::SameGeometry:
                m_textChange.reset();
                if (!commitParagraph)
                    return;
                break;
            case CellUpdate::Reflow:
                m_textChange.reset();
                commitPageCell(true);
                changedCellHeight = true;
                break;
            case CellUpdate::None:
                break;
            }
        }
    }
    if (m_pageCell) {
        if (m_rebuildProjection)
            m_pageCell.reset();
        else
            commitPageCell();
        if (!m_rebuildProjection && !m_textChange)
            return;
    }
    const bool changedBreak = !m_rebuildProjection && !m_groups.empty() && m_cellHighlights.isEmpty()
        && m_textChange && updateProjectedParagraphBreak(&groupAtPosition(m_textChange->position) - m_groups.data());
    if (!changedBreak && m_pageParagraph)
        commitPageParagraph();
    if (!changedBreak && !m_rebuildProjection && !m_groups.empty() && m_cellHighlights.isEmpty() && m_textChange) {
        groupIndex = &groupAtPosition(m_textChange->position) - m_groups.data();
        update = updateProjectedParagraph(m_groups.at(groupIndex));
    }
    m_rebuildProjection = false;
    m_textChange.reset();
    m_sourceBlockCount = m_body.blockCount();
    if (update)
        shiftSourcePositions(groupIndex, update->source, update->sourceShift);
    if (update && update->samePageGeometry) {
        return;
    }
    std::vector<LayoutGroup> previousGroups;
    if (changedBreak || changedCellHeight || update)
        previousGroups = std::move(m_groups);
    m_cellHighlights.clear();
    m_highlightedCells.clear();
    m_groups.clear();
    m_pages.clear();
    m_sectionPageCounts.fill(0, m_sections.size());
    m_widestPage = 0;
    if (m_sections.isEmpty())
        return;

    if (!changedBreak)
        rebuildListLabels();
    struct SectionBoundary { int position; int section; };
    QList<SectionBoundary> boundaries{{0, 0}};
    m_sectionStarts = {m_body.begin()};
    int section = 0;
    const auto frame = m_body.rootFrame()->frameFormat();
    bool requiresProjection = frame.intProperty(DocumentAdapter::CharacterSpacingControl) != 0;
    const bool oneCachedSection = m_sections.size() == 1 && !previousGroups.empty();
    for (auto block = oneCachedSection ? QTextBlock() : m_body.begin(); block.isValid(); block = block.next()) {
        if (!requiresProjection && needsSectionProjection(block))
            requiresProjection = true;
        if (DocumentBlock::endsSection(block) && block.next().isValid() && section + 1 < m_sections.size()) {
            m_sectionStarts.append(block.next());
            boundaries.append({block.next().position(), ++section});
        }
    }

    QList<int> firstBoundaries{0};
    for (int i = 1; i < boundaries.size(); ++i) {
        const auto &section = m_sections.at(boundaries.at(i).section);
        const auto &previous = m_sections.at(boundaries.at(i - 1).section);
        if (section.start != SectionStart::Continuous || section.paper != previous.paper
            || section.layoutMargins() != previous.layoutMargins() || section.mirrorMargins != previous.mirrorMargins)
            firstBoundaries.append(i);
    }
    firstBoundaries.append(int(boundaries.size()));

    const bool hasEditableTables = !m_body.rootFrame()->childFrames().isEmpty();
    const QMarginsF sourceMargins(frame.leftMargin(), frame.topMargin(), frame.rightMargin(), frame.bottomMargin());
    qreal top = 0;
    for (int i = 0; i + 1 < firstBoundaries.size(); ++i) {
        const int first = firstBoundaries.at(i);
        const int end = firstBoundaries.at(i + 1);
        const auto &settings = m_sections.at(boundaries.at(first).section);
        const int startPosition = boundaries.at(first).position;
        const int endPosition = end < boundaries.size() ? boundaries.at(end).position : m_body.characterCount();
        const bool even = (m_pages.size() + 1) % 2 == 0;
        const bool insertBlank = i > 0 && ((settings.start == SectionStart::EvenPage && !even)
                                           || (settings.start == SectionStart::OddPage && even));
        if (insertBlank) {
            const auto previous = m_pages.last();
            m_pages.append({previous.paper, top, -1, 0, previous.section});
            top += previous.paper.height();
        }
        LayoutGroup group{nullptr, startPosition, endPosition, int(m_pages.size()), {}};
        auto geometry = settings;
        geometry.margins = settings.layoutMargins();
        for (int boundary = first; boundary < end; ++boundary) {
            const auto margins = m_bodyMargins.at(boundaries.at(boundary).section);
            geometry.margins.setTop(qMax(geometry.margins.top(), margins.top()));
            geometry.margins.setBottom(qMax(geometry.margins.bottom(), margins.bottom()));
        }
        auto *cached = size_t(i) < previousGroups.size() ? &previousGroups.at(i) : nullptr;
        if (cached && cached->start == startPosition && cached->end == endPosition && cached->layout) {
            group = std::move(*cached);
            group.firstPage = int(m_pages.size());
            resetSplitTablePadding(group);
        } else if (m_showEditingMarks || !m_body.isLayoutEnabled() || m_geometry.needsConversion() || requiresProjection || !m_listLabels.isEmpty()
            || hasEditableTables || !m_tables.isEmpty()
            || firstBoundaries.size() > 2 || geometry.paper != m_body.pageSize() || geometry.margins != sourceMargins)
            createSectionLayout(geometry, group);
        auto pictures = group.hasFloatingPictures || group.hasFloatingTables
            ? placePictures(geometry, group) : QList<PlacedPicture>{};
        const auto &document = group.document(m_body);
        const int count = qMax(1, document.pageCount());
        group.pageCount = count;
        const qreal height = settings.paper.height();
        QList<int> sections(count, boundaries.at(first).section);
        for (int boundary = first + 1; boundary < end; ++boundary) {
            const auto &entry = boundaries.at(boundary);
            const auto block = document.findBlock(group.project(entry.position));
            const auto previousBlock = document.findBlock(group.project(entry.position - 1));
            const int current = qFloor((document.documentLayout()->blockBoundingRect(block).top() + 0.01) / height);
            const int previous = qFloor((lastLineTop(document, previousBlock) + 0.01) / height);
            // The section already on the physical page owns its header and footer.
            const int page = qMax(current, previous + 1);
            std::fill(sections.begin() + qBound(0, page, count), sections.end(), entry.section);
        }
        for (int page = 0; page < count; ++page) {
            const auto &margins = geometry.margins;
            const bool swap = settings.mirrorMargins && (m_pages.size() + 1) % 2 == 0;
            const qreal left = swap ? margins.right() : margins.left();
            const QRectF body(left, margins.top(), settings.paper.width() - margins.left() - margins.right(),
                              height - margins.top() - margins.bottom());
            m_pages.append({settings.paper, top, i, page, sections.at(page), 0, 0, body, left - margins.left()});
            top += height;
        }
        for (auto &picture : pictures) {
            if (picture.page < 0 || picture.page >= count)
                continue;
            auto &page = m_pages[group.firstPage + picture.page];
            picture.rect.translate(page.horizontalShift, -page.localPage * height);
            if (!picture.clip.isNull())
                picture.clip.translate(page.horizontalShift, -page.localPage * height);
            page.pictures.append(std::move(picture));
        }
        placeTableHandles(group, document, count, height);
        if (group.hasFloatingTables)
            placeFloatingTables(group, document);
        placeTableDiagonals(group, document, count, height);
        placeTablePageBorders(group, document, height);
        if (m_tableGridlines)
            placeTableGridlines(group, document, count, height);
        m_groups.push_back(std::move(group));
    }

    qint64 number = 0;
    int previous = -1;
    for (auto &page : m_pages) {
        m_widestPage = qMax(m_widestPage, page.paper.width());
        if (!page.hasBody()) {
            ++number;
            continue;
        }
        const auto &settings = m_sections.at(page.section);
        if (page.section != previous && settings.firstPageNumber >= 0)
            number = settings.firstPageNumber - 1LL;
        page.pageInSection = ++m_sectionPageCounts[page.section];
        page.number = ++number;
        previous = page.section;
    }
}
