#pragma once

#include "layout/DocumentLayout.h"
#include "model/inline/InlineTypography.h"
#include "editor/selection/EditorSelection.h"
#include "editor/drawing/PictureHandles.h"
#include "editor/table/TableEditor.h"
#include "editor/table/TableLayoutCommands.h"
#include <QAbstractScrollArea>
#include <QImage>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <functional>

class DocxFile;
class QMenu;
struct GalleryStyle;

enum class PictureTransform { RotateRight, RotateLeft, FlipHorizontal, FlipVertical, Reset };
enum class SortType { Text, Number, Date };
enum class TableBorder { Top, Right, Bottom, Left, DiagonalDown, DiagonalUp, None, All, Outside,
                         Inside, InsideHorizontal, InsideVertical };
enum class TextCase { Sentence, Lower, Upper, Title, Toggle, HalfWidth, FullWidth };

class PagedEditor final : public QAbstractScrollArea
{
    Q_OBJECT

public:
    static constexpr int MinZoom = 25;
    static constexpr int MaxZoom = 200;

    explicit PagedEditor(QWidget *parent = nullptr);

    QTextDocument &document() { return m_document; }
    QTextCharFormat characterFormat() const { return m_cursor.charFormat(); }
    QString characterFontFamily() const;
    QTextBlockFormat paragraphFormat() const { return m_cursor.blockFormat(); }
    Qt::Alignment alignment() const { return m_cursor.blockFormat().alignment(); }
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
    int zoom() const { return m_zoom; }

    void load(DocxFile &file);
    void finishComposition();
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
    void insertPicture(QImage image, const QString &name = {});
    void insertShape(ShapePreset preset, const QString &name);
    void insertTextBox();
    std::optional<GraphicShape> selectedShape() const;
    void setShapeColor(bool outline, const QColor &color);
    void setShapeOutlineWidth(qreal width);
    bool canTransformPicture() const;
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
    void moveDrawingLayer(int position, int direction);
    void showPictureSizeDialog();
    void addPictureRotationActions(QMenu &menu);
    void setPictureSize(QSizeF size, bool lockAspect);
    void transformPicture(PictureTransform operation);
    void setPictureWrapping(std::optional<PictureWrap> wrap, bool behind = false);
    void insertPageBreak();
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
    void editBlocked();
    void findRequested(bool replace);
    void paragraphSettingsRequested();
    void tableLayoutRequested();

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
    QTextDocument m_document;
    DocumentLayout m_layout;
    QTextCursor m_cursor;
    EditorSelection m_selection{m_cursor};
    TableEditor m_tableEditor{m_cursor};
    QTimer m_blink;
    std::optional<qreal> m_preferredColumn;
    bool m_composing = false;
    int m_preeditCursor = 0;
    int m_zoom = 100;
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

    qreal actualSizeScale() const { return qreal(logicalDpiX()) / m_layoutDevice.logicalDpiX(); }
    qreal scale() const { return actualSizeScale() * m_zoom / 100.0; }
    int pageAtViewportY(qreal y) const;
    QPointF pageOrigin(int index) const;
    int positionAt(QPointF point) const;
    int selectionPositionAt(QPointF point) const;
    int tableHandleAt(QPointF point) const;
    int pictureAt(QPointF point, bool includeBehind = false) const;
    PictureRef selectedPicture() const;
    std::optional<PictureLocation> selectedPictureLocation() const;
    void selectPicture(int position);
    QTextCursor drawingCursor(int position);
    void insertDrawing(Drawing drawing, bool select);
    void replaceSelectedPicture(const PictureRef &picture, int destination = -1);
    QSizeF inlinePictureLimit(const QTextCursor &cursor) const;
    QSizeF pictureSizeLimit(const Picture &picture, const PictureLocation &location) const;
    void updatePictureCursor(QPointF point);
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
    void editSelectedTextBox();
    void addPictureActions(QMenu &menu);
    void addTextContextActions(QMenu &menu);
    QTextCursor hyperlinkRange() const;
    QString hyperlinkTarget() const;
    void editHyperlink();
    void clearHyperlink();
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
    void insertParagraph(bool pageBreak);
    void deleteText(QTextCursor::MoveOperation direction);
    bool atStartOfListItem() const;
    void clearPreedit();
    void stopFormatPainter();
    QTextCursor inlineLayoutTarget() const;
    QList<QTextCursor> formattingTargets() const;
    void applyFormatting(const FormatSample &sample, bool wordAtCaret, bool entireParagraph = false);
    void refreshPreedit();
};
