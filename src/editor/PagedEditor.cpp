#include "editor/PagedEditor.h"
#include "io/docx/DocxFile.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/PictureObject.h"
#include "layout/table/TableWidths.h"
#include "model/table/CellBorders.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QCursor>
#include <QInputMethod>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QTextLayout>
#include <QTextTable>
#include <QTransform>
#include <QWheelEvent>
#include <QtMath>
#include <algorithm>

namespace {
using namespace Qt::StringLiterals;
constexpr int PageGap = 20;
constexpr int ScrollLinePixels = 32;

QTextCharFormat insertionFormat(QTextCharFormat format)
{
    if (PictureObject::fromFormat(format)) {
        format = PictureObject::textFormat(format);
        format.clearProperty(DocumentAdapter::SourceRun);
    } else if (format.isTableCellFormat()) {
        // At the start of an empty cell Qt returns the cell marker's format.
        format.clearProperty(QTextFormat::ObjectType);
        format.clearProperty(QTextFormat::ObjectIndex);
        format.clearProperty(QTextFormat::TextVerticalAlignment);
        format.clearBackground();
        for (int property = QTextFormat::TableCellRowSpan; property <= QTextFormat::TableCellRightBorderBrush; ++property)
            format.clearProperty(property);
        for (int property : {TableSourceCell, TableCellMinimumHeight, TableCellHeightRule, TableCellMetricEdits,
                             CellBorders::Edited, CellBorders::DiagonalDown, CellBorders::DiagonalUp})
            format.clearProperty(property);
    }
    format.clearProperty(RevisionMark::Property);
    return Reference::textFormat(format);
}

void drawTableHandle(QPainter &painter, const QRectF &rect)
{
    painter.fillRect(rect, QColor(u"#f4f7fb"_s));
    QPen pen(QColor(u"#2e75b6"_s));
    pen.setCosmetic(true);
    painter.setPen(pen);
    painter.drawRect(rect);
    const auto center = rect.center();
    painter.drawLine(center - QPointF(3, 0), center + QPointF(3, 0));
    painter.drawLine(center - QPointF(0, 3), center + QPointF(0, 3));
}

QImage layoutDevice()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    return device;
}

void drawPageGuides(QPainter &painter, const QRectF &body)
{
    constexpr qreal mark = 20;
    painter.save();
    QPen corner(QColor(u"#8b0000"_s));
    corner.setCosmetic(true);
    painter.setPen(corner);
    painter.drawLine(body.topLeft() - QPointF(mark, 0), body.topLeft());
    painter.drawLine(body.topLeft() - QPointF(0, mark), body.topLeft());
    painter.drawLine(body.topRight() + QPointF(mark, 0), body.topRight());
    painter.drawLine(body.topRight() - QPointF(0, mark), body.topRight());
    painter.drawLine(body.bottomLeft() - QPointF(mark, 0), body.bottomLeft());
    painter.drawLine(body.bottomLeft() + QPointF(0, mark), body.bottomLeft());
    painter.drawLine(body.bottomRight() + QPointF(mark, 0), body.bottomRight());
    painter.drawLine(body.bottomRight() + QPointF(0, mark), body.bottomRight());
    painter.restore();
}

struct NavigationKey
{
    QKeySequence::StandardKey move;
    QKeySequence::StandardKey select;
    QTextCursor::MoveOperation operation;
};

constexpr NavigationKey NavigationKeys[] = {
    {QKeySequence::MoveToNextChar, QKeySequence::SelectNextChar, QTextCursor::Right},
    {QKeySequence::MoveToPreviousChar, QKeySequence::SelectPreviousChar, QTextCursor::Left},
    {QKeySequence::MoveToNextWord, QKeySequence::SelectNextWord, QTextCursor::WordRight},
    {QKeySequence::MoveToPreviousWord, QKeySequence::SelectPreviousWord, QTextCursor::WordLeft},
    {QKeySequence::MoveToNextLine, QKeySequence::SelectNextLine, QTextCursor::Down},
    {QKeySequence::MoveToPreviousLine, QKeySequence::SelectPreviousLine, QTextCursor::Up},
    {QKeySequence::MoveToStartOfLine, QKeySequence::SelectStartOfLine, QTextCursor::StartOfLine},
    {QKeySequence::MoveToEndOfLine, QKeySequence::SelectEndOfLine, QTextCursor::EndOfLine},
    {QKeySequence::MoveToStartOfBlock, QKeySequence::SelectStartOfBlock, QTextCursor::StartOfBlock},
    {QKeySequence::MoveToEndOfBlock, QKeySequence::SelectEndOfBlock, QTextCursor::EndOfBlock},
    {QKeySequence::MoveToStartOfDocument, QKeySequence::SelectStartOfDocument, QTextCursor::Start},
    {QKeySequence::MoveToEndOfDocument, QKeySequence::SelectEndOfDocument, QTextCursor::End},
};
}

PagedEditor::PagedEditor(QWidget *parent)
    : QAbstractScrollArea(parent), m_layoutDevice(layoutDevice()),
      m_layout(m_document, m_layoutDevice)
{
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_InputMethodEnabled);
    viewport()->setCursor(Qt::IBeamCursor);
    viewport()->setMouseTracking(true);
    m_pictureScroll.setInterval(35);
    connect(&m_pictureScroll, &QTimer::timeout, this, &PagedEditor::scrollPictureDrag);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    verticalScrollBar()->setSingleStep(ScrollLinePixels);
    horizontalScrollBar()->setSingleStep(ScrollLinePixels);
    // The projected document owns visual layout. Keep the source for editing
    // and undo without scheduling a second pagination pass on every change.
    m_document.documentLayout()->setPaintDevice(&m_layoutDevice);
    m_document.setLayoutEnabled(false);
    connect(&m_document, &QTextDocument::contentsChanged, this, [this] {
        if (!m_updatingTypedText)
            viewport()->update();
    });
    m_blink.setInterval(qMax(QApplication::cursorFlashTime() / 2, 250));
    connect(&m_blink, &QTimer::timeout, this, [this] {
        m_caretVisible = !m_caretVisible;
        const auto caret = m_shapeTextEdit
            ? shapeTextInputQuery(Qt::ImCursorRectangle).toRectF().translated(-viewport()->pos())
            : toViewport(m_layout.locateCursor(m_cursor.position(), m_preeditCursor));
        viewport()->update(caret.toAlignedRect().adjusted(-2, -2, 2, 2));
    });
}

void PagedEditor::load(DocxFile &file)
{
    finishComposition();
    endShapeTextEditing();
    m_shapeDraw.reset();
    if (m_formatPainterActive)
        stopFormatPainter();
    m_formatSample.reset();
    m_selection.clearFlow();
    m_commentDocumentRevision = -1;
    m_indexedRevision = -1;
    m_referenceRevision = -1;
    m_lastFootnote = -1;
    m_currentComment = -1;
    m_commentDraftRange = {};
    m_typingRevision = {};
    m_file = &file;
    file.populate(m_document);
    const auto &model = file.model();
    m_layout.setSections(model.sections);
    m_layout.setTables(file.tables());
    m_layout.setNumbering(model.numbering);
    if (hasReferenceGroup(Reference::Group::Contents)) {
        m_document.setUndoRedoEnabled(false);
        refreshReferenceValues(true, true);
        m_document.setUndoRedoEnabled(true);
        m_document.setModified(false);
    }
    m_cursor = QTextCursor(&m_document);
    m_selecting = false;
    m_pictureDrag.reset();
    m_pictureScroll.stop();
    m_tableResize.reset();
    if (model.settings.savedZoom > 0) {
        m_zoomMode = ZoomMode::Manual;
        m_zoom = qBound(MinZoom, model.settings.savedZoom, MaxZoom);
        emit zoomModeChanged();
    }
    updateScrollBars();
    verticalScrollBar()->setValue(0);
    horizontalScrollBar()->setValue(0);
    updateFitZoom(1);
    cursorChanged();
    emit documentLoaded();
    emit viewGeometryChanged();
}

QString PagedEditor::characterFontFamily() const
{
    const auto &active = textEditor();
    const auto &cursor = active.cursor();
    const auto format = cursor.charFormat();
    const auto eastAsian = format.stringProperty(DocumentBlock::EastAsianFont);
    if (!eastAsian.isEmpty()) {
        const auto block = cursor.block();
        const int position = qMax(block.position(), cursor.position() - 1);
        const auto character = active.document().characterAt(position);
        uint code = character.unicode();
        if (character.isLowSurrogate() && position > block.position()) {
            const auto previous = active.document().characterAt(position - 1);
            if (previous.isHighSurrogate())
                code = QChar::surrogateToUcs4(previous, character);
        }
        const auto script = QChar::script(code);
        if (script == QChar::Script_Han || script == QChar::Script_Hiragana
            || script == QChar::Script_Katakana || script == QChar::Script_Hangul)
            return eastAsian;
    }
    return format.font().resolve(active.document().defaultFont()).family();
}

bool PagedEditor::canEdit() const
{
    return !m_selection.hasFlow() && !m_selection.hasCellSelection() && editableRange(m_cursor);
}

bool PagedEditor::canFormat() const
{
    return m_shapeTextEdit || (hasSelection() ? !m_selection.textRanges().isEmpty() : canEdit());
}

bool PagedEditor::canPaste() const
{
    return hasSelection() ? m_selection.canRemove() : canEdit();
}

bool PagedEditor::canCut() const
{
    return m_selection.canRemove();
}

int PagedEditor::pageCount() const
{
    return qMax(1, int(m_layout.pages().size()));
}

int PagedEditor::currentPage() const
{
    return m_layout.locateCursor(m_cursor.position(), m_preeditCursor).page + 1;
}

int PagedEditor::viewportPage() const
{
    return pageAtViewportY((viewport()->height() + PageGap) / 2.0) + 1;
}

qsizetype PagedEditor::characterCount() const
{
    return m_file ? m_file->bodyCharacterCount(m_document) : 0;
}

QPointF PagedEditor::pageOrigin(int index) const
{
    const auto &page = m_layout.pages().at(index);
    const qreal width = page.paper.width() * scale();
    return {qMax(qreal(OuterMargin), (viewport()->width() - width) / 2) - horizontalScrollBar()->value(),
            OuterMargin + page.top * scale() + index * PageGap - verticalScrollBar()->value()};
}

int PagedEditor::pageAtViewportY(qreal y) const
{
    int low = 0;
    int high = int(m_layout.pages().size()) - 1;
    while (low < high) {
        const int middle = low + (high - low + 1) / 2;
        if (pageOrigin(middle).y() <= y)
            low = middle;
        else
            high = middle - 1;
    }
    return low;
}

bool PagedEditor::isOnPaper(QPointF point) const
{
    return viewPage(pageAtViewportY(point.y()) + 1).paper.contains(point);
}

QRectF PagedEditor::toViewport(const DocumentLayout::CursorLocation &location) const
{
    if (m_layout.pages().isEmpty())
        return {};
    const auto origin = pageOrigin(location.page);
    const auto &rect = location.rect;
    return {origin.x() + rect.x() * scale(), origin.y() + rect.y() * scale(),
            rect.width() * scale(), rect.height() * scale()};
}

int PagedEditor::positionAt(QPointF point) const
{
    if (m_layout.pages().isEmpty())
        return m_cursor.position();
    const int index = pageAtViewportY(point.y());
    return m_layout.positionAt(index, (point - pageOrigin(index)) / scale(), m_cursor.position());
}

int PagedEditor::tableHandleAt(QPointF point) const
{
    const auto &pages = m_layout.pages();
    if (pages.isEmpty())
        return -1;
    const int page = pageAtViewportY(point.y());
    const auto local = (point - pageOrigin(page)) / scale();
    for (const auto &handle : pages.at(page).tableHandles) {
        if (handle.rect.contains(local))
            return handle.position;
    }
    return -1;
}

void PagedEditor::updateScrollBars()
{
    const auto &pages = m_layout.pages();
    qreal totalHeight = 0;
    if (!pages.isEmpty()) {
        const auto &last = pages.last();
        totalHeight = 2 * OuterMargin + (last.top + last.paper.height()) * scale() + (pages.size() - 1) * PageGap;
    }
    horizontalScrollBar()->setPageStep(viewport()->width());
    horizontalScrollBar()->setRange(0, qMax(0, qCeil(m_layout.widestPage() * scale()) + 2 * OuterMargin - viewport()->width()));
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setRange(0, qMax(0, qCeil(totalHeight) - viewport()->height()));
    viewport()->update();
    updateViewportStatus();
}

void PagedEditor::updateViewportStatus()
{
    const int page = viewportPage();
    const int totalPages = pageCount();
    if (page == m_reportedPage && totalPages == m_reportedPageCount && m_zoom == m_reportedZoom)
        return;
    m_reportedPage = page;
    m_reportedPageCount = totalPages;
    m_reportedZoom = m_zoom;
    emit viewportChanged(page, totalPages, m_zoom);
}

void PagedEditor::revealCursor()
{
    const auto rect = m_shapeTextEdit
        ? shapeTextInputQuery(Qt::ImCursorRectangle).toRectF().translated(-viewport()->pos())
        : toViewport(m_layout.locateCursor(m_cursor.position(), m_preeditCursor));
    if (rect.isEmpty())
        return;
    const auto reveal = [](QScrollBar *bar, qreal low, qreal high, int extent) {
        constexpr int inset = 14;
        if (low < inset)
            bar->setValue(bar->value() + qFloor(low) - inset);
        else if (high > extent - inset)
            bar->setValue(bar->value() + qCeil(high) - extent + inset);
    };
    reveal(horizontalScrollBar(), rect.left(), rect.right(), viewport()->width());
    reveal(verticalScrollBar(), rect.top(), rect.bottom(), viewport()->height());
}

void PagedEditor::cursorChanged(bool reveal, bool keepColumn, bool textEdited)
{
    syncShapeTextEditing();
    if (!keepColumn)
        m_preferredColumn.reset();
    m_caretVisible = true;
    if (hasFocus() && QApplication::cursorFlashTime() > 0)
        m_blink.start();
    const int editedPage = textEdited && !hasSelection() ? m_layout.pageForEditedParagraph(m_cursor.position()) : -1;
    if (editedPage < 0)
        updateScrollBars();
    if (reveal)
        revealCursor();
    if (editedPage >= 0) {
        const auto paper = m_layout.pages().at(editedPage).paper * scale();
        viewport()->update(QRectF(pageOrigin(editedPage), paper).toAlignedRect());
    }
    updatePointerCursor(viewport()->mapFromGlobal(QCursor::pos()));
    QGuiApplication::inputMethod()->update(Qt::ImQueryAll);
    emit editorStateChanged();
}

void PagedEditor::paintEvent(QPaintEvent *event)
{
    QPainter painter(viewport());
    painter.fillRect(event->rect(), QColor(u"#e6ebf2"_s));
    const QColor highlight(u"#c9dcfa"_s);
    QList<DocumentLayout::CellHighlight> cells;
    for (const auto &range : m_selection.coveredCells())
        cells.append({range.table->firstPosition(), range.cells});
    QList<QTextCursor> textSelection;
    if (hasSelection()) {
        textSelection = m_selection.hasFlow() || m_selection.cellRange().table
            ? m_selection.textRanges(true) : QList<QTextCursor>{m_cursor};
    }
    if (m_commentDraftRange.hasSelection()) {
        const auto sameRange = [this](const QTextCursor &range) {
            return range.selectionStart() == m_commentDraftRange.selectionStart()
                && range.selectionEnd() == m_commentDraftRange.selectionEnd();
        };
        if (std::ranges::none_of(textSelection, sameRange))
            textSelection.append(m_commentDraftRange);
    }
    const auto &pages = m_layout.pages(!textSelection.isEmpty() || !cells.isEmpty());
    if (pages.isEmpty())
        return;
    m_layout.showCellSelection(cells, highlight);
    const int first = pageAtViewportY(event->rect().top());
    const int last = pageAtViewportY(event->rect().bottom());
    const auto caret = m_layout.locateCursor(m_cursor.position(), m_preeditCursor);
    QPalette palette;
    palette.setColor(QPalette::Text, QColor(u"#172337"_s));
    const auto textPreview = shapeTextPreview();
    const ShapeGeometry::ScopedTextPreview preview(textPreview ? &*textPreview : nullptr);
    for (int index = first; index <= last; ++index) {
        const auto &page = pages.at(index);
        const auto origin = pageOrigin(index);
        const QRectF paper(origin, page.paper * scale());
        if (!event->region().intersects(paper.toAlignedRect().adjusted(-2, 0, 2, 4)))
            continue;
        painter.fillRect(paper.translated(0, 3).adjusted(-1, 0, 1, 1), QColor(29, 45, 73, 24));
        painter.fillRect(paper, Qt::white);
        painter.setPen(QColor(u"#ccd5e1"_s));
        painter.drawRect(paper);
        if (!page.hasBody())
            continue;

        painter.save();
        painter.translate(origin);
        painter.scale(scale(), scale());
        painter.setClipRect(QRectF(QPointF(), page.paper), Qt::IntersectClip);
        if (m_pageGridVisible)
            drawViewGrid(painter, page.body);
        if (m_pageGuidesVisible)
            drawPageGuides(painter, page.body);
        m_layout.drawPage(painter, index, palette, textSelection, highlight);
        if (index == caret.page && hasFocus() && m_caretVisible && !m_hidePreeditCursor
            && !m_shapeDraw && !hasSelection() && !DocumentBlock::isProtected(m_cursor.block()))
            painter.fillRect(caret.rect, QColor(u"#2357a3"_s));
        for (auto handle = page.tableHandles.crbegin(); handle != page.tableHandles.crend(); ++handle)
            drawTableHandle(painter, handle->rect);
        painter.restore();
    }
    drawPictureControls(painter);
    drawTableResize(painter);
    drawShapePreview(painter);
    if (m_rulerGuideX) {
        painter.setPen(QPen(QColor(54, 116, 180), 0, Qt::DashLine));
        painter.drawLine(QLineF(*m_rulerGuideX, 0, *m_rulerGuideX, viewport()->height()));
    }
}

void PagedEditor::resizeEvent(QResizeEvent *event)
{
    const int page = viewportPage();
    QAbstractScrollArea::resizeEvent(event);
    updateScrollBars();
    updateFitZoom(page);
    emit viewGeometryChanged();
}

void PagedEditor::wheelEvent(QWheelEvent *event)
{
    const auto pixels = event->pixelDelta();
    if (pixels.isNull() || event->modifiers() != Qt::NoModifier) {
        QAbstractScrollArea::wheelEvent(event);
        return;
    }

    const auto scroll = [](QScrollBar *bar, int delta) {
        const int before = bar->value();
        bar->setValue(int(qBound(qint64(bar->minimum()), qint64(before) - delta, qint64(bar->maximum()))));
        return before != bar->value();
    };
    const bool movedHorizontally = scroll(horizontalScrollBar(), pixels.x());
    const bool movedVertically = scroll(verticalScrollBar(), pixels.y());
    event->setAccepted(movedHorizontally || movedVertically);
}

void PagedEditor::scrollContentsBy(int dx, int dy)
{
    viewport()->scroll(dx, dy, viewport()->rect());
    updatePointerCursor(viewport()->mapFromGlobal(QCursor::pos()));
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle | Qt::ImAnchorRectangle);
    if (dy)
        updateViewportStatus();
    emit viewGeometryChanged();
}

bool PagedEditor::editableRange(const QTextCursor &range) const
{
    auto start = range;
    start.setPosition(range.selectionStart());
    if (const auto *table = start.currentTable())
        return TableEditor::canEditCellRange(*table, range);
    for (auto block = m_document.findBlock(range.selectionStart()); block.isValid()
         && block.position() <= range.selectionEnd(); block = block.next()) {
        if (DocumentBlock::isProtected(block) || QTextCursor(block).currentTable())
            return false;
    }
    return true;
}

bool PagedEditor::ensureEditable(const QTextCursor &range)
{
    if (editableRange(range))
        return true;
    emit editBlocked();
    return false;
}

void PagedEditor::insertText(QString text, bool group)
{
    if (text.isEmpty())
        return;
    if (!canPaste()) {
        emit editBlocked();
        return;
    }
    text.replace(u"\r\n"_s, u"\n"_s).replace(u'\r', u'\n').replace(QChar::ParagraphSeparator, u'\n');
    text.removeIf([](QChar ch) {
        return ch == QChar::ObjectReplacementCharacter || (ch.unicode() < 0x20 && ch != u'\n' && ch != u'\t');
    });
    if (text.isEmpty())
        return;

    const auto charFormat = insertionFormat(m_cursor.charFormat());
    if (!text.contains(u'\n') && !group && !hasSelection()) {
        {
            QScopedValueRollback<bool> painting(m_updatingTypedText, true);
            m_cursor.insertText(text, trackedInsertionFormat(m_cursor, charFormat));
        }
        cursorChanged(true, false, true);
        return;
    }
    m_cursor.beginEditBlock();
    removeSelectionForEdit();
    const auto lines = text.split(u'\n');
    if (!lines.first().isEmpty())
        m_cursor.insertText(lines.first(), trackedInsertionFormat(m_cursor, charFormat));
    for (qsizetype i = 1; i < lines.size(); ++i) {
        auto blockFormat = m_cursor.blockFormat();
        blockFormat.clearProperty(DocumentBlock::TableSeparator);
        blockFormat.clearProperty(Reference::Bookmark);
        blockFormat.clearProperty(Reference::GroupStart);
        blockFormat.clearProperty(Reference::GroupEnd);
        blockFormat.setPageBreakPolicy(QTextFormat::PageBreak_Auto);
        m_cursor.insertBlock(blockFormat, charFormat);
        if (!lines.at(i).isEmpty())
            m_cursor.insertText(lines.at(i), trackedInsertionFormat(m_cursor, charFormat));
    }
    m_cursor.endEditBlock();
    cursorChanged();
}

void PagedEditor::insertParagraph(bool pageBreak, bool blankPage)
{
    finishComposition();
    if (pageBreak && (isInTable() || isEditingTextBox()))
        return;
    if (!canPaste()) {
        emit editBlocked();
        return;
    }
    m_cursor.beginEditBlock();
    removeSelectionForEdit();
    auto format = m_cursor.blockFormat();
    if (!pageBreak && m_cursor.block().text().isEmpty() && format.intProperty(DocumentBlock::NumberingId) > 0) {
        format.setProperty(DocumentBlock::NumberingId, 0);
        m_cursor.setBlockFormat(format);
        m_cursor.endEditBlock();
        cursorChanged();
        return;
    }
    format.clearProperty(DocumentBlock::TableSeparator);
    format.clearProperty(Reference::Bookmark);
    format.clearProperty(Reference::GroupStart);
    format.clearProperty(Reference::GroupEnd);
    const auto text = insertionFormat(m_cursor.charFormat());
    if (blankPage && !m_cursor.atStart() && !m_cursor.atEnd()
        && !(m_cursor.atBlockStart() && format.pageBreakPolicy().testFlag(QTextFormat::PageBreak_AlwaysBefore))) {
        QTextBlockFormat empty;
        empty.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
        m_cursor.insertBlock(empty, {});
    }
    format.setPageBreakPolicy(pageBreak ? QTextFormat::PageBreak_AlwaysBefore : QTextFormat::PageBreak_Auto);
    m_cursor.insertBlock(format, text);
    m_cursor.endEditBlock();
    cursorChanged();
}

void PagedEditor::insertTable(int rows, int columns)
{
    finishComposition();
    if (!TableEditor::isValidSize(rows, columns) || !ensureEditable(m_cursor) || columns > tableColumnLimit())
        return;
    const auto *table = m_tableEditor.insert(rows, columns);
    if (!table)
        return;
    m_layout.invalidateTableGeometry();
    cursorChanged();
    emit tableLayoutRequested();
    const auto firstCell = toViewport(m_layout.locateCursor(table->firstPosition()));
    const auto lastCell = toViewport(m_layout.locateCursor(table->lastPosition()));
    if (lastCell.bottom() > viewport()->height() - OuterMargin)
        verticalScrollBar()->setValue(verticalScrollBar()->value() + qMax(0, qFloor(firstCell.top()) - OuterMargin));
}

int PagedEditor::tableColumnLimit() const
{
    if (!m_tableEditor.canInsert() || !canEdit())
        return 0;
    return isInTable() ? qMin(TableEditor::MaxColumns, TableWidths::columnsThatFit(m_layout.cellContentWidth(m_cursor.position())))
                       : TableEditor::MaxColumns;
}

void PagedEditor::insertPageBreak()
{
    insertParagraph(true);
}

void PagedEditor::deleteText(QTextCursor::MoveOperation direction)
{
    if (deleteNoteMark(direction))
        return;
    if (hasSelection()) {
        if (!m_selection.canRemove()) {
            emit editBlocked();
            return;
        }
        m_cursor.beginEditBlock();
        removeSelectionForEdit();
        m_cursor.endEditBlock();
        cursorChanged();
        return;
    }
    if (trackingRevisions()) {
        m_cursor.beginEditBlock();
        deleteTrackedCharacter(m_cursor, direction);
        m_cursor.endEditBlock();
        cursorChanged();
        return;
    }
    auto range = m_cursor;
    if (!range.hasSelection())
        range.movePosition(direction, QTextCursor::KeepAnchor);
    if (range.hasSelection() && ensureEditable(range)) {
        {
            QScopedValueRollback<bool> painting(m_updatingTypedText, true);
            range.removeSelectedText();
        }
        m_cursor = range;
        cursorChanged(true, false, true);
    }
}

void PagedEditor::formatText(const QTextCharFormat &format)
{
    finishComposition();
    if (m_shapeTextEdit) {
        mergeTextFormat(m_shapeTextEdit->cursor(), format);
        commitShapeText();
        return;
    }
    if (!hasSelection()) {
        if (!ensureEditable(m_cursor))
            return;
        if (format.hasProperty(QTextFormat::FontPointSize))
            mergeTextFormat(m_cursor, format);
        else
            m_cursor.mergeCharFormat(format);
    } else {
        auto ranges = m_selection.textRanges();
        if (ranges.isEmpty()) {
            emit editBlocked();
            return;
        }
        m_cursor.beginEditBlock();
        for (auto &range : ranges) {
            if (range.hasSelection() || range.block().text().isEmpty())
                mergeTextFormat(range, format);
        }
        m_cursor.endEditBlock();
    }
    cursorChanged();
}

void PagedEditor::alignText(Qt::Alignment alignment)
{
    QTextBlockFormat format;
    format.setAlignment(alignment);
    formatParagraph(format);
}

void PagedEditor::formatParagraph(const QTextBlockFormat &change)
{
    auto format = change;
    if (format.hasProperty(QTextFormat::BlockTopMargin)) {
        format.setProperty(DocumentBlock::BeforeSpacingLines, 0);
        format.setProperty(DocumentBlock::BeforeAutoSpacing, false);
    }
    if (format.hasProperty(QTextFormat::BlockBottomMargin)) {
        format.setProperty(DocumentBlock::AfterSpacingLines, 0);
        format.setProperty(DocumentBlock::AfterAutoSpacing, false);
    }
    finishComposition();
    if (m_shapeTextEdit) {
        m_shapeTextEdit->cursor().mergeBlockFormat(format);
        commitShapeText();
        return;
    }
    if (!hasSelection()) {
        if (!ensureEditable(m_cursor))
            return;
        m_cursor.mergeBlockFormat(format);
    } else {
        const auto ranges = m_selection.textRanges();
        if (ranges.isEmpty()) {
            emit editBlocked();
            return;
        }
        m_cursor.beginEditBlock();
        for (const auto &range : ranges)
            QTextCursor(range.block()).mergeBlockFormat(format);
        m_cursor.endEditBlock();
    }
    cursorChanged();
}

QTextCursor PagedEditor::findEditableText(const QString &query, int from, QTextDocument::FindFlags flags) const
{
    if (query.isEmpty())
        return {};
    const bool backward = flags.testFlag(QTextDocument::FindBackward);
    for (;;) {
        const auto match = m_document.find(query, from, flags);
        if (match.isNull() || (editableRange(match) && !containsDeletedText(match)))
            return match;
        const int next = backward ? match.selectionStart() : match.selectionEnd();
        if (next == from)
            return {};
        from = next;
    }
}

bool PagedEditor::findText(const QString &query, QTextDocument::FindFlags flags)
{
    finishComposition();
    const bool backward = flags.testFlag(QTextDocument::FindBackward);
    const int start = backward ? m_selection.start() : m_selection.end();
    auto match = findEditableText(query, start, flags);
    if (match.isNull())
        match = findEditableText(query, backward ? m_document.characterCount() - 1 : 0, flags);
    if (match.isNull())
        return false;
    m_selection.clearFlow();
    m_cursor = match;
    cursorChanged();
    return true;
}

namespace {
QString replacementText(QString text)
{
    text.replace(u"\r\n"_s, QString(QChar::LineSeparator));
    return text.replace(u'\r', QChar::LineSeparator).replace(u'\n', QChar::LineSeparator)
        .replace(QChar::ParagraphSeparator, QChar::LineSeparator);
}

void replaceSelection(QTextCursor &cursor, const QString &replacement)
{
    if (cursor.selectedText() == replacement) {
        cursor.setPosition(cursor.selectionEnd());
        return;
    }
    if (replacement.isEmpty()) {
        cursor.removeSelectedText();
        return;
    }

    auto firstCharacter = cursor;
    firstCharacter.setPosition(cursor.selectionStart() + 1);
    cursor.insertText(replacement, insertionFormat(firstCharacter.charFormat()));
}
}

bool PagedEditor::replaceText(const QString &query, const QString &replacement, QTextDocument::FindFlags flags)
{
    finishComposition();
    flags.setFlag(QTextDocument::FindBackward, false);
    const auto selected = findEditableText(query, m_cursor.selectionStart(), flags);
    const bool currentMatch = !m_selection.hasFlow() && m_cursor.hasSelection() && !selected.isNull()
        && selected.selectionStart() == m_cursor.selectionStart() && selected.selectionEnd() == m_cursor.selectionEnd();
    if (!currentMatch && !findText(query, flags))
        return false;
    if (trackingRevisions())
        replaceTrackedText(m_cursor, replacementText(replacement));
    else
        replaceSelection(m_cursor, replacementText(replacement));
    cursorChanged();
    return true;
}

int PagedEditor::replaceAllText(const QString &query, const QString &replacement, QTextDocument::FindFlags flags)
{
    finishComposition();
    flags.setFlag(QTextDocument::FindBackward, false);
    const auto text = replacementText(replacement);
    QList<QPair<int, int>> ranges;
    for (int start = 0;;) {
        const auto match = findEditableText(query, start, flags);
        if (match.isNull())
            break;
        start = match.selectionEnd();
        if (match.selectedText() != text)
            ranges.append({match.selectionStart(), start});
    }
    if (ranges.isEmpty())
        return 0;

    QTextCursor edit(&m_document);
    edit.beginEditBlock();
    // Replace from the end so the remaining matches retain their original positions.
    for (auto it = ranges.crbegin(); it != ranges.crend(); ++it) {
        edit.setPosition(it->first);
        edit.setPosition(it->second, QTextCursor::KeepAnchor);
        if (trackingRevisions())
            replaceTrackedText(edit, text);
        else
            replaceSelection(edit, text);
    }
    edit.endEditBlock();
    m_selection.clearFlow();
    m_cursor.clearSelection();
    cursorChanged();
    return int(ranges.size());
}

void PagedEditor::keyPressEvent(QKeyEvent *event)
{
    if (m_shapeDraw) {
        if (event->key() == Qt::Key_Escape) {
            cancelShapeDrawing();
        }
        event->accept();
        return;
    }
    if (m_shapeTextEdit) {
        if (editShapeTextKey(*event))
            event->accept();
        else
            QAbstractScrollArea::keyPressEvent(event);
        return;
    }
    const auto typed = event->text();
    const auto keys = event->modifiers();
    const bool typing = !typed.isEmpty() && typed.front().unicode() >= 0x20 && !keys.testFlag(Qt::MetaModifier)
        && (!keys.testFlag(Qt::ControlModifier) || keys.testFlag(Qt::AltModifier));
    if (const auto shape = typing ? selectedShape() : std::nullopt; shape && shape->preset != ShapePreset::Line) {
        editSelectedTextBox();
        if (!editShapeTextKey(*event))
            emit editBlocked();
        event->accept();
        return;
    }
    if (m_formatPainterActive && event->key() == Qt::Key_Escape) {
        stopFormatPainter();
        event->accept();
        return;
    }
    if (m_tableResize && event->key() == Qt::Key_Escape) {
        m_tableResize.reset();
        updatePointerCursor(viewport()->mapFromGlobal(QCursor::pos()));
        viewport()->update();
        event->accept();
        return;
    }
    if (m_pictureDrag && event->key() == Qt::Key_Escape) {
        m_pictureDrag.reset();
        m_pictureScroll.stop();
        updatePointerCursor(viewport()->mapFromGlobal(QCursor::pos()));
        viewport()->update();
        return;
    }
    const auto modifiers = event->modifiers();
    const bool tab = (event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab)
        && !(modifiers & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
    if (tab) {
        const bool backwards = event->key() == Qt::Key_Backtab || modifiers.testFlag(Qt::ShiftModifier);
        finishComposition();
        if (m_tableEditor.moveToAdjacentCell(backwards)) {
            m_selection.clearFlow();
            cursorChanged();
            event->accept();
            return;
        }
        if (atStartOfListItem() && changeListDepth(backwards ? -1 : 1)) {
            event->accept();
            return;
        }
        if (!backwards) {
            insertText(u"\t"_s);
            event->accept();
            return;
        }
    }
    for (const auto &key : NavigationKeys) {
        const bool select = event->matches(key.select);
        if (select || event->matches(key.move)) {
            finishComposition();
            const auto operation = key.operation;
            const bool vertical = operation == QTextCursor::Up || operation == QTextCursor::Down;
            const bool collapse = !select && hasSelection()
                && (operation == QTextCursor::Left || operation == QTextCursor::Right);
            auto focus = m_cursor;
            if (collapse) {
                focus.setPosition(operation == QTextCursor::Left ? m_selection.start() : m_selection.end());
            } else {
                focus.clearSelection();
                if (vertical) {
                    const auto at = m_layout.locateCursor(focus.position());
                    if (!m_preferredColumn)
                        m_preferredColumn = at.rect.left() - m_layout.pages().at(at.page).body.left();
                    focus.setPosition(m_layout.verticalPosition(focus.position(), operation == QTextCursor::Up ? -1 : 1,
                                                                *m_preferredColumn));
                } else if (operation == QTextCursor::StartOfLine || operation == QTextCursor::EndOfLine) {
                    m_layout.moveVisualCursor(focus, operation, QTextCursor::MoveAnchor);
                } else {
                    focus.movePosition(operation);
                }
            }
            if (select) {
                m_selection.extendTo(focus.position(), false);
                m_cursor.setVerticalMovementX(focus.verticalMovementX());
            } else {
                m_selection.clearFlow();
                m_cursor = focus;
            }
            cursorChanged(true, vertical);
            return;
        }
    }
    if (event->key() == Qt::Key_PageUp || event->key() == Qt::Key_PageDown) {
        finishComposition();
        const int direction = event->key() == Qt::Key_PageUp ? -1 : 1;
        const auto at = m_layout.locateCursor(m_cursor.position());
        if (!m_preferredColumn)
            m_preferredColumn = at.rect.left() - m_layout.pages().at(at.page).body.left();
        const int target = m_layout.verticalPosition(m_cursor.position(), direction, *m_preferredColumn, true);
        if (event->modifiers().testFlag(Qt::ShiftModifier)) {
            m_selection.extendTo(target, false);
        } else {
            m_selection.clearFlow();
            m_cursor.setPosition(target);
        }
        const auto destination = m_layout.locateCursor(target);
        if (destination.page != at.page && viewportPage() != destination.page + 1) {
            const qreal anchor = viewportPage() == at.page + 1 ? pageOrigin(at.page).y() : OuterMargin;
            verticalScrollBar()->setValue(verticalScrollBar()->value() + qRound(pageOrigin(destination.page).y() - anchor));
        }
        cursorChanged(true, true);
        return;
    }
    switch (event->key()) {
    case Qt::Key_Backspace:
        finishComposition();
        deleteText(event->matches(QKeySequence::DeleteStartOfWord) ? QTextCursor::PreviousWord : QTextCursor::PreviousCharacter);
        return;
    case Qt::Key_Delete:
        finishComposition();
        deleteText(event->matches(QKeySequence::DeleteEndOfWord) ? QTextCursor::NextWord : QTextCursor::NextCharacter);
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (event->modifiers().testFlag(Qt::ShiftModifier))
            insertText(QString(QChar::LineSeparator));
        else
            insertParagraph(event->modifiers().testFlag(Qt::ControlModifier));
        return;
    default:
        break;
    }
    const auto text = event->text();
    if (!text.isEmpty() && text.front().unicode() >= 0x20
        && !modifiers.testFlag(Qt::MetaModifier)
        && (!modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::AltModifier))) {
        insertText(text);
        return;
    }
    QAbstractScrollArea::keyPressEvent(event);
}

int PagedEditor::selectionPositionAt(QPointF point) const
{
    if (const int picture = pictureAt(point); picture >= 0)
        return m_selection.extensionAnchor(picture) <= picture ? picture + 1 : picture;

    if (const int position = tableHandleAt(point); position >= 0) {
        QTextCursor cursor(m_cursor);
        cursor.setPosition(position);
        if (const auto *table = cursor.currentTable()) {
            const int first = table->firstPosition() - 1;
            const int last = table->lastPosition() + 1;
            return m_selection.extensionAnchor(first) <= first ? last : first;
        }
    }
    return positionAt(point);
}

void PagedEditor::selectTextAt(QPointF point, bool extend)
{
    if (extend) {
        m_selection.extendTo(selectionPositionAt(point), true, true);
    } else {
        m_selection.clearFlow();
        m_cursor.setPosition(positionAt(point));
    }
    cursorChanged(!m_cursor.blockFormat().hasProperty(DocumentBlock::TableIndex));
}

void PagedEditor::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return QAbstractScrollArea::mousePressEvent(event);
    event->accept();
    const auto point = event->position();
    const bool onPaper = isOnPaper(point);
    if (onPaper) {
        finishComposition();
        setFocus(Qt::MouseFocusReason);
        if (startShapeDrag(point) || activateReferenceAt(point, event->modifiers()))
            return;
        if (m_formatPainterActive) {
            m_selecting = true;
            m_selection.clearFlow();
            m_cursor.setPosition(positionAt(point));
            cursorChanged(false);
            return;
        }
    }
    // Picture handles can extend beyond the painted paper.
    if (!m_shapeDraw && !m_formatPainterActive && beginPictureControlDrag(point)) {
        endShapeTextEditing();
        m_selecting = false;
        updatePointerCursor(point);
        return;
    }
    if (!onPaper)
        return;

    m_selecting = true;
    if (placeShapeTextCursor(point, event->modifiers().testFlag(Qt::ShiftModifier))) {
        m_shapeTextEdit->selecting = true;
        m_selecting = false;
        return;
    }
    endShapeTextEditing();
    const int picture = pictureAt(point);
    if (picture < 0 && beginTableResize(point)) {
        m_selecting = false;
        updatePointerCursor(point);
        return;
    }
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        selectTextAt(point, true);
        return;
    }
    if (const int tablePosition = tableHandleAt(point); tablePosition >= 0) {
        QTextCursor tableCursor(&m_document);
        tableCursor.setPosition(tablePosition);
        if (const auto *table = tableCursor.currentTable()) {
            m_selection.selectTable(*table);
            m_selecting = false;
            cursorChanged(false);
            emit tableLayoutRequested();
            return;
        }
    }
    if (picture >= 0) {
        selectPicture(picture);
        m_selecting = false;
        beginPictureMove(point);
        cursorChanged(false);
        updatePointerCursor(point);
    } else {
        selectTextAt(point, false);
    }
}

void PagedEditor::mouseMoveEvent(QMouseEvent *event)
{
    if (m_shapeDraw) {
        moveShapeDrag(event->position());
        event->accept();
        return;
    }
    if (m_shapeTextEdit && m_shapeTextEdit->selecting && event->buttons().testFlag(Qt::LeftButton)) {
        placeShapeTextCursor(event->position(), true);
        event->accept();
        return;
    }
    if (m_tableResize && event->buttons().testFlag(Qt::LeftButton)) {
        updateTableResize(event->position(), event->modifiers());
        event->accept();
        return;
    }
    if (m_pictureDrag && event->buttons().testFlag(Qt::LeftButton)) {
        updatePictureDrag(event->position(), event->modifiers());
        updatePointerCursor(event->position());
        event->accept();
        return;
    }
    updatePointerCursor(event->position());
    if (!m_selecting || !event->buttons().testFlag(Qt::LeftButton))
        return;
    m_selection.extendTo(m_formatPainterActive ? positionAt(event->position()) : selectionPositionAt(event->position()), true, true);
    cursorChanged(!m_cursor.blockFormat().hasProperty(DocumentBlock::TableIndex));
    event->accept();
}

void PagedEditor::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return QAbstractScrollArea::mouseReleaseEvent(event);
    if (m_shapeDraw) {
        finishShapeDrag(event->position());
        event->accept();
        return;
    }
    if (m_shapeTextEdit)
        m_shapeTextEdit->selecting = false;
    if (m_formatPainterActive && m_selecting) {
        m_selecting = false;
        pasteFormatting();
        if (!m_continuousPainter)
            stopFormatPainter();
        event->accept();
        return;
    }
    if (m_tableResize)
        finishTableResize(event->position(), event->modifiers());
    if (m_pictureDrag)
        finishPictureDrag(event->position(), event->modifiers());
    m_selecting = false;
    updatePointerCursor(event->position());
    event->accept();
}

void PagedEditor::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton)
        return;
    if (!isOnPaper(event->position())) {
        event->accept();
        return;
    }
    if (m_shapeDraw || tableHandleAt(event->position()) >= 0)
        return;
    finishComposition();
    if (openTextRegion(event->position())) {
        if (m_shapeTextEdit) {
            m_shapeTextEdit->cursor().select(QTextCursor::WordUnderCursor);
            shapeTextCursorChanged();
        }
        event->accept();
        return;
    }
    m_selection.clearFlow();
    m_cursor.setPosition(positionAt(event->position()));
    m_cursor.select(QTextCursor::WordUnderCursor);
    cursorChanged(!m_cursor.blockFormat().hasProperty(DocumentBlock::TableIndex));
}

void PagedEditor::selectForContextMenu(QPointF point)
{
    if (const int drawing = pictureAt(point, true); drawing >= 0) {
        if (m_selection.contains(drawing))
            return;
        selectPicture(drawing);
    } else if (const int handle = tableHandleAt(point); handle >= 0) {
        QTextCursor cursor(&m_document);
        cursor.setPosition(handle);
        const auto *table = cursor.currentTable();
        if (!table || (m_selection.contains(table->firstPosition() - 1)
                       && m_selection.contains(table->lastPosition())))
            return;
        m_selection.selectTable(*table);
    } else {
        const int position = positionAt(point);
        if (m_selection.coversCaret(position) && !selectedPicture())
            return;
        m_selection.clearFlow();
        m_cursor.setPosition(position);
    }
    cursorChanged(false);
}

void PagedEditor::focusInEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusInEvent(event);
    cursorChanged(event->reason() != Qt::MouseFocusReason);
}

void PagedEditor::focusOutEvent(QFocusEvent *event)
{
    QAbstractScrollArea::focusOutEvent(event);
    if (m_shapeDraw && event->reason() != Qt::PopupFocusReason)
        cancelShapeDrawing();
    m_blink.stop();
    viewport()->update();
}

bool PagedEditor::focusNextPrevChild(bool next)
{
    // Let keyPressEvent handle Tab as an editing key before Qt can move focus.
    if (next || isInTable() || atStartOfListItem())
        return false;
    return QAbstractScrollArea::focusNextPrevChild(next);
}

bool PagedEditor::atStartOfListItem() const
{
    return m_cursor.atBlockStart() && m_cursor.blockFormat().intProperty(DocumentBlock::NumberingId) > 0;
}

void PagedEditor::insertBlankPage()
{
    insertParagraph(true, true);
}

void PagedEditor::selectAll()
{
    finishComposition();
    if (m_shapeTextEdit) {
        m_shapeTextEdit->cursor().select(QTextCursor::Document);
        shapeTextCursorChanged();
        return;
    }
    m_selection.clearFlow();
    m_cursor.select(QTextCursor::Document);
    cursorChanged();
}

void PagedEditor::undo()
{
    finishComposition();
    const int textBox = m_shapeTextEdit ? m_shapeTextEdit->position : -1;
    const int length = m_document.characterCount();
    m_selection.clearFlow();
    m_document.undo(&m_cursor);
    if (textBox >= 0 && length == m_document.characterCount() && !drawingCursor(textBox).isNull())
        selectPicture(textBox);
    cursorChanged();
}

void PagedEditor::redo()
{
    finishComposition();
    const int textBox = m_shapeTextEdit ? m_shapeTextEdit->position : -1;
    const int length = m_document.characterCount();
    m_selection.clearFlow();
    m_document.redo(&m_cursor);
    if (textBox >= 0 && length == m_document.characterCount() && !drawingCursor(textBox).isNull())
        selectPicture(textBox);
    cursorChanged();
}

void PagedEditor::clearPreedit()
{
    if (m_composing)
        m_layout.setPreedit(std::nullopt);
    m_composing = false;
    m_preeditCursor = 0;
    m_hidePreeditCursor = false;
}

void PagedEditor::finishComposition()
{
    if (m_shapeTextEdit && !m_shapeTextEdit->preedit.isEmpty()) {
        QGuiApplication::inputMethod()->commit();
        if (m_shapeTextEdit && !m_shapeTextEdit->preedit.isEmpty()) {
            m_shapeTextEdit->preedit.clear();
            viewport()->update();
        }
    }
    if (m_composing) {
        QGuiApplication::inputMethod()->commit();
        if (m_composing) {
            clearPreedit();
            refreshPreedit();
        }
    }
}

void PagedEditor::refreshPreedit()
{
    m_caretVisible = true;
    if (hasFocus() && QApplication::cursorFlashTime() > 0)
        m_blink.start();
    const auto caret = m_layout.locateCursor(m_cursor.position(), m_preeditCursor);
    const auto &pages = m_layout.pages();
    if (caret.page >= 0 && caret.page < pages.size()) {
        revealCursor();
        viewport()->update(QRectF(pageOrigin(caret.page), pages.at(caret.page).paper * scale()).toAlignedRect());
    }
    QGuiApplication::inputMethod()->update(Qt::ImCursorRectangle | Qt::ImAnchorRectangle);
}

void PagedEditor::inputMethodEvent(QInputMethodEvent *event)
{
    if (m_shapeDraw) {
        event->ignore();
        return;
    }
    const bool enteringText = !event->preeditString().isEmpty() || !event->commitString().isEmpty()
        || event->replacementLength() > 0;
    if (!m_shapeTextEdit && enteringText) {
        if (const auto shape = selectedShape(); shape && shape->preset != ShapePreset::Line) {
            editSelectedTextBox();
            if (!m_shapeTextEdit) {
                emit editBlocked();
                event->ignore();
                return;
            }
        }
    }
    if (m_shapeTextEdit) {
        shapeTextInputMethod(*event);
        return;
    }
    const bool wasComposing = m_composing;
    clearPreedit();
    const auto preedit = event->preeditString();
    const bool commits = !event->commitString().isEmpty() || event->replacementLength() > 0;
    bool textEdited = false;
    if ((!preedit.isEmpty() || commits) && !canEdit()) {
        if (!canPaste() || event->replacementLength() || event->replacementStart()) {
            if (wasComposing)
                refreshPreedit();
            emit editBlocked();
            event->ignore();
            return;
        }
        if (commits)
            insertText(event->commitString(), true);
    } else if (commits) {
        const int base = m_cursor.selectionStart();
        const int selected = m_cursor.selectionEnd() - base;
        const int limit = m_document.characterCount() - 1 - selected;
        const int start = qBound(0, base + event->replacementStart(), limit);
        const int end = qBound(start, start + event->replacementLength(), limit);
        QTextCursor originalRange(&m_document);
        originalRange.setPosition(start > base ? start + selected : start);
        originalRange.setPosition(end >= base ? end + selected : end, QTextCursor::KeepAnchor);
        if (!ensureEditable(originalRange)) {
            if (wasComposing)
                refreshPreedit();
            event->ignore();
            return;
        }
        const auto format = insertionFormat(m_cursor.charFormat());
        textEdited = !hasSelection() && !event->commitString().contains(QChar::ParagraphSeparator)
            && !event->commitString().contains(u'\n');
        QScopedValueRollback<bool> painting(m_updatingTypedText, textEdited);
        if (trackingRevisions()) {
            commitTrackedText(m_cursor, *event);
            m_selection.clearFlow();
        } else {
            m_cursor.beginEditBlock();
            m_cursor.removeSelectedText();
            m_cursor.setPosition(start);
            m_cursor.setPosition(end, QTextCursor::KeepAnchor);
            if (event->commitString().isEmpty())
                m_cursor.removeSelectedText();
            else
                m_cursor.insertText(event->commitString(), format);
            m_cursor.endEditBlock();
        }
    }

    if (!preedit.isEmpty()) {
        m_preeditCursor = int(preedit.size());
        QList<QTextLayout::FormatRange> formats;
        for (const auto &attribute : event->attributes()) {
            if (attribute.type == QInputMethodEvent::Cursor) {
                m_preeditCursor = qBound(0, attribute.start, int(preedit.size()));
                m_hidePreeditCursor = attribute.length == 0;
            } else if (attribute.type == QInputMethodEvent::TextFormat) {
                const int start = qBound(0, attribute.start, int(preedit.size()));
                const int length = qBound(0, attribute.length, int(preedit.size()) - start);
                if (length == 0)
                    continue;
                auto format = m_cursor.charFormat();
                format.merge(attribute.value.value<QTextFormat>().toCharFormat());
                formats.append({start, length, format});
            }
        }
        if (formats.isEmpty()) {
            auto format = m_cursor.charFormat();
            format.setFontUnderline(true);
            formats.append({0, int(preedit.size()), format});
        }
        m_composing = true;
        m_layout.setPreedit(DocumentLayout::Preedit{m_cursor.block(), m_cursor.positionInBlock(), preedit, std::move(formats)});
    }
    if (commits)
        cursorChanged(true, false, textEdited);
    else if (m_composing || wasComposing)
        refreshPreedit();
    event->accept();
}

QVariant PagedEditor::inputMethodQuery(Qt::InputMethodQuery query) const
{
    if (m_shapeTextEdit)
        return shapeTextInputQuery(query);
    switch (query) {
    case Qt::ImEnabled:
        return canPaste();
    case Qt::ImCursorRectangle:
    case Qt::ImAnchorRectangle: {
        const auto location = query == Qt::ImCursorRectangle ? m_layout.locateCursor(m_cursor.position(), m_preeditCursor)
                                                             : m_layout.locateCursor(m_selection.anchor());
        return toViewport(location).translated(viewport()->pos());
    }
    case Qt::ImCursorPosition:
        return m_cursor.positionInBlock();
    case Qt::ImAbsolutePosition:
        return m_cursor.position();
    case Qt::ImAnchorPosition:
        return qBound(0, m_cursor.anchor() - m_cursor.block().position(), m_cursor.block().length() - 1);
    case Qt::ImCurrentSelection:
        return m_selection.text();
    case Qt::ImSurroundingText:
        return m_cursor.block().text();
    case Qt::ImFont:
        return m_cursor.charFormat().font().resolve(m_document.defaultFont());
    default:
        return QAbstractScrollArea::inputMethodQuery(query);
    }
}
