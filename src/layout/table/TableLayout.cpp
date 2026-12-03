#include "layout/table/TableLayout.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/PictureObject.h"
#include "layout/QtTextGeometry.h"
#include "layout/text/WordFont.h"
#include "model/table/Table.h"
#include "layout/table/TableWidths.h"

#include <QAbstractTextDocumentLayout>
#include <QFontMetricsF>
#include <QPainter>
#include <QTextBlock>
#include <QTextBoundaryFinder>
#include <QTextDocumentFragment>
#include <QTextTable>
#include <QtMath>
#include <algorithm>
#include <vector>

void TableLayout::appendPreviewCell(QTextCursor &cursor, const TableCell &cell, qreal width,
                                    qreal pageBodyHeight)
{
    bool reuseBlock = true;
    for (const auto &content : cell.content.blocks) {
        if (const auto *nested = std::get_if<std::shared_ptr<const Table>>(&content)) {
            auto *table = appendPreview(cursor, **nested, width, pageBodyHeight);
            cursor.setPosition(table->lastPosition() + 1);
            reuseBlock = true;
            continue;
        }
        const auto *protect = std::get_if<ProtectedBlock>(&content);
        const auto &paragraph = protect ? protect->placeholder : std::get<Paragraph>(content);
        auto format = paragraph.format;
        auto &document = *cursor.document();
        const auto *device = document.documentLayout()->paintDevice();
        const qreal dpi = device ? device->logicalDpiY() : 96;
        const int characters = format.intProperty(DocumentBlock::FirstLineChars);
        if (characters != 0)
            format.setTextIndent(WordFont::emSize(paragraph.textFormat, document.defaultFont(), dpi) * characters / 100);
        if (format.lineHeightType() == QTextBlockFormat::SingleHeight
            || format.lineHeightType() == QTextBlockFormat::ProportionalHeight) {
            qreal songHeight = 0;
            for (const auto &run : paragraph.runs) {
                if (!run.picture && QStringView(run.text).trimmed().isEmpty())
                    continue;
                const auto height = WordFont::songLineHeight(run.format, run.text, document.defaultFont(), dpi);
                if (run.picture || height <= 0 || (songHeight > 0 && songHeight != height)) {
                    songHeight = 0;
                    break;
                }
                songHeight = height;
            }
            if (songHeight > 0)
                format.setLineHeight(format.lineHeight(songHeight), QTextBlockFormat::FixedHeight);
        }
        WordFont::applyParagraphSpacing(format, paragraph.textFormat, document.defaultFont(), device);
        if (cell.format.boolProperty(TableHideEndMark) && &content == &cell.content.blocks.last()
            && std::ranges::all_of(paragraph.runs, [](const Run &run) { return run.text.isEmpty() && !run.picture; })) {
            format.setLineHeight(0, QTextBlockFormat::FixedHeight);
            format.setTopMargin(0);
            format.setBottomMargin(0);
        }
        format = m_geometry.paragraph(format);
        if (reuseBlock) {
            cursor.setBlockFormat(format);
            // The first block of a table cell shares its character format with the cell marker.
            cursor.setCharFormat(paragraph.textFormat);
        } else {
            cursor.insertBlock(format, paragraph.textFormat);
        }
        reuseBlock = false;
        for (const auto &run : paragraph.runs) {
            if (run.picture) {
                const auto usable = width - paragraph.format.leftMargin() - paragraph.format.rightMargin();
                PictureObject::insert(cursor, run.picture, run.format, QSizeF(qMax(1.0, usable), pageBodyHeight), true);
            } else {
                WordFont::insertText(cursor, run.text, WordFont::displayFormat(run.format, WordFont::hasEastAsianGlyph(run.text)),
                                     WordFont::spacingControl(document), device);
            }
        }
    }
}

class TableCellRenderer final : public QObject, public QTextObjectInterface
{
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    explicit TableCellRenderer(QTextDocument &owner) : QObject(&owner)
    {
        owner.documentLayout()->registerHandler(ObjectType, this);
    }

    void insert(QTextCursor &cursor, std::unique_ptr<QTextDocument> content,
                const QTextTableCellFormat &cell, qreal height)
    {
        const qreal usable = qMax(0.0, height - cell.topPadding() - cell.bottomPadding());
        const qreal extra = qMax(0.0, usable - content->size().height());
        const qreal align = cell.verticalAlignment() == QTextCharFormat::AlignBottom ? extra
            : cell.verticalAlignment() == QTextCharFormat::AlignMiddle ? extra / 2 : 0;
        const QSizeF size(content->textWidth(), usable);
        m_cells.push_back({std::move(content), size, {cell.leftPadding(), cell.topPadding()}, align, height});
        QTextCharFormat object;
        object.setObjectType(ObjectType);
        object.setFontPointSize(1);
        object.setProperty(CellId, int(m_cells.size() - 1));
        cursor.insertText(QString(QChar::ObjectReplacementCharacter), object);
    }

    QSizeF intrinsicSize(QTextDocument *, int, const QTextFormat &format) override
    {
        return {1, m_cells.at(format.intProperty(CellId)).height};
    }

    void drawObject(QPainter *painter, const QRectF &rectangle, QTextDocument *,
                    int, const QTextFormat &format) override
    {
        const auto &cell = m_cells.at(format.intProperty(CellId));
        painter->save();
        painter->translate(rectangle.topLeft() + cell.inset);
        painter->setClipRect(QRectF(QPointF(), cell.visible), Qt::IntersectClip);
        painter->translate(0, cell.align);
        QAbstractTextDocumentLayout::PaintContext context;
        cell.content->documentLayout()->draw(painter, context);
        painter->restore();
    }

private:
    static constexpr int ObjectType = QTextFormat::UserObject + 1;
    static constexpr int CellId = QTextFormat::UserProperty + 6;
    struct Cell
    {
        std::unique_ptr<QTextDocument> content;
        QSizeF visible;
        QPointF inset;
        qreal align;
        qreal height;
    };
    std::vector<Cell> m_cells;
};

std::unique_ptr<QTextDocument> TableLayout::measureCell(const TableCell &cell, const QTextDocument &tableDocument,
                                                       qreal width, qreal pageBodyHeight) const
{
    auto content = std::make_unique<QTextDocument>();
    content->setUndoRedoEnabled(false);
    content->setDefaultFont(tableDocument.defaultFont());
    content->setDefaultTextOption(tableDocument.defaultTextOption());
    content->setUseDesignMetrics(tableDocument.useDesignMetrics());
    content->setDocumentMargin(0);
    content->documentLayout()->setPaintDevice(tableDocument.documentLayout()->paintDevice());
    content->setTextWidth(qMax(1.0, width - cell.format.leftPadding() - cell.format.rightPadding()));
    QTextCursor cursor(content.get());
    cursor.beginEditBlock();
    TableLayout layout(m_geometry);
    layout.appendPreviewCell(cursor, cell, content->textWidth(), pageBodyHeight);
    cursor.endEditBlock();
    return content;
}

QTextTable *TableLayout::appendPreview(QTextCursor &cursor, const Table &preview, qreal availableWidth,
                                       qreal pageBodyHeight, qreal sideMargin)
{
    if (!m_previewRenderer)
        m_previewRenderer = new TableCellRenderer(*cursor.document());
    auto &renderer = *m_previewRenderer;
    auto format = preview.format;
    const auto alignment = format.alignment();
    const qreal indent = alignment == Qt::AlignLeft && preview.indent.type() != QTextLength::VariableLength
        ? qBound(0.0, preview.indent.value(availableWidth), availableWidth / 2) : 0;
    availableWidth = qMax(1.0, availableWidth - indent);
    const qreal requested = format.width().type() == QTextLength::VariableLength ? 0
        : format.width().value(availableWidth);
    QList<qreal> widths;
    for (const auto &column : preview.columns) {
        const auto width = column.preferredWidth;
        widths.append(width.type() == QTextLength::VariableLength ? column.gridWidth
            : width.value(requested > 0 ? requested : availableWidth));
    }
    qreal total = 0;
    qreal known = 0;
    int knownCount = 0;
    for (const auto width : widths) {
        if (width > 0) {
            known += width;
            ++knownCount;
        }
    }
    const qreal fallback = knownCount ? known / knownCount : availableWidth / widths.size();
    for (const auto width : widths)
        total += width > 0 ? width : fallback;
    // A centered fixed-width table may extend into the margins in Word.
    const qreal widthLimit = availableWidth + (TableWidths::isCenteredFixed(format) ? 2 * sideMargin : 0);
    const qreal fitted = qBound(1.0, requested > 0 ? requested : total, widthLimit);
    // Anchor the table to the section's content area, including for right and center alignment.
    const qreal offset = alignment == Qt::AlignRight ? availableWidth - fitted
        : alignment == Qt::AlignHCenter ? (availableWidth - fitted) / 2 : indent;
    format.setAlignment(Qt::AlignLeft);
    format.setLeftMargin(offset);
    format.setWidth(QTextLength(QTextLength::FixedLength, fitted + offset));
    QList<QTextLength> columns;
    for (const auto width : widths)
        columns.append(QTextLength(QTextLength::PercentageLength, (width > 0 ? width : fallback) * 100 / total));
    format.setColumnWidthConstraints(columns);
    const auto cellWidth = [&](const TableCell &cell) {
        qreal width = 0;
        for (int column = cell.column; column < cell.column + cell.columnSpan; ++column)
            width += columns.at(column).value(fitted);
        return width;
    };

    const bool hasRowRules = std::any_of(preview.rows.cbegin(), preview.rows.cend(),
        [](const TableRow &row) { return row.heightRule != TableRowHeightRule::Auto || row.keepOnPage; });
    struct CellLayout
    {
        int row;
        const TableCell &cell;
        std::unique_ptr<QTextDocument> content;
    };
    std::vector<CellLayout> cells;
    const int rowCount = int(preview.rows.size());
    QList<qreal> rowHeights(rowCount, 0);
    QList<int> coveredColumns(rowCount, 0);
    QList<bool> verticalMerges(rowCount, false);
    for (int row = 0; row < rowCount; ++row) {
        const auto &rule = preview.rows.at(row);
        for (const auto &cell : rule.cells) {
            auto &layout = cells.emplace_back(CellLayout{row, cell, {}});
            if (!hasRowRules)
                continue;
            coveredColumns[row] += cell.columnSpan;
            if (cell.rowSpan > 1) {
                std::fill(verticalMerges.begin() + row, verticalMerges.begin() + row + cell.rowSpan, true);
                continue;
            }
            if (rule.heightRule == TableRowHeightRule::Auto && !rule.keepOnPage && row >= preview.headerRows)
                continue;
            layout.content = measureCell(cell, *cursor.document(), cellWidth(cell), pageBodyHeight);
            const qreal height = layout.content->size().height() + cell.format.topPadding() + cell.format.bottomPadding();
            rowHeights[row] = qMax(rowHeights.at(row), height);
        }
    }
    qreal headerHeight = 0;
    if (hasRowRules) {
        for (int row = 0; row < rowCount; ++row) {
            const auto &rule = preview.rows.at(row);
            if (rule.heightRule == TableRowHeightRule::Exact && !verticalMerges.at(row))
                rowHeights[row] = rule.height;
            else if (rule.heightRule == TableRowHeightRule::Minimum)
                rowHeights[row] = qMax(rule.height, rowHeights.at(row));
            if (row < preview.headerRows)
                headerHeight += rowHeights.at(row);
        }
    }
    auto *table = cursor.insertTable(rowCount, int(columns.size()), m_geometry.table(format));
    for (const auto &entry : cells) {
        if (entry.cell.rowSpan > 1 || entry.cell.columnSpan > 1)
            table->mergeCells(entry.row, entry.cell.column, entry.cell.rowSpan, entry.cell.columnSpan);
    }
    for (auto &[row, entry, content] : cells) {
        auto cell = table->cellAt(row, entry.column);
        auto cellFormat = entry.format;
        auto text = cell.firstCursorPosition();
        if (content) {
            const auto &rule = preview.rows.at(row);
            const qreal height = rowHeights.at(row);
            const qreal available = pageBodyHeight - (row < preview.headerRows ? 0 : headerHeight);
            const bool exact = rule.heightRule == TableRowHeightRule::Exact;
            const bool keep = rule.keepOnPage && coveredColumns.at(row) == columns.size();
            if ((exact || keep) && !verticalMerges.at(row) && height + 1 < available) {
                cellFormat.setPadding(0);
                cellFormat.setVerticalAlignment(QTextCharFormat::AlignNormal);
                cell.setFormat(m_geometry.cell(cellFormat));
                renderer.insert(text, std::move(content), entry.format, height);
                continue;
            }
            if (rule.heightRule == TableRowHeightRule::Minimum) {
                const qreal natural = content->size().height() + cellFormat.topPadding() + cellFormat.bottomPadding();
                const qreal extra = qMax(0.0, rule.height - natural);
                const qreal top = cellFormat.verticalAlignment() == QTextCharFormat::AlignBottom ? extra
                    : cellFormat.verticalAlignment() == QTextCharFormat::AlignMiddle ? extra / 2 : 0;
                cellFormat.setTopPadding(cellFormat.topPadding() + top);
                cellFormat.setBottomPadding(cellFormat.bottomPadding() + extra - top);
            }
        }
        cell.setFormat(m_geometry.cell(cellFormat));
        const qreal usable = cellWidth(entry) - cellFormat.leftPadding() - cellFormat.rightPadding()
            - (cellFormat.leftBorder() + cellFormat.rightBorder()) / 2;
        appendPreviewCell(text, entry, qMax(1.0, usable), pageBodyHeight);
    }
    return table;
}

std::unique_ptr<QTextDocument> TableLayout::createCellDocument(const QTextDocument &parent, qreal textWidth)
{
    auto contents = std::make_unique<QTextDocument>();
    contents->setUndoRedoEnabled(false);
    contents->setDocumentMargin(0);
    auto frame = contents->rootFrame()->frameFormat();
    frame.setProperty(DocumentAdapter::CharacterSpacingControl,
                      parent.rootFrame()->frameFormat().intProperty(DocumentAdapter::CharacterSpacingControl));
    contents->rootFrame()->setFrameFormat(frame);
    contents->setDefaultFont(parent.defaultFont());
    contents->setDefaultTextOption(parent.defaultTextOption());
    contents->setUseDesignMetrics(parent.useDesignMetrics());
    contents->documentLayout()->setPaintDevice(parent.documentLayout()->paintDevice());
    contents->setTextWidth(textWidth);
    contents->setLayoutEnabled(false);
    return contents;
}

std::unique_ptr<QTextDocument> TableLayout::copyEditableCell(const QTextTableCell &cell,
                                                           const QTextDocument &document, qreal width)
{
    auto contents = createCellDocument(document, width);
    PictureObject::registerRenderer(*contents);
    auto selected = cell.firstCursorPosition();
    const auto paragraph = selected.blockFormat();
    const auto character = selected.blockCharFormat();
    selected.setPosition(cell.lastPosition(), QTextCursor::KeepAnchor);
    QTextCursor copy(contents.get());
    copy.insertFragment(QTextDocumentFragment(selected));
    copy.setPosition(0);
    copy.setBlockFormat(paragraph);
    copy.setBlockCharFormat(character);
    contents->setLayoutEnabled(true);
    return contents;
}

void TableLayout::updateEditableCellHeight(QTextTableCell target, const QTextTableCell &source,
                                           qreal textWidth, qreal tablePadding) const
{
    const auto original = source.format().toTableCellFormat();
    const qreal minimumHeight = original.doubleProperty(TableCellMinimumHeight);
    if (minimumHeight <= 0 || source.rowSpan() != 1)
        return;

    const qreal top = original.hasProperty(QTextFormat::TableCellTopPadding) ? original.topPadding() : tablePadding;
    const qreal bottom = original.hasProperty(QTextFormat::TableCellBottomPadding) ? original.bottomPadding() : tablePadding;
    const auto &document = *target.firstCursorPosition().document();
    const qreal naturalHeight = copyEditableCell(target, document, textWidth)->size().height() + top + bottom;
    const bool exact = original.intProperty(TableCellHeightRule) == int(TableRowHeightRule::Exact);
    const qreal border = exact ? 0 : qCeil((original.topBorder() + original.bottomBorder()) / 2);
    // The text remains editable even when it outgrows a fixed height in Word.
    const qreal extra = qMax(0.0, minimumHeight - naturalHeight - border);
    const qreal above = original.verticalAlignment() == QTextCharFormat::AlignBottom ? extra
        : original.verticalAlignment() == QTextCharFormat::AlignMiddle ? extra / 2 : 0;
    auto format = target.format().toTableCellFormat();
    format.setTopPadding(m_geometry.length(top + above) + format.doubleProperty(TableSplitTopPadding));
    format.setBottomPadding(m_geometry.length(bottom + extra - above));
    if (format != target.format())
        target.setFormat(format);
}

QTextTable *TableLayout::appendEditable(QTextCursor &cursor, const QTextTable &source, qreal width, qreal em,
                                        const CellWriter &writeCell, qreal sideMargin) const
{
    auto format = source.format();
    const auto widths = TableWidths::fit(source, width + 2 * sideMargin);
    const auto alignment = format.hasProperty(TableFloatingPlacement) ? Qt::AlignLeft : format.alignment();
    const qreal extra = qFloor(width) - 1 - widths.content - widths.left - widths.right;
    const qreal offset = alignment.testFlag(Qt::AlignRight) ? qMax(0.0, extra)
        : alignment.testFlag(Qt::AlignHCenter) ? qMax(-sideMargin, extra / 2) : 0;
    // Resolve alignment against the body or parent cell, not Qt's document width.
    format.setAlignment(Qt::AlignLeft);
    format.setLeftMargin(widths.left + offset);
    format.setRightMargin(widths.right);
    format.setWidth(QTextLength(QTextLength::FixedLength, widths.content + widths.left + widths.right + offset));
    format.setColumnWidthConstraints(widths.columns);
    auto *table = cursor.insertTable(source.rows(), source.columns(), m_geometry.table(format));
    for (int row = 0; row < source.rows(); ++row) {
        for (int column = 0; column < source.columns(); ++column) {
            const auto cell = source.cellAt(row, column);
            if (cell.row() == row && cell.column() == column && (cell.rowSpan() > 1 || cell.columnSpan() > 1))
                table->mergeCells(row, column, cell.rowSpan(), cell.columnSpan());
        }
    }
    for (int row = 0; row < source.rows(); ++row) {
        for (int column = 0; column < source.columns(); ++column) {
            const auto from = source.cellAt(row, column);
            if (from.row() != row || from.column() != column)
                continue;
            auto to = table->cellAt(row, column);
            auto cell = from.format().toTableCellFormat();
            const qreal columnWidth = widths.widthOf(column, from.columnSpan());
            // Large fixed padding makes Qt grow narrow columns beyond the page margins.
            const qreal borders = qCeil((cell.leftBorder() + cell.rightBorder()) / 2);
            const qreal paddingLimit = qMax(0.0, (columnWidth - borders - em) / 2);
            const qreal leftPadding = qMin(paddingLimit, cell.hasProperty(QTextFormat::TableCellLeftPadding)
                ? cell.leftPadding() : format.cellPadding());
            const qreal rightPadding = qMin(paddingLimit, cell.hasProperty(QTextFormat::TableCellRightPadding)
                ? cell.rightPadding() : format.cellPadding());
            cell.setLeftPadding(leftPadding);
            cell.setRightPadding(rightPadding);
            const qreal textWidth = qMax(1.0, columnWidth - leftPadding - rightPadding - borders);
            to.setFormat(m_geometry.cell(cell));
            auto text = to.firstCursorPosition();
            writeCell(text, from, to, textWidth);
            updateEditableCellHeight(to, from, textWidth, format.cellPadding());
        }
    }
    cursor.setPosition(table->lastPosition() + 1);
    return table;
}

QTextCharFormat TableLayout::fitCellGlyphs(QTextCharFormat format, const QString &text, qreal width,
                              const QFont &defaultFont, const QPaintDevice &device)
{
    if (width <= 0 || text.isEmpty())
        return format;
    auto font = format.font().resolve(defaultFont);
    const QFontMetricsF metrics(font, &device);
    if (metrics.horizontalAdvance(text) <= width)
        return format;
    const auto widestGlyph = [&](const QFontMetricsF &measure) {
        QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, text);
        qreal advance = 0;
        qsizetype start = 0;
        for (qsizetype end = finder.toNextBoundary(); end >= 0; end = finder.toNextBoundary()) {
            advance = qMax(advance, measure.horizontalAdvance(text.mid(start, end - start)));
            start = end;
        }
        return advance;
    };
    const qreal advance = widestGlyph(metrics);
    if (advance <= width)
        return format;
    // Preserve the source format while making oversized glyphs fit the displayed column.
    const int stretch = qMax(1, qFloor((font.stretch() > 0 ? font.stretch() : 100) * width / advance));
    format.setFontStretch(stretch);
    font.setStretch(stretch);
    const qreal stretched = widestGlyph(QFontMetricsF(font, &device));
    if (stretched > width) {
        if (font.pixelSize() > 0)
            format.setProperty(QTextFormat::FontPixelSize, qMax(1, qFloor(font.pixelSize() * width / stretched)));
        else
            format.setFontPointSize(qMax(1.0, font.pointSizeF() * width / stretched));
    }
    return format;
}

qreal TableLayout::cellContentWidth(const QTextTable &table, const QTextTableCell &cell) const
{
    const auto format = cell.format().toTableCellFormat();
    const auto columns = table.format().columnWidthConstraints();
    qreal width = 0;
    for (int column = cell.column(); column < cell.column() + cell.columnSpan(); ++column)
        width += columns.value(column).rawValue();
    const qreal padding = m_geometry.documentLength(format.leftPadding() + format.rightPadding());
    const qreal borders = qCeil(m_geometry.documentLength(format.leftBorder() + format.rightBorder()) / 2);
    return m_geometry.documentLength(width) - padding - borders;
}

#include "TableLayout.moc"
