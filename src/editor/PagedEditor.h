#pragma once

#include "editor/Editor.h"
#include "editor/drawing/ShapeTextEditor.h"
#include "layout/DocumentLayout.h"
#include "layout/drawing/ShapeGeometry.h"
#include "model/inline/InlineTypography.h"
#include "model/review/Comment.h"
#include "model/review/DocumentStatistics.h"
#include "model/review/Revision.h"
#include "model/reference/References.h"
#include "editor/selection/EditorSelection.h"
#include "editor/drawing/PictureHandles.h"
#include "editor/table/TableEditor.h"
#include "editor/table/TableLayoutCommands.h"
#include <QAbstractScrollArea>
#include <QImage>
#include <QPointer>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <functional>
#include <memory>

class DocxFile;
class QMenu;
struct GalleryStyle;

enum class PictureTransform { RotateRight, RotateLeft, FlipHorizontal, FlipVertical, Reset };
enum class SortType { Text, Number, Date };
enum class TableBorder { Top, Right, Bottom, Left, DiagonalDown, DiagonalUp, None, All, Outside,
                         Inside, InsideHorizontal, InsideVertical };
enum class TextCase { Sentence, Lower, Upper, Title, Toggle, HalfWidth, FullWidth };

class PagedEditor final : public QAbstractScrollArea, public Editor
{
    Q_OBJECT

public:
    static constexpr int MinZoom = 25;
    static constexpr int MaxZoom = 200;

    explicit PagedEditor(QWidget *parent = nullptr);

    QTextCharFormat characterFormat() const { return textEditor().cursor().charFormat(); }
    QString characterFontFamily() const;
    QTextBlockFormat paragraphFormat() const { return textEditor().cursor().blockFormat(); }
    Qt::Alignment alignment() const { return paragraphFormat().alignment(); }
    bool hasSelection() const { return m_selection.hasSelection(); }
    QString selectedText() const { return m_selection.text(); }
    bool canEdit() const;
    bool canFormat() const;
    bool canPaste() const;
    bool canCut() const;
    bool isInTable() const { return m_tableEditor.isActive(); }
    int tableColumnLimit() const;
    bool hasTableTarget() const;
    bool canApplyTableEdit(TableEdit edit) const;
    TableLayoutState tableLayoutState() const;
    void selectTableScope(TableSelectionScope scope);
    void editTable(TableEdit edit);
    void deleteTable();
    bool splitTableCell(int rows, int columns);
    void setTableRowHeight(qreal height, TableRowHeightRule rule = TableRowHeightRule::Minimum);
    void setTableColumnWidth(qreal width);
    void distributeTableRows();
    void distributeTableColumns();
    void autoFitTable(TableAutoFit mode);
    void alignTableCells(Qt::Alignment horizontal, QTextCharFormat::VerticalAlignment vertical);
    void toggleTableHeader();
    void setTableCellMargins(QMarginsF margins);
    void setTableProperties(std::optional<Qt::Alignment> align, std::optional<qreal> width,
                            std::optional<TableRowHeightRule> rule, qreal height);
    void setTableGridlines(bool visible);
    int pageCount() const;
    int currentPage() const;
    int viewportPage() const;
    qsizetype characterCount() const;
    enum class ZoomMode { Manual, Page, Width };
    struct ViewPage
    {
        QRectF paper;
        QRectF body;
    };
    struct TextMatch
    {
        int start;
        int end;
    };
    enum class RulerIndent { First, Hanging, Left, Right };

    int zoom() const { return m_zoom; }
    ZoomMode zoomMode() const { return m_zoomMode; }
    qreal viewScale() const { return scale(); }
    ViewPage viewPage(int page) const;
    QList<ViewPage> visibleViewPages() const;
    QImage pageThumbnail(int page, QSize size) const;
    int pageForPosition(int position) const;
    qreal viewYForPosition(int position) const;
    void jumpToPage(int page);
    void jumpToText(int start, int end = -1);
    QList<TextMatch> navigationMatches(const QString &query) const;
    void setPageGridVisible(bool visible);
    std::optional<QTextBlockFormat> rulerParagraphFormat() const;
    void applyRulerIndent(RulerIndent marker, qreal position, qreal bodyWidth);
    void setRulerGuide(std::optional<qreal> x);

    void load(DocxFile &file);
    void finishComposition();
    const DocumentLayout &layoutForPrinting();
    std::unique_ptr<DocumentLayout> selectionLayoutForPrinting(QTextDocument &contents);
    void formatText(const QTextCharFormat &format);
    void formatParagraph(const QTextBlockFormat &format);
    void changeCase(TextCase mode);
    void clearFormatting();
    void applyGalleryStyle(const GalleryStyle &preset);
    void applyList(QString format, QString label = {}, bool multilevel = false, int start = 1);
    void applyListLevels(QHash<int, NumberingLevel> levels, const QString &name = {});
    void assignList(int id, int depth = 0);
    bool isList(bool bullets) const;
    QHash<int, NumberingLevel> activeList() const;
    const Numbering &numbering() const;
    void setListDepth(int depth);
    bool changeListDepth(int step);
    void setTextBackground(QColor color, bool highlight);
    void setParagraphBackground(QColor color);
    void applyTableBorder(TableBorder mode, const QPen &pen);
    bool sortSelection(int column, SortType type, bool descending, bool keepHeader);
    int sortingColumnCount() const;
    QString inlineLayoutText() const;
    QTextCharFormat inlineLayoutFormat() const;
    void setInlineLayout(InlineLayout kind, QString option, bool enlarged, const QString &text = {});
    void copyFormatting();
    void pasteFormatting();
    void toggleFormatPainter(bool continuous = false);
    void setShowEditingMarks(bool show);
    bool formatPainterActive() const { return m_formatPainterActive; }
    void alignText(Qt::Alignment alignment);
    void changeParagraphIndent(int direction);
    bool findText(const QString &query, QTextDocument::FindFlags flags = {});
    bool replaceText(const QString &query, const QString &replacement, QTextDocument::FindFlags flags = {});
    int replaceAllText(const QString &query, const QString &replacement, QTextDocument::FindFlags flags = {});
    void setZoom(int percent);
    void fitPage(bool widthOnly);
    void setPageGuidesVisible(bool visible);
    void insertTable(int rows, int columns);
    void insertPicture(QImage image, const QString &name = {}, bool select = false);
    void insertShape(ShapePreset preset, const QString &name);
    void insertTextBox();
    void beginTextBoxDrawing(TextBoxDirection direction);
    void editSelectedTextBox();
    bool isEditingTextBox() const;
    bool textBoxHasSelection() const;
    void setShapePreset(ShapePreset preset);
    void setShapeStyle(const QColor &fill, const QColor &outline, qreal width);
    void setShapeTextDirection(TextBoxDirection direction);
    void setShapeTextAlignment(Qt::Alignment alignment);
    std::optional<GraphicShape> selectedShape() const;
    void setShapeColor(bool outline, const QColor &color);
    void setShapeOutlineWidth(qreal width);
    bool canTransformPicture() const;
    PictureRef selectedPicture() const;
    void formatPicture(const std::function<void(PictureAppearance &)> &change);
    void cropPictureToRatio(qreal ratio);
    void setPictureDescription(const QString &description);
    void replacePictureImage(QImage image);
    bool compressPicture();
    bool removePictureBackground();
    void showPicturePositionDialog();
    void alignPicture(AnchorReference reference, AnchorAlignment horizontal, AnchorAlignment vertical);
    void moveSelectedPictureLayer(int direction, bool extreme = false);
    void distributePictures(Qt::Orientation axis);
    bool canDistributePictures() const;
    void addPictureWrappingActions(QMenu &menu);
    struct DrawingEntry
    {
        int position;
        DrawingRef drawing;
        bool selected;
        bool editable;
    };
    QList<DrawingEntry> drawingEntries() const;
    void selectDrawingFromPane(int position);
    void setDrawingHidden(int position, bool hidden);
    void moveDrawingLayer(int position, int direction, bool extreme = false);
    void showPictureSizeDialog();
    void addPictureRotationActions(QMenu &menu);
    void setPictureSize(QSizeF size, bool lockAspect);
    void transformPicture(PictureTransform operation);
    void setPictureWrapping(std::optional<PictureWrap> wrap, bool behind = false);
    void insertPageBreak();
    void insertBlankPage();
    bool canInsertCover() const;
    QString coverTemplate() const;
    void insertCover(QStringView id);
    struct CommentEntry
    {
        int id;
        DocumentComment note;
        int start = -1;
        int end = -1;
    };
    bool canComment() const;
    QTextCursor commentRange() const;
    bool addComment(const QString &text);
    bool addComment(const QString &text, const QTextCursor &range);
    void setCommentDraftRange(const QTextCursor &range);
    QList<CommentEntry> reviewComments() const;
    int currentComment() const;
    void revealComment(int id);
    void navigateComment(int direction);
    void deleteCurrentComment();
    void setCommentsVisible(bool visible);
    DocumentStatistics documentStatistics() const;
    bool trackingRevisions() const;
    void setTrackingRevisions(bool enabled);
    bool hasTextRevisions() const;
    bool canResolveRevision() const;
    void navigateRevision(int direction);
    void resolveRevision(bool accept);
    struct ReferenceTarget
    {
        QTextBlock block;
        QString text;
        QString bookmark;
        int level = 0;
        std::optional<CaptionKind> caption;
    };
    struct NoteEntry
    {
        NoteKind kind;
        int id;
        int position;
        int end;
        QString label;
        QString text;
    };
    bool canInsertReference() const;
    bool canSetOutline() const;
    int outlineLevel() const;
    void setOutlineLevel(int level);
    bool hasReferenceGroup(Reference::Group group) const;
    bool insertContents();
    QList<NoteEntry> referenceNotes() const;
    bool insertNote(NoteKind kind, const QString &text);
    void nextFootnote();
    void revealNote(const NoteEntry &note);
    CitationStyle citationStyle() const;
    void setCitationStyle(CitationStyle style);
    QList<CitationSource> citationSources() const;
    bool hasCitedSources() const;
    bool insertCitation(const CitationSource &source);
    bool insertBibliography();
    CaptionKind captionContext() const;
    bool insertCaption(CaptionKind kind, const QString &text);
    QList<ReferenceTarget> referenceTargets() const;
    bool hasCaptions() const;
    bool insertFigureList();
    bool insertCrossReference(const QTextBlock &target, bool pageNumber);

    void editPageBand(bool header);
    void insertPageNumber(bool header);
    bool canLink() const;
    bool hasHyperlink() const;
    void editHyperlink();
    void followHyperlink();
    void clearHyperlink();
    void selectAll();
    void undo();
    void redo();
    void copy();
    void cut();
    void paste();

signals:
    void editorStateChanged();
    void documentLoaded();
    void viewportChanged(int page, int totalPages, int zoom);
    void viewGeometryChanged();
    void zoomModeChanged();
    void editBlocked();
    void findRequested(bool replace);
    void paragraphSettingsRequested();
    void tableLayoutRequested();
    void commentAdded();
    void referenceNotice(const QString &message);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    bool focusNextPrevChild(bool next) override;
    void scrollContentsBy(int dx, int dy) override;
    void inputMethodEvent(QInputMethodEvent *event) override;
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override;

private:
    DocxFile *m_file = nullptr;
    QImage m_layoutDevice;
    DocumentLayout m_layout;
    EditorSelection m_selection{m_cursor};
    TableEditor m_tableEditor{m_cursor};
    QTimer m_blink;
    std::optional<qreal> m_preferredColumn;
    bool m_composing = false;
    int m_preeditCursor = 0;
    int m_zoom = 100;
    ZoomMode m_zoomMode = ZoomMode::Manual;
    bool m_resizingForZoom = false;
    bool m_pageGridVisible = false;
    std::optional<qreal> m_rulerGuideX;
    int m_reportedPage = 0;
    int m_reportedPageCount = 0;
    int m_reportedZoom = 0;
    bool m_pageGuidesVisible = true;
    bool m_caretVisible = true;
    bool m_hidePreeditCursor = false;
    bool m_selecting = false;
    bool m_updatingTypedText = false;
    struct FormatSample
    {
        QTextCharFormat text;
        std::optional<QTextBlockFormat> paragraph;
    };
    std::optional<FormatSample> m_formatSample;
    bool m_formatPainterActive = false;
    bool m_continuousPainter = false;
    std::unique_ptr<ShapeTextEditor> m_shapeTextEdit;
    Editor &textEditor();
    const Editor &textEditor() const;
    bool hasTextSelection() const;
    void textFormattingChanged();
    struct ShapeDraw
    {
        Drawing drawing;
        int page = -1;
        QPointF start;
        QRectF preview;
    };
    std::optional<ShapeDraw> m_shapeDraw;
    struct PictureLocation
    {
        QRectF rect;
        QRectF clip;
        int page;
        int referencePage;
    };
    struct PictureDrag
    {
        PictureRef picture;
        PictureLocation location;
        QPointF press;
        std::optional<PictureHandle> handle;
        QSizeF limit;
        QRectF preview;
        qreal rotation;
        bool moved = false;
        int previewPage = -1;
        QPointF grabOffset;
        QPointF pointer;
    };
    std::optional<PictureDrag> m_pictureDrag;
    QTimer m_pictureScroll;
    struct TableResizeDrag
    {
        DocumentLayout::TableResizeGuide guide;
        QPointer<QTextTable> table;
        QPointF press;
        QList<qreal> widths;
        int revision;
        qreal widthGrowth;
        qreal borderWidth;
        qreal indent;
        qreal delta = 0;
    };
    std::optional<TableResizeDrag> m_tableResize;

    static constexpr int OuterMargin = 24;
    void applyZoom(int percent);
    void updateFitZoom(int page);
    void centerViewPage(int page);
    void drawViewGrid(QPainter &painter, const QRectF &body) const;
    qreal actualSizeScale() const { return qreal(logicalDpiX()) / m_layoutDevice.logicalDpiX(); }
    qreal scale() const { return actualSizeScale() * m_zoom / 100.0; }
    int pageAtViewportY(qreal y) const;
    QPointF pageOrigin(int index) const;
    bool isOnPaper(QPointF point) const;
    int positionAt(QPointF point) const;
    int selectionPositionAt(QPointF point) const;
    void selectTextAt(QPointF point, bool extend);
    int tableHandleAt(QPointF point) const;
    int pictureAt(QPointF point, bool includeBehind = false) const;
    PictureAnchor pictureAnchorForSelection(const Picture &picture) const;
    QList<PlacedPicture> picturesForDistribution() const;
    std::optional<PictureLocation> selectedPictureLocation() const;
    void selectPicture(int position);
    QTextCursor drawingCursor(int position);
    void insertDrawing(Drawing drawing, bool select);
    void replaceSelectedPicture(const PictureRef &picture, int destination = -1);
    QSizeF inlinePictureLimit(const QTextCursor &cursor) const;
    QSizeF pictureSizeLimit(const Picture &picture, const PictureLocation &location) const;
    void updatePointerCursor(QPointF point);
    std::optional<DocumentLayout::TableResizeGuide> tableResizeAt(QPointF point) const;
    bool beginTableResize(QPointF point);
    void updateTableResize(QPointF point, Qt::KeyboardModifiers modifiers);
    void finishTableResize(QPointF point, Qt::KeyboardModifiers modifiers);
    QLineF tableResizeLine() const;
    void drawTableResize(QPainter &painter) const;
    void commitTableResize(const TableResizeDrag &drag, const QList<qreal> &widths, std::optional<qreal> indent);
    bool beginPictureControlDrag(QPointF point);
    void beginPictureMove(QPointF point);
    void updatePictureMove(PictureDrag &drag, QPointF point);
    void updatePictureDrag(QPointF point, Qt::KeyboardModifiers modifiers);
    void finishPictureDrag(QPointF point, Qt::KeyboardModifiers modifiers);
    void finishPictureMove(const PictureDrag &drag, QPointF point);
    void scrollPictureDrag();
    void drawPictureControls(QPainter &painter) const;
    void selectForContextMenu(QPointF point);
    bool openTextRegion(QPointF point);
    bool editExistingBand(DocumentLayout::BandText band);
    bool isCommentRange(const QTextCursor &range) const;
    void updateCommentRanges() const;
    QTextCursor m_commentDraftRange;
    mutable int m_commentDocumentRevision = -1;
    mutable QMap<int, QPair<int, int>> m_commentRanges;
    int m_currentComment = -1;

    struct RevisionRange
    {
        int drawing = -1;
        int start;
        int end;
        RevisionMark mark;
    };
    mutable int m_indexedRevision = -1;
    mutable QList<RevisionRange> m_reviewRevisions;
    RevisionMark m_typingRevision;
    void updateRevisionRanges() const;
    QList<RevisionRange> selectedRevisions() const;
    void selectRevision(const RevisionRange &range);
    QTextCharFormat trackedInsertionFormat(const QTextCursor &at, QTextCharFormat format);
    void removeTrackedText(QTextCursor &caret, const QList<QTextCursor> &ranges, int position);
    void replaceTrackedText(QTextCursor &caret, const QString &text);
    void commitTrackedText(QTextCursor &caret, const QInputMethodEvent &event);
    void removeSelectionForEdit();
    void markPastedText(QTextCursor &caret, int start);
    void deleteTrackedCharacter(QTextCursor &caret, QTextCursor::MoveOperation direction);
    bool containsDeletedText(const QTextCursor &range) const;
    void startShapeTextEditing(int position, std::optional<QPointF> point = {});
    void syncShapeTextEditing();
    void endShapeTextEditing();
    bool shapeTextAreaAt(const Drawing &drawing, const PictureLocation &location, QPointF point) const;
    bool placeShapeTextCursor(QPointF point, bool extend);
    bool editShapeTextKey(QKeyEvent &event);
    void shapeTextInputMethod(QInputMethodEvent &event);
    QVariant shapeTextInputQuery(Qt::InputMethodQuery query) const;
    void commitShapeText();
    void shapeTextCursorChanged();
    ShapeText textWithPreedit() const;
    std::optional<ShapeGeometry::TextPreview> shapeTextPreview() const;
    void beginShapeDrawing(Drawing drawing);
    void placeDrawnShape(ShapeDraw draw);
    bool startShapeDrag(QPointF point);
    void moveShapeDrag(QPointF point);
    void finishShapeDrag(QPointF point);
    void cancelShapeDrawing();
    void drawShapePreview(QPainter &painter) const;
    void editShape(const std::function<void(GraphicShape &)> &change);
    void addPictureActions(QMenu &menu);
    void addTextContextActions(QMenu &menu);
    QTextCursor hyperlinkRange() const;
    struct ReferenceGroupRange
    {
        QTextBlock first;
        QTextBlock last;
    };
    mutable int m_referenceRevision = -1;
    mutable QMap<Reference::Group, ReferenceGroupRange> m_referenceGroups;
    mutable QList<ReferenceTarget> m_referenceTargets;
    mutable QList<NoteEntry> m_referenceNotes;
    mutable QSet<QString> m_citedSources;
    int m_lastFootnote = -1;
    void indexReferences() const;
    QTextCursor referenceFieldCursor() const;
    QTextCursor referenceParagraphCursor(bool before) const;
    QString ensureReferenceBookmark(const QTextBlock &block);
    bool followReferenceBookmark(QStringView name);
    bool activateReferenceAt(QPointF point, Qt::KeyboardModifiers modifiers);
    void insertReferenceField(QTextCursor &cursor, const QString &instruction, const QString &text,
                              const QString &bookmark = {});
    QTextCursor writeReferenceGroup(Reference::Group kind, const QString &instruction,
                                    const QList<Paragraph> &paragraphs, const ReferenceGroupRange &existing);
    bool buildReferenceList(Reference::Group kind);
    void refreshReferenceValues(bool repaginate, bool contentsOnly = false);
    void renumberReferenceNotes();
    bool deleteNoteMark(QTextCursor::MoveOperation direction);
    QString hyperlinkTarget() const;
    void addTableContextActions(QMenu &menu, QTextTable &table, QRect cells);
    QPair<QTextTable *, QRect> tableEditTarget() const;
    void editTableFormatting(const std::function<void(QTextTable &, QRect)> &apply);
    QRectF toViewport(const DocumentLayout::CursorLocation &location) const;
    void updateScrollBars();
    void updateViewportStatus();
    void revealCursor();
    void cursorChanged(bool reveal = true, bool keepColumn = false, bool textEdited = false);
    bool editableRange(const QTextCursor &range) const;
    bool ensureEditable(const QTextCursor &range);
    QTextCursor findEditableText(const QString &query, int from, QTextDocument::FindFlags flags) const;
    void insertText(QString text, bool group = false);
    void insertParagraph(bool pageBreak, bool blankPage = false);
    void deleteText(QTextCursor::MoveOperation direction);
    bool atStartOfListItem() const;
    void clearPreedit();
    void stopFormatPainter();
    QTextCursor inlineLayoutTarget() const;
    QList<QTextCursor> formattingTargets() const;
    void applyFormatting(const FormatSample &sample, bool wordAtCaret, bool entireParagraph = false);
    void refreshPreedit();
};
