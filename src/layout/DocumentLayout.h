#pragma once

#include "model/style/Numbering.h"

#include "layout/QtTextGeometry.h"
#include "layout/anchor/AnchorLayout.h"
#include "model/document/PageSection.h"
#include "model/inline/WordStream.h"
#include "model/line/Line.h"
#include "model/table/Table.h"
#include <QHash>
#include <QRectF>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextTable>
#include <list>
#include <memory>
#include <optional>
#include <vector>

class QPaintDevice;
class QPainter;
class QPalette;
class QTextLine;

class DocumentLayout final : public QObject
{
    struct FloatingTablePreview;

public:
    struct CellHighlight
    {
        int tablePosition;
        QRect cells;

        bool operator==(const CellHighlight &) const = default;
    };

    struct TableHandle
    {
        int position;
        QRectF rect;
    };

    enum class TableResizeEdge { Left, Column, Row };

    struct TableResizeGuide
    {
        TableResizeEdge edge;
        int tablePosition;
        int index;
        int page;
        QLineF line;
        qreal rowHeight = 0;
    };

    struct TableStroke
    {
        QLineF line;
        QPen pen;
    };

    struct PlacedTable
    {
        std::shared_ptr<const FloatingTablePreview> preview;
        QRectF rect;
        int position;
        int page;

        QPointF origin() const;
    };

    struct Page
    {
        QSizeF paper;
        qreal top = 0;
        int group = -1;
        int localPage = 0;
        int section = 0;
        int pageInSection = 0;
        qint64 number = 0;
        QRectF body;
        qreal horizontalShift = 0;
        QList<TableHandle> tableHandles;
        QList<PlacedPicture> pictures;
        QList<TableStroke> tableDiagonals;
        QList<TableStroke> tablePageBorders;
        qreal splitTableBottom = 0; // In the section layout document coordinates.
        bool hasTableContinuation = false;
        QList<QLineF> tableGuides;
        QList<PlacedTable> floatingTables;

        bool hasBody() const { return group >= 0; }
    };

    struct CursorLocation
    {
        int page = 0;
        QRectF rect;
    };
    struct BandText
    {
        std::unique_ptr<QTextDocument> document;
        QString part;
        bool header;
    };

    struct Preedit
    {
        QTextBlock block;
        int offset = 0;
        QString text;
        // Offsets in formats are relative to the unconfirmed text.
        QList<QTextLayout::FormatRange> formats;
    };

    // The editable document and the paint device outlive this layout.
    DocumentLayout(QTextDocument &body, QPaintDevice &device);

    void setSections(const QList<PageSection> &sections);
    void setTables(const QList<Table> &tables);
    void invalidateTableGeometry();
    void invalidateProjection();
    QString pageLabel(int index) const;
    std::optional<TableResizeGuide> tableResizeGuideAt(int page, QPointF position, qreal tolerance) const;
    void setTableGridlines(bool show);
    bool tableGridlines() const { return m_tableGridlines; }
    qreal tableWidthLimit(int position) const;
    QList<qreal> tableColumnWidths(int position) const;
    QList<qreal> tableRowHeights(int position, int firstRow, int rows) const;
    void setNumbering(const Numbering &numbering);
    void setShowEditingMarks(bool show);
    void setShowComments(bool show);
    void setPreedit(std::optional<Preedit> preedit);
    const QList<Page> &pages(bool commitParagraph = false) const;
    qreal widestPage() const;
    int pageForEditedParagraph(int position) const;

    // Page drawing, caret rectangles and hit tests use unscaled, page-local coordinates.
    void drawPage(QPainter &painter, int index, const QPalette &palette,
                  const QList<QTextCursor> &selections = {}, const QBrush &selectionBackground = {}) const;
    std::unique_ptr<DocumentLayout> printProjection() const;
    void drawPrintedPage(QPainter &painter, int index) const;
    CursorLocation locateCursor(int position, int preeditOffset = 0) const;
    CursorLocation locateInlinePicture(int position) const;
    QList<Line> linesForParagraph(int position) const;
    qreal cellContentWidth(int position) const;
    QTextBlockFormat displayBlockFormat(const QTextBlock &block, qreal bodyWidth = 0) const;
    void showCellSelection(const QList<CellHighlight> &ranges, const QBrush &background) const;
    int positionAt(int index, QPointF point, int fallback) const;
    int verticalPosition(int position, int direction, qreal column, bool byPage = false) const;
    std::optional<BandText> bandText(int index, bool header) const;
    std::optional<BandText> bandTextAt(int index, QPointF point) const;
    void moveVisualCursor(QTextCursor &cursor, QTextCursor::MoveOperation operation,
                          QTextCursor::MoveMode mode) const;

private:
    void paintPage(QPainter &painter, int index, const QPalette &palette, const QList<QTextCursor> &selections,
                   const QBrush &selectionBackground, bool showTableGuides) const;

    struct PositionMapping
    {
        // Spacing and wrap breaks exist only in the projected document.
        struct InsertedCharacter { int source; int projected; };

        int source;
        int length;
        // Qt updates the position of a surviving block when earlier text changes.
        QTextBlock projectedBlock;
        QTextTable *table = nullptr;
        int projectedBlockOffset = 0;
        WordStream words;
        QList<InsertedCharacter> insertions;
        int blockFormatIndex = -1;
        int charFormatIndex = -1;
        qreal cellWidth = 0;
        bool hasFloatingPictures = false;
        bool affectedByPictureWrap = false;
        bool canPaintLines = false;
        std::shared_ptr<const FloatingTablePreview> floatingTable;

        int projectedPosition() const { return table ? table->firstPosition() : projectedBlock.position() + projectedBlockOffset; }
        int projectedOffset(int offset) const;
        int sourceOffset(int offset) const;
    };

    struct PageLine
    {
        const PositionMapping *paragraph;
        int lineInParagraph;
        QPointF origin;
    };

    struct TablePageDecoration
    {
        QList<TableStroke> borders;
        bool continuation = false;
    };

    struct LayoutGroup
    {
        using Paragraphs = std::list<PositionMapping>;

        std::unique_ptr<QTextDocument> layout;
        int start = 0;
        int end = 0;
        int firstPage = 0;
        Paragraphs paragraphs;
        QList<Paragraphs::iterator> paragraphIndex;
        struct EditableTable
        {
            int position;
            QTextTable *table;
            qreal availableWidth;
            bool hasVerticalMerge = false;
            bool preserveFixedWidth = false;
            QRectF resizeBounds;
            struct ResizeGrid
            {
                QList<qreal> columns;
                QList<qreal> rowTops;
                QList<qreal> rowBottoms;
                QList<bool> rowResizable;
            };
            mutable std::optional<ResizeGrid> resizeGrid;
        };
        QList<EditableTable> editableTables;
        QList<QPair<QTextTableCell, qreal>> splitCellPadding;
        QList<QPair<QTextTable *, QTextTableCell>> diagonalCells;
        struct TablePages
        {
            QTextTable *table;
            qreal bottom;
            int firstPage;
            int lastPage;
        };
        QList<TablePages> indexedTablePages;
        mutable QHash<int, TablePageDecoration> tableDecorations;
        QSizeF availableSize;
        bool hasTabLeaders = false;
        bool hasFloatingPictures = false;
        bool hasWrappingPictures = false;
        bool hasFloatingTables = false;
        struct WrappedParagraph
        {
            PositionMapping *paragraph;
            QTextBlockFormat format;
            QList<PositionMapping::InsertedCharacter> originalInsertions;
            QList<QPair<int, int>> addedRanges;
        };
        QList<WrappedParagraph> wrappedParagraphs;
        void restorePictureFlow();

        bool canPaintLines = false;
        mutable QHash<int, QList<PageLine>> linesByPage;
        int pageCount = 1;

        QTextDocument &document(QTextDocument &body) const { return layout ? *layout : body; }
        qsizetype paragraphAt(int position) const;
        const PositionMapping *mappingAt(int position) const;
        void appendParagraph(PositionMapping mapping);
        void invalidateLinesFrom(int page);
        int project(int position) const;
        int sourcePosition(int position) const;
    };

    struct FloatingTablePreview
    {
        LayoutGroup content;
        QRectF frame;
        Table::Placement placement;
        qreal leadingCellMargin = 0;

        bool editable() const { return !content.paragraphs.empty(); }
    };

    QTextDocument &m_body;
    QPaintDevice &m_device;
    QtTextGeometry m_geometry;
    struct TextChange { int position; int removed; int added; };
    struct PageParagraph
    {
        std::unique_ptr<QTextLayout> layout;
        PositionMapping mapping;
        int group;
        int page;
        int oldProjectedStart;
        int oldProjectedLength;
        QPointF origin;

        int sourcePosition(qreal x, qreal y) const;
        int sourceOffset(int offset) const;
        CursorLocation caret(int position, int preeditOffset = 0) const;
    };
    struct PageCell
    {
        LayoutGroup content;
        QTextTableCell projected;
        qsizetype group;
        qsizetype firstMapping;
        qsizetype lastMapping;
        int sourceBlockCount;
        int page;
        QPointF originalOrigin;
        QRectF bounds;
        qreal originalHeight;
        qreal roomOnPreviousPage;

        CursorLocation caret(int position) const;
        int sourcePosition(QPointF point) const;
    };
    struct PreeditPreview
    {
        static constexpr qreal Padding = 3;
        std::unique_ptr<QTextLayout> layout;
        int page;
        QRectF rect;
    };
    mutable std::optional<TextChange> m_textChange;
    mutable std::optional<PageParagraph> m_pageParagraph;
    mutable std::optional<PageCell> m_pageCell;
    std::optional<Preedit> m_preedit;
    mutable std::optional<PageParagraph> m_preeditParagraph;
    mutable std::optional<PreeditPreview> m_preeditPreview;
    mutable bool m_preeditDirty = false;
    mutable int m_sourceBlockCount = 0;
    QList<PageSection> m_sections;
    mutable QList<QTextBlock> m_sectionStarts;
    QList<Table> m_tables;
    QList<QMarginsF> m_bodyMargins;
    mutable std::vector<LayoutGroup> m_groups;
    mutable QList<Page> m_pages;
    mutable QList<int> m_sectionPageCounts;
    mutable QList<QPair<QTextTableCell, QTextCharFormat>> m_cellHighlights;
    mutable QList<CellHighlight> m_highlightedCells;
    mutable qreal m_widestPage = 0;
    mutable bool m_pagesDirty = true;
    mutable bool m_rebuildProjection = true;
    bool m_showEditingMarks = false;
    bool m_showComments = false;
    bool m_tableGridlines = false;

    void ensurePages(bool commitParagraph = false) const;
    void ensurePreedit() const;
    CursorLocation locateCommittedCursor(int position) const;
    void shiftSourcePositions(qsizetype index, int paragraph, int shift) const;
    const PageParagraph *pageParagraphAt(int position) const;
    bool updatePageParagraph(qsizetype index) const;
    void commitPageParagraph() const;
    enum class CellUpdate { None, SameGeometry, Reflow };
    const PageCell *pageCellAt(int position) const;
    CellUpdate updatePageCell(qsizetype groupIndex) const;
    void commitPageCell(bool reflow = false) const;
    std::optional<PageCell> beginPageCell(qsizetype groupIndex, const QTextTableCell &source,
                                           const QTextTableCell &projected, int oldEnd) const;
    LayoutGroup layoutPageCell(const QTextTableCell &source, const QTextDocument &parent,
                               QSizeF availableSize, qreal width) const;
    const LayoutGroup &groupAtPosition(int position) const;
    Numbering m_numbering;
    mutable QHash<int, QString> m_listLabels;
    void rebuildListLabels() const;
    void shiftListLabelBlockNumbers(int lastUnchangedBlock, int shift) const;
    bool updateListLabelsAfterBreak(int firstBlock, bool split, bool renumber) const;
    QTextCharFormat listLabelFormat(const QTextBlock &block) const;
    bool needsSectionProjection(const QTextBlock &block) const;
    qreal defaultWordLineHeight(const QTextBlock &block) const;
    bool usesEastAsianLineHeight(const QTextBlock &block) const;
    bool isEastAsianFont(const QString &family) const;
    mutable QHash<QString, bool> m_eastAsianFonts;
    void appendProjectedText(QTextCursor &cursor, const QTextBlock &block, const QTextBlockFormat &blockFormat,
                             PositionMapping &mapping, QSizeF bodySize, qreal cellWidth) const;
    PositionMapping appendProjectedParagraph(QTextCursor &cursor, const QTextBlock &block,
                                              const QTextBlockFormat &format, QSizeF bodySize, qreal cellWidth = 0) const;
    void createSectionLayout(const PageSection &section, LayoutGroup &group) const;
    QTextTable *appendLayoutTable(QTextCursor &cursor, const QTextTable &source, LayoutGroup &group,
                                  qreal width, qreal em, int sourceOrigin = 0, qreal sideMargin = 0) const;
    void updateProjectedCellHeight(const QTextBlock &source, const QTextCursor &projected) const;
    struct ProjectionUpdate
    {
        int source;
        int sourceShift;
        bool samePageGeometry;
    };
    struct ParagraphEdit
    {
        const PositionMapping *previous;
        QTextBlock source;
        int shift;
    };
    std::optional<ParagraphEdit> paragraphEdit(const LayoutGroup &group, int priorShift = 0) const;
    std::optional<ProjectionUpdate> updateProjectedParagraph(LayoutGroup &group) const;
    bool updateProjectedParagraphBreak(qsizetype groupIndex) const;
    const QList<PageLine> &linesOnPage(const Page &page, const LayoutGroup &group) const;
    QList<PlacedPicture> placePictures(const PageSection &section, LayoutGroup &group) const;
    const LayoutGroup::EditableTable *projectedTable(int position) const;
    void placeTableGridlines(const LayoutGroup &group, const QTextDocument &document, int pageCount, qreal height) const;
    void placeTableDiagonals(const LayoutGroup &group, const QTextDocument &document, int pageCount, qreal pageHeight) const;
    static void resetSplitTablePadding(LayoutGroup &group);
    void placeTablePageBorders(LayoutGroup &group, const QTextDocument &document, qreal height) const;
    TablePageDecoration tablePageDecoration(const Page &page, const LayoutGroup &group) const;
    const LayoutGroup::EditableTable::ResizeGrid &tableGrid(
        const LayoutGroup::EditableTable &entry, const QAbstractTextDocumentLayout *layout) const;
    int positionInWideTable(const Page &page, const LayoutGroup &group, QPointF point) const;
    void placeTableHandles(LayoutGroup &group, const QTextDocument &document, int pageCount, qreal pageHeight) const;
    std::shared_ptr<const FloatingTablePreview> createFloatingTable(const Table &table, const QTextDocument &parent,
                                                                    QSizeF available) const;
    std::shared_ptr<const FloatingTablePreview> createFloatingTable(const QTextTable &table, const QTextDocument &parent,
                                                                    QSizeF available, qreal em) const;
    static QRectF floatingTableRect(const FloatingTablePreview &preview, const QRectF &paper, const QRectF &body,
                                    qreal anchor, bool insideLeft);
    void placeFloatingTables(const LayoutGroup &group, const QTextDocument &document) const;
    const PlacedTable *floatingTableAt(int position) const;
    static void appendTableHandle(Page &page, int position, QPointF topLeft);
    Line describeLine(const LayoutGroup &group, const QTextBlock &block, const QTextLine &line,
                      const QPointF &blockOrigin, const PlacedTable *floating = nullptr) const;
    std::unique_ptr<QTextDocument> createBandLayout(const PageSection &section, const Story &band,
                                                    qint64 number, int sectionPages, int totalPages) const;
    QMarginsF bodyMargins(const PageSection &section) const;
    struct PageBandLayout
    {
        std::unique_ptr<QTextDocument> document;
        const Story *story;
        qreal y;
        bool header;
    };
    QList<PlacedPicture> bandPictures(const Page &page, const PageBandLayout &band) const;
    std::optional<PageBandLayout> pageBand(const Page &page, bool header) const;
    void drawPageBand(QPainter &painter, const Page &page, const PageBandLayout &band, const QPalette &palette) const;
};
