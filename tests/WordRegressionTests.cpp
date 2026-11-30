#include "io/docx/DocxFile.h"
#include "editor/qt/DocumentBlock.h"
#include "ui/window/MainWindow.h"
#include "ui/drawing/PicturePositionDialog.h"
#include "editor/PagedEditor.h"
#include "editor/qt/PictureObject.h"
#include "editor/qt/DocumentAdapter.h"
#include "layout/drawing/PictureGeometry.h"
#include "ui/ribbon/FontFamilyNames.h"
#include "ui/ribbon/TableGrid.h"
#include "model/style/GalleryStyles.h"
#include "model/table/CellBorders.h"
#include "io/zip/ZipPackage.h"

#include <QClipboard>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QDockWidget>
#include <QAbstractItemView>
#include <QDir>
#include <QDomDocument>
#include <QInputMethodEvent>
#include <QInputDialog>
#include <QLineF>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTextFrame>
#include <QTextEdit>
#include <QTextTable>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

using namespace Qt::StringLiterals;

static bool isTableInk(const QColor &pixel)
{
    return pixel.red() >= 60 && pixel.red() < 228 && pixel.blue() - pixel.red() > 8
        && pixel.green() > pixel.red() && pixel != QColor(204, 213, 225);
}

static QComboBox *ribbonCombo(QWidget &window, QStringView name)
{
    for (auto *combo : window.findChildren<QComboBox *>()) {
        if (combo->accessibleName() == name)
            return combo;
    }
    return nullptr;
}

class WordRegressionTests : public QObject
{
    Q_OBJECT

private slots:
    void inputAndSave();
    void insertsTabInBodyWithOtherFocusableWidgets();
    void homeRibbonFormattingAndRoundTrip();
    void homeSortAndTableBorders();
    void opensHomeListGalleries();
    void opensLatestRequestedDocument();
    void editsParagraphSettingsAndReopens();
    void opensReadableFontMenus();
    void readsLocalizedFontFamilyNames();
    void showsChineseFontNamesWithoutRenamingDocumentFonts();
    void scrollsRibbonWithoutBottomBar();
    void insertsTableFromToolbarAndMenuBar();
    void tableLayoutFollowsSelectionAndSavesProperties();
    void insertsAndEditsTableCells();
    void inlinePicturesRoundTrip();
    void insertsAndEditsVectorShapes();
    void paintsPictureWithinTableCell();
    void changesPictureGeometryAndReopens_data();
    void changesPictureGeometryAndReopens();
    void dragsInlinePictureControls();
    void movesBodyPictureAcrossPages();
    void movesInlinePictureBetweenTableCells();
    void resizesPictureThroughRibbon();
    void anchoredPictureReflowsAndRoundTrips();
    void placesHeaderAnchorBehindBody();
    void wrapsTightAndThroughContours();
    void editsAnchorReferencesInPositionDialog();
    void nestedTablesRoundTrip();
    void nestedTablesPaginateInsideCell();
    void selectsTextAndNestedCellRectangles();
    void targetsContextMenuSelection();
    void contextMenuFormatsAndLinks();
    void contextMenuEditsImportedTable();
    void contextMenuChangesPictureWrapping();
    void pastesStructuredSelection();
    void extendsSelectionByVisualColumn();
    void keepsCellRectangleAcrossSeparateTables();
    void managesDrawingSelectionPane();
    void insertsTextBoxWithIndependentEditor();
    void editsMixedTextAndTableSelections();
    void selectsTextPicturesAndTablesTogether();
    void preservesTablePageBreakOnReopen();
    void editsMergedTableOnLandscapePage();
    void editsVerticallyMergedTableOnContinuationPage();
    void insertsAfterTrailingPreviewTable();
    void paintsWideTableInsideSectionMargins_data();
    void paintsWideTableInsideSectionMargins();
    void paginatePastedText();
    void scrollsWithWheelAndTrackpad();
    void statusBarFollowsViewport();
    void findsAndReplacesEditableText();
    void roundTripPreservesComplexContent();
    void sectionPageGeometry();
    void readsDocumentModelBeforeLayout();
    void wordPageMarginsZoomAndGuides();
    void webSamples();
};

void WordRegressionTests::insertsTabInBodyWithOtherFocusableWidgets()
{
    DocxFile file;
    QWidget window;
    QVBoxLayout layout(&window);
    PagedEditor editor;
    QPushButton next(u"下一个控件"_s);
    layout.addWidget(&editor);
    layout.addWidget(&next);
    QWidget::setTabOrder(&editor, &next);
    editor.load(file);
    window.resize(850, 650);
    window.show();
    editor.setFocus();
    QTRY_VERIFY(editor.hasFocus());

    QTest::keyClicks(&editor, "alpha");
    QTest::keyClick(&editor, Qt::Key_Tab);
    QCOMPARE(editor.document().toPlainText(), u"alpha\t"_s);
    QVERIFY(editor.hasFocus());
    QTest::keyClicks(&editor, "beta");
    QCOMPARE(editor.document().toPlainText(), u"alpha\tbeta"_s);

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"tab.docx"_s);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    QTextDocument document;
    reopened.populate(document);
    QCOMPARE(document.toPlainText(), u"alpha\tbeta"_s);

    QTest::keyClick(&editor, Qt::Key_Return);
    editor.applyList(u"decimal"_s, {}, true);
    QTest::keyClick(&editor, Qt::Key_Tab);
    QCOMPARE(editor.paragraphFormat().intProperty(DocumentBlock::NumberingLevel), 1);
    QTest::keyClick(&editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QCOMPARE(editor.paragraphFormat().intProperty(DocumentBlock::NumberingLevel), 0);
    QCOMPARE(editor.document().toPlainText(), u"alpha\tbeta\n"_s);
    QVERIFY(editor.hasFocus());
}

void WordRegressionTests::homeRibbonFormattingAndRoundTrip()
{
    DocxFile file;
    MainWindow window;
    auto *editor = window.findChild<PagedEditor *>();
    QVERIFY(editor);
    editor->load(file);
    QInputMethodEvent input;
    input.setCommitString(u"alpha Beta 中文\nGamma delta\n10\n20"_s);
    QApplication::sendEvent(editor, &input);
    const auto button = [&](QStringView name) -> QToolButton * {
        for (auto *candidate : window.findChildren<QToolButton *>())
            if (candidate->accessibleName() == name)
                return candidate;
        return nullptr;
    };
    const auto invoke = [&](QStringView control, QStringView name) {
        auto *tool = button(control);
        QVERIFY(tool);
        QVERIFY(tool->isEnabled());
        QVERIFY(tool->menu());
        for (auto *action : tool->menu()->actions()) {
            if (action->text() == name) {
                QVERIFY(action->isEnabled());
                action->trigger();
                return;
            }
        }
        auto *menu = tool->menu();
        menu->popup(tool->mapToGlobal(QPoint(0, tool->height())));
        QTRY_VERIFY(menu->isVisible());
        for (auto *tile : menu->findChildren<QToolButton *>()) {
            if (tile->accessibleName() == name) {
                QVERIFY(tile->isEnabled());
                QVERIFY(!tile->icon().isNull());
                QTest::mouseClick(tile, Qt::LeftButton);
                QTRY_VERIFY(!menu->isVisible());
                return;
            }
        }
        menu->close();
        QFAIL("Home ribbon action or gallery tile does not exist");
    };
    QVERIFY(editor->findText(u"alpha Beta"_s));
    invoke(u"更改大小写", u"大写");
    QVERIFY(editor->document().toPlainText().startsWith(u"ALPHA BETA"));
    editor->undo();
    QVERIFY(editor->findText(u"alpha Beta"_s));
    invoke(u"更改大小写", u"大写");
    QVERIFY(editor->findText(u"ALPHA"_s));
    invoke(u"突出显示", u"黄色");
    invoke(u"字符底纹", u"#DEEBF7");
    invoke(u"底纹", u"#E2EFDA");
    invoke(u"字体颜色", u"红色");
    QCOMPARE(editor->characterFormat().foreground().color(), QColor(Qt::red));
    invoke(u"字体颜色", u"自动");
    QCOMPARE(editor->characterFormat().foreground().style(), Qt::NoBrush);
    editor->copyFormatting();
    QVERIFY(editor->findText(u"Gamma"_s));
    editor->pasteFormatting();
    QCOMPARE(editor->characterFormat().property(DocumentBlock::Highlight).value<QColor>(), QColor(Qt::yellow));
    QVERIFY(editor->findText(u"Gamma"_s));
    auto *clear = button(u"清除所有格式");
    QVERIFY(clear && clear->isEnabled());
    clear->click();
    QVERIFY(!editor->characterFormat().property(DocumentBlock::Highlight).value<QColor>().isValid());

    QVERIFY(editor->findText(u"Gamma"_s));
    auto *heading = button(u"标题 1");
    QVERIFY(heading && heading->isEnabled());
    heading->click();
    QCOMPARE(editor->paragraphFormat().headingLevel(), 1);

    QVERIFY(editor->findText(u"10"_s));
    invoke(u"多级列表", u"1.  1.1.  1.1.1.");
    const int list = editor->paragraphFormat().intProperty(DocumentBlock::NumberingId);
    QVERIFY(list > 0);
    QVERIFY(editor->changeListDepth(1));
    QCOMPARE(editor->paragraphFormat().intProperty(DocumentBlock::NumberingLevel), 1);

    QVERIFY(editor->findText(u"中文"_s));
    editor->setInlineLayout(InlineLayout::TwoLines, u"square"_s, false, u"中文"_s);
    QVERIFY(editor->findText(u"20"_s));
    editor->setInlineLayout(InlineLayout::Enclosed, u"◇"_s, true, u"20"_s);
    auto *marks = button(u"显示/隐藏编辑标记");
    QVERIFY(marks && marks->isEnabled());
    marks->click();
    QVERIFY(marks->isChecked());
    marks->click();
    QVERIFY(!marks->isChecked());

    const auto path = QTemporaryDir{};
    QVERIFY(path.isValid());
    const auto filename = path.filePath(u"home.docx"_s);
    // A new document has no style or numbering parts until the editor creates them.
    QString error;
    QVERIFY2(file.save(filename, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(filename, error), qPrintable(error));
    QTextDocument restored;
    reopened.populate(restored);
    QCOMPARE(restored.toPlainText(), editor->document().toPlainText());
    QCOMPARE(restored.find(u"ALPHA"_s).charFormat().property(DocumentBlock::Highlight).value<QColor>(),
             QColor(Qt::yellow));
    QCOMPARE(restored.find(u"ALPHA"_s).charFormat().background().color(), QColor(u"#deebf7"_s));
    QCOMPARE(restored.begin().blockFormat().background().color(), QColor(u"#e2efda"_s));
    QCOMPARE(restored.find(u"Gamma"_s).blockFormat().headingLevel(), 1);
    QVERIFY(reopened.model().styles.definitions.contains(u"Heading1"_s));
    QCOMPARE(restored.find(u"10"_s).blockFormat().intProperty(DocumentBlock::NumberingLevel), 1);
    QVERIFY(reopened.model().numbering.level({list, 1}));
    QImage device(16, 16, QImage::Format_ARGB32_Premultiplied);
    DocumentLayout layout(restored, device);
    layout.setSections(reopened.sections());
    const auto position = restored.find(u"10"_s).selectionStart();
    const auto plain = layout.locateCursor(position).rect.left();
    layout.setNumbering(reopened.model().numbering);
    QVERIFY(layout.locateCursor(position).rect.left() > plain + 4);
    QCOMPARE(restored.find(u"中文"_s).charFormat().intProperty(InlineTypography::Kind), int(InlineLayout::TwoLines));
    QCOMPARE(restored.find(u"20"_s).charFormat().intProperty(InlineTypography::Kind), int(InlineLayout::Enclosed));
    QCOMPARE(restored.find(u"20"_s).charFormat().stringProperty(InlineTypography::Option), u"◇"_s);
}
void WordRegressionTests::opensHomeListGalleries()
{
    MainWindow window;
    window.resize(1180, 740);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    QVERIFY(editor);
    const auto menuFor = [&](QStringView name) -> QMenu * {
        for (auto *button : window.findChildren<QToolButton *>())
            if (button->accessibleName() == name)
                return button->menu();
        return nullptr;
    };
    const auto tile = [](QMenu *menu, QStringView name, QStringView section = {}) -> QToolButton * {
        for (auto *button : menu->findChildren<QToolButton *>()) {
            if (button->accessibleName() == name && (section.isEmpty()
                || button->parentWidget()->parentWidget()->accessibleName() == section))
                return button;
        }
        return nullptr;
    };
    auto *bullets = menuFor(u"项目符号库");
    QVERIFY(bullets);
    bullets->popup(window.mapToGlobal(QPoint(30, 112)));
    QTRY_VERIFY(bullets->isVisible());
    auto *circle = tile(bullets, u"○", u"项目符号库");
    auto *square = tile(bullets, u"■", u"项目符号库");
    QVERIFY(circle && square);
    QCOMPARE(circle->y(), square->y());
    QVERIFY(circle->x() < square->x());
    QTest::keyClick(bullets, Qt::Key_Tab);
    QVERIFY(qobject_cast<QToolButton *>(QApplication::focusWidget()));
    circle->setFocus();
    QTest::keyClick(circle, Qt::Key_Right);
    QCOMPARE(QApplication::focusWidget(), square);
    QTest::keyClick(square, Qt::Key_Return);
    QTRY_VERIFY(!bullets->isVisible());
    const int bulletId = editor->paragraphFormat().intProperty(DocumentBlock::NumberingId);
    QVERIFY(editor->numbering().level({bulletId, 0}));
    QCOMPARE(editor->numbering().level({bulletId, 0})->label, u"■"_s);

    bullets->popup(window.mapToGlobal(QPoint(30, 112)));
    QTRY_VERIFY(bullets->isVisible());
    auto *recent = tile(bullets, u"■", u"最近使用过的项目符号");
    QVERIFY(recent && recent->isChecked());
    QVERIFY(tile(bullets, u"■", u"文档项目符号"));
    auto *none = tile(bullets, u"取消项目符号");
    QVERIFY(none);
    QTest::mouseClick(none, Qt::LeftButton);
    QCOMPARE(editor->paragraphFormat().intProperty(DocumentBlock::NumberingId), 0);
    QToolButton *quickBullet = nullptr;
    for (auto *button : window.findChildren<QToolButton *>()) {
        if (button->accessibleName() == u"项目符号") {
            quickBullet = button;
            break;
        }
    }
    QVERIFY(quickBullet);
    quickBullet->click();
    QCOMPARE(editor->paragraphFormat().intProperty(DocumentBlock::NumberingId), bulletId);
    quickBullet->click();
    QCOMPARE(editor->paragraphFormat().intProperty(DocumentBlock::NumberingId), 0);

    auto *numbering = menuFor(u"编号库");
    QVERIFY(numbering);
    numbering->popup(window.mapToGlobal(QPoint(30, 112)));
    QTRY_VERIFY(numbering->isVisible());
    auto *number = tile(numbering, u"一、二、三、", u"编号库");
    QVERIFY(number && !number->icon().isNull());
    QTest::mouseClick(number, Qt::LeftButton);
    const int id = editor->paragraphFormat().intProperty(DocumentBlock::NumberingId);
    QVERIFY(editor->numbering().level({id, 0}));
    QCOMPARE(editor->numbering().level({id, 0})->format, u"chineseCounting"_s);

    auto *styles = menuFor(u"展开样式库");
    QVERIFY(styles);
    styles->popup(window.mapToGlobal(QPoint(30, 112)));
    QTRY_VERIFY(styles->isVisible());
    auto *heading = tile(styles, u"标题 3");
    QVERIFY(heading && !heading->icon().isNull() && heading->isVisible());
    QTest::mouseClick(heading, Qt::LeftButton);
    QCOMPARE(editor->paragraphFormat().headingLevel(), 3);
}

void WordRegressionTests::homeSortAndTableBorders()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QInputMethodEvent input;
    input.setCommitString(u"30\n2\n10"_s);
    QApplication::sendEvent(&editor, &input);
    editor.selectAll();
    QVERIFY(editor.sortSelection(0, SortType::Number, false, false));
    QCOMPARE(editor.document().toPlainText(), u"2\n10\n30"_s);
    editor.undo();
    QCOMPARE(editor.document().toPlainText(), u"30\n2\n10"_s);

    QTest::keyClick(&editor, Qt::Key_End, Qt::ControlModifier);
    QTest::keyClick(&editor, Qt::Key_Return);
    editor.insertTable(3, 2);
    auto frames = editor.document().rootFrame()->childFrames();
    QVERIFY(!frames.isEmpty());
    auto *table = qobject_cast<QTextTable *>(frames.first());
    QVERIFY(table);
    const QString values[][2] = {{u"列号"_s, u"名称"_s}, {u"9"_s, u"九"_s}, {u"3"_s, u"三"_s}};
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 2; ++col)
            table->cellAt(row, col).firstCursorPosition().insertText(values[row][col]);
    QVERIFY(editor.findText(u"列号"_s));
    QVERIFY(editor.sortSelection(0, SortType::Number, false, true));
    QCOMPARE(table->cellAt(1, 0).firstCursorPosition().block().text(), u"3"_s);
    QCOMPARE(table->cellAt(1, 1).firstCursorPosition().block().text(), u"三"_s);
    QVERIFY(editor.findText(u"三"_s));
    QPen pen(QBrush(Qt::red), 2.0, Qt::DashLine);
    editor.applyTableBorder(TableBorder::All, pen);
    editor.applyTableBorder(TableBorder::DiagonalDown, pen);
    QCOMPARE(CellBorders::pen(table->cellAt(1, 1).format().toTableCellFormat(), 4).color(), QColor(Qt::red));

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"borders.docx"_s);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile restored;
    QVERIFY2(restored.open(path, error), qPrintable(error));
    const auto &body = restored.model().body.blocks;
    QCOMPARE(std::get<Paragraph>(body.first()).plainText(), u"30"_s);
    const auto found = std::find_if(body.cbegin(), body.cend(), [](const auto &entry) {
        return std::holds_alternative<std::shared_ptr<const Table>>(entry);
    });
    QVERIFY(found != body.cend());
    const auto &cell = std::get<std::shared_ptr<const Table>>(*found)->rows.at(1).cells.at(1);
    QCOMPARE(std::get<Paragraph>(cell.content.blocks.first()).plainText(), u"三"_s);
    QCOMPARE(CellBorders::pen(cell.format, 4).style(), Qt::DashLine);
    QCOMPARE(CellBorders::pen(cell.format, 1).widthF(), 2.0);
    QTextDocument document;
    restored.populate(document);
    QImage device(16, 16, QImage::Format_ARGB32_Premultiplied);
    DocumentLayout layout(document, device);
    layout.setSections(restored.sections());
    layout.setTables(restored.tables());
    const auto &page = layout.pages().first();
    QCOMPARE(page.tableDiagonals.size(), 1);
    const auto line = page.tableDiagonals.first().line;
    QVERIFY(line.dx() > 20 && line.dy() > 4);
    QVERIFY(page.body.contains(line.center()));
}

void WordRegressionTests::opensLatestRequestedDocument()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    DocxFile file;
    QTextDocument document;
    file.populate(document);
    QTextCursor cursor(&document);
    const auto first = folder.filePath(u"first.docx"_s);
    const auto second = folder.filePath(u"second.docx"_s);
    QString error;
    cursor.insertText(u"Earlier document"_s);
    QVERIFY2(file.save(first, document, error), qPrintable(error));
    cursor.select(QTextCursor::Document);
    cursor.insertText(u"Latest document"_s);
    QVERIFY2(file.save(second, document, error), qPrintable(error));

    MainWindow window;
    auto *editor = window.findChild<PagedEditor *>();
    QVERIFY(editor);
    window.openPath(first);
    window.openPath(second);
    QTRY_COMPARE(editor->document().toPlainText(), u"Latest document"_s);
    QCOMPARE(window.windowFilePath(), second);
}

void WordRegressionTests::insertsAndEditsVectorShapes()
{
    MainWindow window;
    window.resize(1050, 730);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    tabs->setCurrentIndex(1);
    QToolButton *shapes = nullptr;
    for (auto *button : window.findChildren<QToolButton *>()) {
        if (button->accessibleName() == u"形状")
            shapes = button;
    }
    QVERIFY(shapes && shapes->isVisible() && shapes->menu());
    const auto entries = shapes->menu()->actions();
    const auto ellipse = std::ranges::find_if(entries, [](auto *action) { return action->text() == u"椭圆"; });
    QVERIFY(ellipse != entries.end());
    QTest::mouseClick(shapes, Qt::LeftButton);
    QTRY_VERIFY(shapes->menu()->isVisible());
    shapes->menu()->setActiveAction(*ellipse);
    QTest::keyClick(shapes->menu(), Qt::Key_Return);
    QTRY_VERIFY(!shapes->menu()->isVisible());
    QVERIFY(editor->selectedShape());
    QCOMPARE(editor->selectedShape()->preset, ShapePreset::Ellipse);
    QCOMPARE(tabs->tabText(tabs->currentIndex()), u"形状工具"_s);

    const QColor fill(u"#e03669"_s);
    editor->setShapeColor(false, fill);
    const auto rendered = editor->viewport()->grab().toImage();
    int fillPixels = 0;
    for (int y = 0; y < rendered.height(); ++y) {
        for (int x = 0; x < rendered.width(); ++x)
            fillPixels += rendered.pixelColor(x, y) == fill;
    }
    QVERIFY(fillPixels > 300);

    editor->insertShape(ShapePreset::Line, u"直线"_s);
    QCOMPARE(editor->selectedShape()->preset, ShapePreset::Line);
    QCOMPARE(editor->document().toRawText().count(QChar::ObjectReplacementCharacter), 2);
    editor->undo();
    QCOMPARE(editor->document().toRawText().count(QChar::ObjectReplacementCharacter), 1);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DocxFile file;
    QString error;
    const auto first = directory.filePath(u"shape.docx"_s);
    QVERIFY2(file.save(first, editor->document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(first, parts, error), qPrintable(error));
    const auto document = parts.value(u"word/document.xml"_s);
    QVERIFY(document.contains("wps:wsp") && document.contains("prst=\"ellipse\""));
    QDomDocument namespaced;
    QVERIFY(bool(namespaced.setContent(document, QDomDocument::ParseOption::UseNamespaceProcessing)));
    for (const auto &name : parts.keys())
        QVERIFY(!name.startsWith(u"word/media/"));

    DocxFile reopened;
    QVERIFY2(reopened.open(first, error), qPrintable(error));
    editor->load(reopened);
    editor->selectAll();
    QVERIFY(editor->selectedShape());
    QCOMPARE(editor->selectedShape()->fill, fill);
    editor->setShapeColor(false, {});
    editor->setShapeOutlineWidth(4);
    editor->transformPicture(PictureTransform::RotateRight);
    editor->setPictureWrapping(PictureWrap::Tight);
    const auto second = directory.filePath(u"edited-shape.docx"_s);
    QVERIFY2(reopened.save(second, editor->document(), error), qPrintable(error));
    DocxFile edited;
    QVERIFY2(edited.open(second, error), qPrintable(error));
    const auto run = std::get<Paragraph>(edited.model().body.blocks.first()).runs.first();
    QVERIFY(run.picture && run.picture->shape && run.picture->anchor);
    QVERIFY(!run.picture->shape->fill.isValid());
    QCOMPARE(run.picture->shape->preset, ShapePreset::Ellipse);
    QCOMPARE(run.picture->shape->outlineWidth, 4.0);
    QCOMPARE(run.picture->rotation, 90.0);
    QCOMPARE(run.picture->anchor->wrap, PictureWrap::Tight);
    QVERIFY(run.picture->anchor->polygon.size() > 4);
}

void WordRegressionTests::inlinePicturesRoundTrip()
{
    MainWindow window;
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    tabs->setCurrentIndex(1);
    QAction *pictureAction = nullptr;
    for (auto *menu : window.menuBar()->actions()) {
        if (menu->text() != u"插入" || !menu->menu())
            continue;
        for (auto *action : menu->menu()->actions()) {
            if (action->text() == u"图片")
                pictureAction = action;
        }
    }
    QVERIFY(pictureAction && pictureAction->isEnabled());
    const auto buttons = window.findChildren<QToolButton *>();
    QVERIFY(std::ranges::any_of(buttons, [&](const QToolButton *button) {
        return button->defaultAction() == pictureAction && button->isEnabled();
    }));

    DocxFile file;
    editor->load(file);
    QTest::keyClicks(editor, "Before");
    QImage image(2000, 600, QImage::Format_ARGB32);
    image.fill(QColor(230, 27, 140, 128));
    editor->insertPicture(image, u"示例.png"_s);
    const auto marker = QString(QChar::ObjectReplacementCharacter);
    QCOMPARE(editor->document().toRawText(), u"Before"_s + marker);
    editor->undo();
    QCOMPARE(editor->document().toRawText(), u"Before"_s);
    editor->redo();
    QTest::keyClicks(editor, "After");
    QCOMPARE(editor->document().toRawText(), u"Before"_s + marker + u"After"_s);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"picture.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));

    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    const auto originalImage = parts.value(u"word/media/humpk-picture-1.png"_s);
    QVERIFY(!originalImage.isEmpty());
    QVERIFY(parts.value(u"word/_rels/document.xml.rels"_s).contains("media/humpk-picture-1.png"));
    QVERIFY(parts.value(u"[Content_Types].xml"_s).contains("image/png"));

    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    const auto &paragraph = std::get<Paragraph>(reopened.model().body.blocks.first());
    QCOMPARE(paragraph.runs.size(), 3);
    const auto picture = paragraph.runs.at(1).picture;
    QVERIFY(picture);
    QCOMPARE(picture->name, u"示例.png"_s);
    QCOMPARE(picture->image.pixelColor(0, 0), image.pixelColor(0, 0));
    QCOMPARE(picture->image.size(), image.size());
    const auto &section = reopened.sections().first();
    QVERIFY(picture->size.width() <= section.paper.width() - section.margins.left() - section.margins.right() + 0.001);
    QVERIFY(qAbs(picture->size.height() / picture->size.width() - 0.3) < 0.001);

    editor->load(reopened);
    QTest::keyClicks(editor, "Edit ");
    const auto editedPath = directory.filePath(u"edited.docx"_s);
    QVERIFY2(reopened.save(editedPath, editor->document(), error), qPrintable(error));
    ZipPackage editedParts;
    QVERIFY2(readZip(editedPath, editedParts, error), qPrintable(error));
    QCOMPARE(editedParts.value(u"word/media/humpk-picture-1.png"_s), originalImage);
    QCOMPARE(editedParts.value(u"word/_rels/document.xml.rels"_s), parts.value(u"word/_rels/document.xml.rels"_s));
    for (int i = 0; i < 6; ++i)
        QTest::keyClick(editor, Qt::Key_Right);
    QTest::keyClick(editor, Qt::Key_Delete);
    QCOMPARE(editor->document().toRawText(), u"Edit BeforeAfter"_s);
    editor->undo();
    QCOMPARE(editor->document().toRawText(), u"Edit Before"_s + marker + u"After"_s);
}

void WordRegressionTests::changesPictureGeometryAndReopens_data()
{
    QTest::addColumn<bool>("hasRenderedPageBreak");
    QTest::newRow("picture") << false;
    QTest::newRow("picture-with-rendered-page-break") << true;
}

void WordRegressionTests::changesPictureGeometryAndReopens()
{
    QFETCH(bool, hasRenderedPageBreak);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QImage image(80, 48, QImage::Format_RGB32);
    const QColor blue(44, 96, 210);
    const QColor orange(240, 121, 44);
    image.fill(blue);
    {
        QPainter paint(&image);
        paint.fillRect(0, 0, 40, 48, orange);
    }
    editor.insertPicture(image, u"变换.png"_s);
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    const auto originalPath = directory.filePath(u"before.docx"_s);
    QVERIFY2(file.save(originalPath, editor.document(), error), qPrintable(error));
    const auto mainPart = u"word/document.xml"_s;
    if (hasRenderedPageBreak) {
        ZipPackage parts;
        QVERIFY2(readZip(originalPath, parts, error), qPrintable(error));
        auto &body = parts[mainPart];
        QCOMPARE(body.count("<w:drawing"), 1);
        body.replace("<w:drawing", "<w:lastRenderedPageBreak/><w:drawing");
        QVERIFY2(writeZip(originalPath, parts, error), qPrintable(error));
    }

    DocxFile original;
    QVERIFY2(original.open(originalPath, error), qPrintable(error));
    editor.load(original);
    QTest::keyClick(&editor, Qt::Key_Right, Qt::ShiftModifier);
    QVERIFY(editor.canTransformPicture());
    editor.setPictureSize(QSizeF(120, 58), false);
    editor.transformPicture(PictureTransform::RotateRight);
    editor.transformPicture(PictureTransform::FlipHorizontal);
    const auto current = [&] { return DocumentAdapter::captureParagraph(editor.document().firstBlock()).runs.first().picture; };
    QVERIFY(current()->flipHorizontal);
    QCOMPARE(current()->rotation, 90.0);
    QCOMPARE(current()->size, QSizeF(120, 58));
    QVERIFY(!current()->lockAspect);
    editor.undo();
    QVERIFY(!current()->flipHorizontal);
    editor.redo();
    QVERIFY(current()->flipHorizontal);

    QImage device(1, 1, QImage::Format_RGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(original.sections());
    const auto location = layout.locateInlinePicture(0);
    QVERIFY(!location.rect.isEmpty());
    const auto box = PictureGeometry::bounds(location.rect, 90);
    QVERIFY(qAbs(box.width() - 58) < 0.01);
    QVERIFY(qAbs(box.height() - 120) < 0.01);
    QImage canvas(layout.pages().first().paper.toSize(), QImage::Format_RGB32);
    canvas.fill(Qt::white);
    {
        QPainter paint(&canvas);
        layout.drawPage(paint, location.page, QPalette());
    }
    QCOMPARE(canvas.pixelColor(QPointF(box.center().x(), box.top() + 15).toPoint()), blue);
    QCOMPARE(canvas.pixelColor(QPointF(box.center().x(), box.bottom() - 15).toPoint()), orange);

    const auto changedPath = directory.filePath(u"after.docx"_s);
    QVERIFY2(original.save(changedPath, editor.document(), error), qPrintable(error));
    ZipPackage before, after;
    QVERIFY2(readZip(originalPath, before, error), qPrintable(error));
    QVERIFY2(readZip(changedPath, after, error), qPrintable(error));
    const auto body = after.take(mainPart);
    QVERIFY(body.contains("rot=\"5400000\""));
    QVERIFY(body.contains("flipH=\"1\""));
    QCOMPARE(body.count("<w:lastRenderedPageBreak"), int(hasRenderedPageBreak));
    before.remove(mainPart);
    QCOMPARE(after, before);

    DocxFile reopened;
    QVERIFY2(reopened.open(changedPath, error), qPrintable(error));
    const auto restored = std::get<Paragraph>(reopened.model().body.blocks.first()).runs.first().picture;
    QVERIFY(restored);
    QCOMPARE(restored->rotation, 90.0);
    QCOMPARE(restored->size, QSizeF(120, 58));
    QVERIFY(restored->flipHorizontal);
    QVERIFY(!restored->lockAspect);
    editor.load(reopened);
    QTest::keyClick(&editor, Qt::Key_Right, Qt::ShiftModifier);
    editor.transformPicture(PictureTransform::Reset);
    QCOMPARE(current()->rotation, 0.0);
    QVERIFY(!current()->flipHorizontal);
}

void WordRegressionTests::dragsInlinePictureControls()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(1040, 820);
    editor.show();
    QImage image(95, 57, QImage::Format_RGB32);
    image.fill(QColor(220, 40, 160));
    editor.insertPicture(image, u"控点.png"_s);

    QImage device(1, 1, QImage::Format_RGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const qreal scale = editor.zoom() * editor.logicalDpiX() / 9600.0;
    const auto onScreen = [&]() {
        const auto location = layout.locateInlinePicture(0);
        const auto paper = layout.pages().at(location.page).paper;
        const QPointF origin(qMax(24.0, (editor.viewport()->width() - paper.width() * scale) / 2)
                                 - editor.horizontalScrollBar()->value(), 24 - editor.verticalScrollBar()->value());
        return QRectF(origin + location.rect.topLeft() * scale, location.rect.size() * scale);
    };
    auto rect = onScreen();
    QVERIFY(!rect.isEmpty());
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, rect.center().toPoint());
    QCOMPARE(editor.selectedText(), QString(QChar::ObjectReplacementCharacter));
    QVERIFY(editor.viewport()->hasMouseTracking());
    const auto expectCursor = [&](QPointF point, Qt::CursorShape shape) {
        auto *viewport = editor.viewport();
        const QPoint pos = point.toPoint();
        QMouseEvent move(QEvent::MouseMove, pos, viewport->mapToGlobal(pos), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &move);
        QCOMPARE(viewport->cursor().shape(), shape);
    };
    expectCursor(rect.topLeft(), Qt::SizeFDiagCursor);
    expectCursor({rect.center().x(), rect.top()}, Qt::SizeVerCursor);
    expectCursor(rect.topRight(), Qt::SizeBDiagCursor);
    expectCursor({rect.right(), rect.center().y()}, Qt::SizeHorCursor);
    expectCursor(rect.bottomRight(), Qt::SizeFDiagCursor);
    expectCursor({rect.center().x(), rect.bottom()}, Qt::SizeVerCursor);
    expectCursor(rect.bottomLeft(), Qt::SizeBDiagCursor);
    expectCursor({rect.left(), rect.center().y()}, Qt::SizeHorCursor);
    expectCursor(rect.center(), Qt::SizeAllCursor);
    expectCursor(rect.bottomRight() + QPointF(20, 20), Qt::IBeamCursor);
    const auto drag = [&](QPoint start, QPoint end, Qt::CursorShape shape) {
        QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier, start);
        const auto pressedShape = editor.viewport()->cursor().shape();
        QTest::mouseMove(editor.viewport(), end);
        const auto draggedShape = editor.viewport()->cursor().shape();
        QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier, end);
        QCOMPARE(pressedShape, shape);
        QCOMPARE(draggedShape, shape);
    };
    drag(rect.bottomRight().toPoint(), rect.bottomRight().toPoint() + QPoint(44, 26), Qt::SizeFDiagCursor);
    const auto current = [&] { return DocumentAdapter::captureParagraph(editor.document().firstBlock()).runs.first().picture; };
    QVERIFY(current()->size.width() > 125);
    QVERIFY(qAbs(current()->size.width() / current()->size.height() - 95.0 / 57) < 0.01);

    rect = onScreen();
    const auto center = rect.center();
    const qreal radius = rect.height() / 2 + 23;
    const QPointF rotationHandle(center.x(), center.y() - radius);
    expectCursor(rotationHandle, Qt::OpenHandCursor);
    drag(rotationHandle.toPoint(), QPointF(center.x() + radius, center.y()).toPoint(), Qt::ClosedHandCursor);
    QVERIFY(qAbs(current()->rotation - 90) < 2);
    rect = onScreen();
    const auto rotated = PictureGeometry::rotationAround(rect.center(), current()->rotation);
    expectCursor(rotated.map(QPointF(rect.center().x(), rect.top())), Qt::SizeHorCursor);
    expectCursor(rotated.map(rect.topLeft()), Qt::SizeBDiagCursor);
    editor.undo();
    QCOMPARE(current()->rotation, 0.0);
}

void WordRegressionTests::movesBodyPictureAcrossPages()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(880, 850);
    editor.setZoom(40);
    editor.show();
    QImage image(120, 70, QImage::Format_RGB32);
    image.fill(Qt::darkMagenta);
    editor.insertPicture(image, u"移动测试.png"_s);
    QTest::keyClicks(&editor, "First page");
    editor.insertPageBreak();
    QTest::keyClicks(&editor, "Second page");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    const auto beforePath = directory.filePath(u"before.docx"_s);
    QVERIFY2(file.save(beforePath, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(beforePath, error), qPrintable(error));
    editor.load(reopened);
    auto &document = editor.document();
    QImage device(1, 1, QImage::Format_RGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(document, device);
    layout.setSections(reopened.sections());
    QCOMPARE(layout.pages().size(), 2);
    const qreal scale = editor.zoom() * editor.logicalDpiX() / 9600.0;
    const auto screen = [&](int index, QPointF local) {
        const auto &page = layout.pages().at(index);
        const QPointF origin(qMax(24.0, (editor.viewport()->width() - page.paper.width() * scale) / 2)
                                 - editor.horizontalScrollBar()->value(),
                             24 + page.top * scale + index * 20 - editor.verticalScrollBar()->value());
        return (origin + local * scale).toPoint();
    };
    const auto drag = [&](QPoint start, QPoint end, bool cancel = false) {
        QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier, start);
        const auto pressed = editor.viewport()->cursor().shape();
        QTest::mouseMove(editor.viewport(), end);
        const auto moving = editor.viewport()->cursor().shape();
        if (cancel)
            QTest::keyClick(&editor, Qt::Key_Escape);
        QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier, end);
        QCOMPARE(pressed, Qt::SizeAllCursor);
        QCOMPARE(moving, Qt::SizeAllCursor);
    };
    const auto inlineRect = layout.locateInlinePicture(0).rect;
    QVERIFY(!inlineRect.isEmpty());
    auto origin = screen(0, inlineRect.center());
    auto destination = screen(0, inlineRect.center() + QPointF(150, 100));
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, origin);
    QVERIFY(layout.pages().first().pictures.isEmpty());
    drag(origin, destination, true);
    QVERIFY(layout.pages().first().pictures.isEmpty());
    QCOMPARE(layout.locateInlinePicture(0).rect, inlineRect);

    drag(origin, destination);
    QCOMPARE(layout.pages().first().pictures.size(), 1);
    const auto first = layout.pages().first().pictures.first();
    QCOMPARE(first.picture->anchor->wrap, PictureWrap::Square);
    QVERIFY(QLineF(first.rect.topLeft(), inlineRect.topLeft() + QPointF(150, 100)).length() < 4);
    editor.undo();
    QCOMPARE(layout.locateInlinePicture(0).rect, inlineRect);
    editor.redo();
    QCOMPARE(layout.pages().first().pictures.size(), 1);

    editor.resize(880, 520);
    origin = screen(0, first.rect.center());
    const QPointF targetCenter(380, 255);
    auto *viewport = editor.viewport();
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, origin);
    QCOMPARE(viewport->cursor().shape(), Qt::SizeAllCursor);
    const QPoint edge(origin.x(), viewport->height() - 4);
    QMouseEvent move(QEvent::MouseMove, edge, viewport->mapToGlobal(edge), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &move);
    QTRY_VERIFY_WITH_TIMEOUT(editor.verticalScrollBar()->value() >= 180, 2000);
    destination = screen(1, targetCenter);
    QVERIFY(viewport->rect().contains(destination));
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, destination);
    QCOMPARE(layout.pages().first().pictures.size(), 0);
    QCOMPARE(layout.pages().at(1).pictures.size(), 1);
    const auto placed = layout.pages().at(1).pictures.first();
    QVERIFY(QLineF(placed.rect.center(), targetCenter).length() < 4);
    QCOMPARE(document.findBlock(placed.position).blockNumber(), 1);
    const auto afterPath = directory.filePath(u"after.docx"_s);
    QVERIFY2(reopened.save(afterPath, document, error), qPrintable(error));
    ZipPackage before, after;
    QVERIFY2(readZip(beforePath, before, error), qPrintable(error));
    QVERIFY2(readZip(afterPath, after, error), qPrintable(error));
    before.remove(u"word/document.xml"_s);
    after.remove(u"word/document.xml"_s);
    QCOMPARE(before, after);
    DocxFile reloaded;
    QVERIFY2(reloaded.open(afterPath, error), qPrintable(error));
    editor.load(reloaded);
    QCOMPARE(layout.pages().at(1).pictures.size(), 1);
    const auto actual = layout.pages().at(1).pictures.first();
    QVERIFY(QLineF(actual.rect.center(), targetCenter).length() < 4);
}

void WordRegressionTests::movesInlinePictureBetweenTableCells()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(980, 770);
    editor.show();
    editor.insertTable(1, 2);
    QImage image(68, 42, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    editor.insertPicture(image);
    auto &document = editor.document();
    const auto *table = qobject_cast<QTextTable *>(document.rootFrame()->childFrames().value(0));
    QVERIFY(table);

    QImage device(1, 1, QImage::Format_RGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(document, device);
    layout.setSections(file.sections());
    const qreal scale = editor.zoom() * editor.logicalDpiX() / 9600.0;
    const QPointF origin(qMax(24.0, (editor.viewport()->width() - layout.pages().first().paper.width() * scale) / 2)
                             - editor.horizontalScrollBar()->value(), 24 - editor.verticalScrollBar()->value());
    const auto first = layout.locateInlinePicture(table->cellAt(0, 0).firstPosition());
    const auto second = layout.locateCursor(table->cellAt(0, 1).firstPosition());
    QVERIFY(!first.rect.isEmpty());
    const auto grab = (origin + first.rect.center() * scale).toPoint();
    const auto release = (origin + (second.rect.center() + QPointF(20, 0)) * scale).toPoint();
    QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier, grab);
    QTest::mouseMove(editor.viewport(), release);
    QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier, release);
    QVERIFY(table->cellAt(0, 0).firstCursorPosition().block().text().isEmpty());
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), QString(QChar::ObjectReplacementCharacter));
    QVERIFY(layout.pages().first().pictures.isEmpty());
    editor.undo();
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().text(), QString(QChar::ObjectReplacementCharacter));
    QVERIFY(table->cellAt(0, 1).firstCursorPosition().block().text().isEmpty());
}

void WordRegressionTests::resizesPictureThroughRibbon()
{
    MainWindow window;
    window.resize(1100, 790);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    const int tools = tabs->count() - 1;
    QCOMPARE(tabs->tabText(tools), u"图片工具"_s);
    QVERIFY(!tabs->isTabVisible(tools));

    QImage picture(80, 40, QImage::Format_RGB32);
    picture.fill(Qt::blue);
    editor->insertPicture(picture);
    QTest::keyClick(editor, Qt::Key_Left, Qt::ShiftModifier);
    QVERIFY(tabs->isTabVisible(tools));
    QCOMPARE(tabs->currentIndex(), tools);
    QToolButton *size = nullptr;
    for (auto *button : window.findChildren<QToolButton *>()) {
        if (button->accessibleName() == u"图片大小")
            size = button;
    }
    QVERIFY(size && size->isVisible());
    QTimer::singleShot(0, editor, [editor] {
        auto *dialog = editor->findChild<QDialog *>();
        if (!dialog)
            return;
        const auto fields = dialog->findChildren<QDoubleSpinBox *>();
        if (fields.size() == 2)
            fields.first()->setValue(38.1);
        dialog->accept();
    });
    QTest::mouseClick(size, Qt::LeftButton);
    const auto result = DocumentAdapter::captureParagraph(editor->document().firstBlock()).runs.first().picture;
    QVERIFY(result);
    QVERIFY(qAbs(result->size.width() - 144) < 0.01);
    QVERIFY(qAbs(result->size.height() - 72) < 0.02);
    QTest::keyClick(editor, Qt::Key_Right);
    QVERIFY(!tabs->isTabVisible(tools));
}

void WordRegressionTests::paintsPictureWithinTableCell()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.insertTable(2, 4);
    const auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    const auto position = table->cellAt(0, 0).firstPosition();
    const QColor ink(226, 15, 135);
    QImage image(1500, 450, QImage::Format_RGB32);
    image.fill(ink);
    editor.insertPicture(image);
    QCOMPARE(editor.document().characterAt(position), QChar(QChar::ObjectReplacementCharacter));

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto page = layout.locateCursor(position).page;
    const auto paper = layout.pages().at(page);
    QImage canvas(paper.paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::white);
    {
        QPainter painter(&canvas);
        layout.drawPage(painter, page, QPalette());
    }
    QRect bounds;
    for (int y = 0; y < canvas.height(); ++y) {
        for (int x = 0; x < canvas.width(); ++x) {
            if (canvas.pixelColor(x, y) == ink)
                bounds |= QRect(x, y, 1, 1);
        }
    }
    QVERIFY(bounds.width() > 100);
    QVERIFY(bounds.left() >= qFloor(paper.body.left()));
    QVERIFY(bounds.right() < qCeil(layout.locateCursor(table->cellAt(0, 1).firstPosition()).rect.left()));
    QVERIFY(paper.body.contains(QRectF(bounds)));

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"cell-picture.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    const auto *restored = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(restored);
    const auto cellStart = restored->cellAt(0, 0).firstPosition();
    QCOMPARE(editor.document().characterAt(cellStart), QChar(QChar::ObjectReplacementCharacter));

    auto shape = std::make_shared<Picture>(*DocumentAdapter::captureParagraph(
        editor.document().findBlock(cellStart)).runs.first().picture);
    shape->anchor = PictureAnchor{};
    shape->anchor->wrap = PictureWrap::TopAndBottom;
    auto edit = restored->cellAt(0, 0).firstCursorPosition();
    edit.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor);
    const auto format = edit.charFormat();
    PictureObject::insert(edit, shape, format);
    edit.insertText(u"Cell text"_s, QTextCharFormat{});
    const auto &anchored = layout.pages().first().pictures;
    QCOMPARE(anchored.size(), 1);
    QVERIFY(!anchored.first().clip.isNull());
    QVERIFY(layout.locateCursor(cellStart + 2).rect.top() >= anchored.first().rect.bottom() - 1);
}

void WordRegressionTests::anchoredPictureReflowsAndRoundTrips()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QImage raster(110, 105, QImage::Format_RGB32);
    raster.fill(QColor(236, 35, 120));
    PictureAnchor anchor;
    anchor.horizontal = {AnchorReference::Margin, AnchorAlignment::Center};
    anchor.vertical = {AnchorReference::Paragraph, AnchorAlignment::Offset, 0};
    anchor.distance = QMarginsF(9, 0, 9, 0);
    const auto picture = std::make_shared<const Picture>(Picture{raster, QSizeF(raster.size()), u"锚点"_s, {}, anchor});
    auto &document = editor.document();
    QTextCursor cursor(&document);
    PictureObject::insert(cursor, picture, {});
    const auto content = u"Alpha beta gamma delta epsilon zeta eta theta iota kappa "_s.repeated(18);
    cursor.insertText(content, QTextCharFormat{});

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(document, device);
    layout.setSections(file.sections());
    const auto page = layout.pages().first();
    QCOMPARE(page.pictures.size(), 1);
    const auto rect = page.pictures.first().rect;
    QCOMPARE(rect.size(), QSizeF(raster.size()));
    QCOMPARE(rect.center().x(), page.body.center().x());
    QVERIFY(qAbs(rect.top() - page.body.top()) < 1);
    QImage canvas(page.paper.toSize(), QImage::Format_RGB32);
    canvas.fill(Qt::white);
    {
        QPainter painter(&canvas);
        layout.drawPage(painter, 0, QPalette());
    }
    QCOMPARE(canvas.pixelColor(rect.center().toPoint()), raster.pixelColor(0, 0));
    int left = 0;
    int right = 0;
    int inGap = 0;
    for (int y = qCeil(rect.top() + 1); y < qFloor(rect.bottom() - 1); ++y) {
        for (int x = qCeil(page.body.left()); x < qFloor(page.body.right()); ++x) {
            const auto pixel = canvas.pixelColor(x, y);
            if (pixel.red() > 180 || pixel.green() > 180 || pixel.blue() > 180)
                continue;
            if (x < rect.left() - 7)
                ++left;
            else if (x > rect.right() + 7)
                ++right;
            else
                ++inGap;
        }
    }
    QVERIFY(left > 150);
    QVERIFY(right > 150);
    QCOMPARE(inGap, 0);
    QCOMPARE(document.toRawText(), QString(QChar::ObjectReplacementCharacter) + content);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"anchor.docx"_s);
    const auto changedPath = directory.filePath(u"changed.docx"_s);
    QString error;
    QVERIFY2(file.save(path, document, error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    QTest::keyClick(&editor, Qt::Key_Right, Qt::ShiftModifier);
    editor.setPictureWrapping(PictureWrap::TopAndBottom);
    QVERIFY2(reopened.save(changedPath, editor.document(), error), qPrintable(error));
    ZipPackage original, changed;
    QVERIFY2(readZip(path, original, error), qPrintable(error));
    QVERIFY2(readZip(changedPath, changed, error), qPrintable(error));
    QVERIFY(changed.value(u"word/document.xml"_s).contains("wrapTopAndBottom"));
    original.remove(u"word/document.xml"_s);
    changed.remove(u"word/document.xml"_s);
    QCOMPARE(original, changed);

    DocxFile changedFile;
    QVERIFY2(changedFile.open(changedPath, error), qPrintable(error));
    const auto &restored = std::get<Paragraph>(changedFile.model().body.blocks.first()).runs.first().picture;
    QVERIFY(restored && restored->anchor);
    QCOMPARE(restored->anchor->wrap, PictureWrap::TopAndBottom);
    QCOMPARE(restored->anchor->horizontal.alignment, AnchorAlignment::Center);
    editor.load(changedFile);
    auto &firstPage = layout.pages().first();
    QVERIFY(!firstPage.pictures.isEmpty());
    const auto bottom = firstPage.pictures.first().rect.bottom();
    QVERIFY2(layout.locateCursor(2).rect.top() >= bottom - 1,
             qPrintable(u"文字 y=%1，图片底部 y=%2"_s.arg(layout.locateCursor(2).rect.top()).arg(bottom)));
    editor.resize(980, 760);
    editor.show();
    const auto &placed = firstPage.pictures.first();
    const qreal scale = editor.zoom() * editor.logicalDpiX() / 9600.0;
    const QPointF origin(qMax(24.0, (editor.viewport()->width() - firstPage.paper.width() * scale) / 2), 24);
    const auto grab = (origin + placed.rect.center() * scale).toPoint();
    const QPoint delta(55, 36);
    QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier, grab);
    QTest::mouseMove(editor.viewport(), grab + delta);
    QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier, grab + delta);
    const auto moved = DocumentAdapter::captureParagraph(document.firstBlock()).runs.first().picture;
    QVERIFY(moved && moved->anchor);
    QCOMPARE(moved->anchor->horizontal.reference, AnchorReference::Page);
    QVERIFY(qAbs(moved->anchor->horizontal.offset - (rect.left() + delta.x() / scale)) < 1);
    editor.undo();
    const auto undone = DocumentAdapter::captureParagraph(document.firstBlock()).runs.first().picture;
    QCOMPARE(undone->anchor->horizontal.alignment, AnchorAlignment::Center);
}

void WordRegressionTests::placesHeaderAnchorBehindBody()
{
    DocxFile file;
    QTextDocument document;
    file.populate(document);
    QTextCursor cursor(&document);
    QTextCharFormat large;
    large.setFontPointSize(36);
    large.setForeground(Qt::black);
    cursor.insertText(u"TEST"_s, large);

    auto section = file.sections().first();
    auto header = std::make_shared<Story>();
    header->kind = StoryKind::Header;
    QImage blue(225, 70, QImage::Format_RGB32);
    blue.fill(QColor(38, 140, 248));
    PictureAnchor anchor;
    anchor.simplePosition = QPointF(section.margins.left(), section.margins.top());
    anchor.wrap = PictureWrap::None;
    anchor.behind = true;
    Paragraph paragraph;
    Run run;
    run.picture = std::make_shared<const Picture>(Picture{blue, QSizeF(blue.size()), {}, {}, anchor});
    paragraph.runs.append(run);
    header->blocks.append(paragraph);
    section.headers[0] = header;

    QImage canvas(section.paper.toSize(), QImage::Format_RGB32);
    canvas.setDotsPerMeterX(3780);
    canvas.setDotsPerMeterY(3780);
    canvas.fill(Qt::white);
    DocumentLayout layout(document, canvas);
    layout.setSections({section});
    {
        QPainter painter(&canvas);
        layout.drawPage(painter, 0, QPalette());
    }
    QCOMPARE(canvas.pixelColor(300, 100), blue.pixelColor(0, 0));
    int black = 0;
    for (int y = 96; y < 166; ++y) {
        for (int x = 96; x < 320; ++x)
            black += canvas.pixelColor(x, y) == QColor(Qt::black);
    }
    QVERIFY(black > 50);
}

void WordRegressionTests::wrapsTightAndThroughContours()
{
    PictureAnchor anchor;
    anchor.wrap = PictureWrap::Tight;
    anchor.polygon = QPolygonF{{{0, 0}, {21600, 0}, {21600, 21600}, {14400, 21600},
                               {14400, 7200}, {7200, 7200}, {7200, 21600}, {0, 21600}}};
    auto shape = std::make_shared<const Picture>(Picture{{}, QSizeF(120, 120), {}, {}, anchor});
    const QRectF band(0, 90, 240, 20);
    const QRectF rect(60, 0, 120, 120);
    const auto tight = AnchorLayout::clearSpans(band, 0, {{shape, rect, 0, 0}});
    QCOMPARE(tight.size(), 2);

    anchor.wrap = PictureWrap::Through;
    shape = std::make_shared<const Picture>(Picture{{}, QSizeF(120, 120), {}, {}, anchor});
    const auto through = AnchorLayout::clearSpans(band, 0, {{shape, rect, 0, 0}});
    QCOMPARE(through.size(), 3);
    QCOMPARE(through.at(1), QRectF(100, 90, 40, 20));
}

void WordRegressionTests::editsAnchorReferencesInPositionDialog()
{
    QWidget parent;
    PictureAnchor expected;
    expected.distance = QMarginsF(2.1251, 3.47, 3.29, 0);
    QTimer::singleShot(0, &parent, [&] {
        auto *dialog = parent.findChild<QDialog *>();
        QVERIFY(dialog);
        const auto options = dialog->findChildren<QComboBox *>();
        QCOMPARE(options.size(), 5);
        options.at(0)->setCurrentIndex(options.at(0)->findData(int(AnchorReference::Margin)));
        options.at(1)->setCurrentIndex(options.at(1)->findData(int(AnchorAlignment::End)));
        options.at(4)->setCurrentIndex(options.at(4)->findData(int(WrapSide::Left)));
        dialog->accept();
    });
    const auto actual = editPicturePosition(&parent, expected);
    QVERIFY(actual);
    QCOMPARE(actual->horizontal.reference, AnchorReference::Margin);
    QCOMPARE(actual->horizontal.alignment, AnchorAlignment::End);
    QCOMPARE(actual->side, WrapSide::Left);
    QCOMPARE(actual->vertical, expected.vertical);
    QCOMPARE(actual->distance, expected.distance);
}

void WordRegressionTests::opensReadableFontMenus()
{
    MainWindow window;
    window.resize(760, 580);
    window.show();
    const auto screenArea = window.screen()->availableGeometry();
    window.move(screenArea.right() - window.width(), screenArea.top() + 24);
    auto *editor = window.findChild<PagedEditor *>();
    auto *fonts = ribbonCombo(window, u"字体");
    auto *sizes = ribbonCombo(window, u"字号");
    QVERIFY(editor && fonts && sizes);
    QTest::keyClicks(editor, "Format me");
    editor->selectAll();
    const auto metrics = fonts->view()->fontMetrics();
    int longest = 0;
    for (int row = 1; row < fonts->count(); ++row) {
        if (metrics.horizontalAdvance(fonts->itemText(row)) > metrics.horizontalAdvance(fonts->itemText(longest)))
            longest = row;
    }

    fonts->showPopup();
    QTRY_VERIFY(fonts->view()->isVisible());
    auto *fontPopup = fonts->view()->window();
    QVERIFY(fontPopup != &window);
    QVERIFY(screenArea.contains(fontPopup->geometry()));
    QVERIFY(fontPopup->width() > fonts->width());
    QVERIFY(fonts->view()->viewport()->width() >= metrics.horizontalAdvance(fonts->itemText(longest)) + 75);
    const auto fontItem = fonts->model()->index(longest, fonts->modelColumn());
    fonts->view()->scrollTo(fontItem, QAbstractItemView::PositionAtCenter);
    fonts->view()->setCurrentIndex(fontItem);
    QVERIFY(fonts->view()->viewport()->rect().contains(fonts->view()->visualRect(fontItem)));
    const auto family = fonts->itemData(longest).toString();
    QTest::keyClick(fonts->view(), Qt::Key_Return);
    QTRY_VERIFY(!fonts->view()->isVisible());
    QCOMPARE(fonts->toolTip(), fonts->currentText());
    QTextCursor format(&editor->document());
    format.setPosition(1);
    QCOMPARE(format.charFormat().fontFamilies().toStringList().value(0), family);

    sizes->showPopup();
    QTRY_VERIFY(sizes->view()->isVisible());
    QVERIFY(screenArea.contains(sizes->view()->window()->geometry()));
    QVERIFY(sizes->view()->window()->width() > sizes->width());
    const auto fractional = sizes->model()->index(sizes->findText(u"10.5"_s), sizes->modelColumn());
    QVERIFY(fractional.isValid());
    sizes->view()->scrollTo(fractional, QAbstractItemView::PositionAtCenter);
    sizes->view()->setCurrentIndex(fractional);
    QVERIFY(sizes->view()->viewport()->rect().contains(sizes->view()->visualRect(fractional)));
    QTest::keyClick(sizes->view(), Qt::Key_Return);
    QTRY_VERIFY(!sizes->view()->isVisible());
    QCOMPARE(format.charFormat().fontPointSize(), 10.5);
    QCOMPARE(editor->selectedText(), u"Format me"_s);
    const auto checkSizeLabel = [&](const QString &text) {
        QCOMPARE(sizes->currentText(), text);
        QStyleOptionComboBox option;
        option.initFrom(sizes);
        option.frame = sizes->hasFrame();
        option.currentText = text;
        const QRect field = sizes->style()->subControlRect(QStyle::CC_ComboBox, &option,
                                                           QStyle::SC_ComboBoxEditField, sizes);
        QVERIFY(field.width() >= sizes->fontMetrics().horizontalAdvance(text) + 2);
    };
    checkSizeLabel(u"10.5"_s);
    QTextCharFormat customSize;
    customSize.setFontPointSize(123.456);
    editor->formatText(customSize);
    checkSizeLabel(u"123.456"_s);
    customSize.setFontPointSize(10);
    editor->formatText(customSize);
    checkSizeLabel(u"10"_s);
}

void WordRegressionTests::readsLocalizedFontFamilyNames()
{
    QByteArray header;
    QByteArray storage;
    const auto word = [](QByteArray &buffer, int value) {
        buffer.append(char(value >> 8));
        buffer.append(char(value & 255));
    };
    constexpr int count = 4;
    word(header, 1);
    word(header, count);
    word(header, 6 + 12 * count + 2 + 4);
    const auto name = [&](int platform, int encoding, int language, int id, QStringView text) {
        for (const int field : {platform, encoding, language, id, int(text.size() * 2), int(storage.size())})
            word(header, field);
        for (const auto character : text)
            word(storage, character.unicode());
    };
    name(3, 1, 0x0409, 16, u"Test Family");
    name(3, 1, 0x0404, 16, u"測試字體");
    name(3, 1, 0x0804, 1, u"测试旧名");
    name(0, 4, 0x8000, 16, u"测试字体");
    const QString tag = u"zh-Hans"_s;
    word(header, 1);
    word(header, int(tag.size() * 2));
    word(header, int(storage.size()));
    for (const auto character : tag)
        word(storage, character.unicode());
    const auto table = header + storage;
    QCOMPARE(FontFamilyNames::chineseName(table), u"测试字体"_s);
    QVERIFY(FontFamilyNames::chineseName(QByteArrayView(table).first(18)).isEmpty());
    QCOMPARE(FontFamilyNames::displayName(u"SimSun"_s), u"宋体"_s);
    QCOMPARE(FontFamilyNames::displayName(u"Arial"_s), u"Arial"_s);
}

void WordRegressionTests::showsChineseFontNamesWithoutRenamingDocumentFonts()
{
    MainWindow window;
    window.resize(980, 690);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *fonts = ribbonCombo(window, u"字体");
    QVERIFY(editor && fonts);

    for (int row = 0; row < fonts->count(); ++row)
        QVERIFY(!fonts->itemData(row).toString().startsWith(u'.'));

    QInputMethodEvent input;
    input.setCommitString(u"A中"_s);
    QApplication::sendEvent(editor, &input);
    editor->selectAll();
    QTextCharFormat mixed;
    mixed.setFontFamilies({u"Arial"_s, u"SimSun"_s});
    mixed.setProperty(DocumentBlock::EastAsianFont, u"SimSun"_s);
    mixed.setProperty(DocumentBlock::LatinFont, u"Arial"_s);
    editor->formatText(mixed);
    QCOMPARE(fonts->currentText(), u"宋体"_s);
    QCOMPARE(fonts->currentData().toString(), u"SimSun"_s);

    QTextCursor cursor(&editor->document());
    cursor.setPosition(1);
    QCOMPARE(cursor.charFormat().fontFamilies().toStringList().first(), u"Arial"_s);
    QTest::keyClick(editor, Qt::Key_Left);
    QTest::keyClick(editor, Qt::Key_Right);
    QCOMPARE(fonts->currentText(), u"Arial"_s);
    editor->selectAll();

    fonts->showPopup();
    QTRY_VERIFY(fonts->view()->isVisible());
    const auto index = fonts->model()->index(fonts->findData(u"SimSun"_s), fonts->modelColumn());
    QVERIFY(index.isValid());
    QCOMPARE(index.data().toString(), u"宋体"_s);
    fonts->view()->setCurrentIndex(index);
    QTest::keyClick(fonts->view(), Qt::Key_Return);
    QTRY_VERIFY(!fonts->view()->isVisible());
    QCOMPARE(cursor.charFormat().fontFamilies().toStringList().first(), u"SimSun"_s);
    QCOMPARE(fonts->currentText(), u"宋体"_s);
    QCOMPARE(editor->selectedText(), u"A中"_s);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DocxFile file;
    QString error;
    const auto path = directory.filePath(u"localized-font.docx"_s);
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    const auto xml = parts.value(u"word/document.xml"_s);
    QVERIFY(xml.contains("w:ascii=\"SimSun\""));
    QVERIFY(xml.contains("w:eastAsia=\"SimSun\""));
}

void WordRegressionTests::scrollsRibbonWithoutBottomBar()
{
    MainWindow window;
    window.resize(760, 620);
    window.show();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    auto *pages = window.findChild<QStackedWidget *>(u"ribbonPages"_s);
    QVERIFY(tabs && pages);
    auto *home = qobject_cast<QScrollArea *>(pages->currentWidget());
    QVERIFY(home);
    auto *bar = home->horizontalScrollBar();
    auto *left = home->findChild<QToolButton *>(u"ribbonScrollLeft"_s);
    auto *right = home->findChild<QToolButton *>(u"ribbonScrollRight"_s);
    QVERIFY(left && right);
    QTRY_VERIFY(bar->maximum() > 0);
    QVERIFY(!bar->isVisible());
    QCOMPARE(home->viewport()->height(), home->contentsRect().height());
    QTRY_VERIFY(right->isVisible());
    QVERIFY(!left->isVisible());

    const auto center = home->viewport()->rect().center();
    QWheelEvent trackpad(center, home->viewport()->mapToGlobal(center), {-52, 0}, {},
                         Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, false);
    QApplication::sendEvent(home->viewport(), &trackpad);
    QCOMPARE(bar->value(), qMin(52, bar->maximum()));
    QTRY_VERIFY(left->isVisible());

    bar->setValue(0);
    QTest::mouseClick(right, Qt::LeftButton);
    QVERIFY(bar->value() > 0);
    bar->setValue(bar->maximum());
    QVERIFY(!right->isVisible());
    QToolButton *find = nullptr;
    for (auto *button : home->findChildren<QToolButton *>()) {
        if (button->defaultAction() && button->defaultAction()->iconText() == u"查找")
            find = button;
    }
    QVERIFY(find);
    QVERIFY(home->viewport()->rect().contains(QRect(find->mapTo(home->viewport(), QPoint()), find->size())));
    QTest::mouseClick(left, Qt::LeftButton);
    QVERIFY(bar->value() < bar->maximum());

    tabs->setCurrentIndex(4);
    auto *view = qobject_cast<QScrollArea *>(pages->currentWidget());
    QVERIFY(view);
    QTRY_COMPARE(view->horizontalScrollBar()->maximum(), 0);
    auto *viewLeft = view->findChild<QToolButton *>(u"ribbonScrollLeft"_s);
    auto *viewRight = view->findChild<QToolButton *>(u"ribbonScrollRight"_s);
    QVERIFY(viewLeft && viewRight && !viewLeft->isVisible() && !viewRight->isVisible());
}

void WordRegressionTests::tableLayoutFollowsSelectionAndSavesProperties()
{
    DocxFile file;
    MainWindow window;
    window.resize(1320, 840);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    editor->load(file);
    int tableTab = -1;
    for (int i = 0; i < tabs->count(); ++i)
        if (tabs->tabText(i) == u"表格布局")
            tableTab = i;
    QVERIFY(tableTab > 0);
    QVERIFY(!tabs->isTabVisible(tableTab));

    QTest::keyClicks(editor, "Body");
    QTest::keyClick(editor, Qt::Key_Return);
    editor->insertTable(3, 3);
    QCOMPARE(tabs->currentIndex(), tableTab);
    QVERIFY(tabs->isTabVisible(tableTab));
    auto *table = qobject_cast<QTextTable *>(editor->document().rootFrame()->childFrames().first());
    QVERIFY(table);
    for (int row = 0; row < 3; ++row)
        for (int column = 0; column < 3; ++column)
            table->cellAt(row, column).firstCursorPosition().insertText(u"R%1C%2"_s.arg(row).arg(column));

    const auto button = [&](QStringView name) -> QToolButton * {
        for (auto *child : window.findChildren<QToolButton *>())
            if (child->isVisible() && child->accessibleName() == name)
                return child;
        return nullptr;
    };
    const auto apply = [&](QStringView menu, QStringView item) {
        auto *tool = button(menu);
        QVERIFY(tool && tool->isEnabled() && tool->menu());
        for (auto *action : tool->menu()->actions()) {
            if (action->text() == item) {
                QVERIFY(action->isEnabled());
                action->trigger();
                return;
            }
        }
        QFAIL("Table layout menu item missing");
    };
    QVERIFY(editor->findText(u"R0C1"_s));
    apply(u"选择", u"选择列");
    QCOMPARE(editor->selectedText(), u"R0C1\nR1C1\nR2C1"_s);
    auto *align = button(u"底端 · 右对齐");
    QVERIFY(align && align->isEnabled());
    align->click();
    QVERIFY(align->isChecked());
    QCOMPARE(table->cellAt(1, 1).format().verticalAlignment(), QTextCharFormat::AlignBottom);
    QVERIFY(table->cellAt(1, 1).firstCursorPosition().blockFormat().alignment().testFlag(Qt::AlignRight));
    QVERIFY(table->cellAt(1, 0).firstCursorPosition().blockFormat().alignment().testFlag(Qt::AlignLeft));

    QDoubleSpinBox *width = nullptr;
    QDoubleSpinBox *height = nullptr;
    for (auto *field : window.findChildren<QDoubleSpinBox *>()) {
        if (field->accessibleName() == u"列宽")
            width = field;
        else if (field->accessibleName() == u"行高")
            height = field;
    }
    QVERIFY(width && height);
    width->setValue(3.7);
    const auto narrowed = editor->tableLayoutState().columnWidth;
    QVERIFY(narrowed && qAbs(*narrowed - 3.7 * 96 / 2.54) < 3);
    editor->undo();
    const auto restoredWidth = editor->tableLayoutState().columnWidth;
    QVERIFY(restoredWidth && *restoredWidth > *narrowed);
    editor->redo();

    QVERIFY(editor->findText(u"R0C0"_s));
    apply(u"选择", u"选择行");
    QCOMPARE(editor->selectedText(), u"R0C0\tR0C1\tR0C2"_s);
    auto *repeat = button(u"重复标题行");
    QVERIFY(repeat && repeat->isEnabled());
    repeat->click();
    QCOMPARE(table->format().headerRowCount(), 1);
    QVERIFY(repeat->isChecked());

    height->setValue(1.35);
    editor->setTableCellMargins(QMarginsF(6, 7, 8, 9));
    apply(u"更多", u"查看网格线");
    QVERIFY(editor->tableLayoutState().gridlines);
    apply(u"更多", u"查看网格线");
    QVERIFY(!editor->tableLayoutState().gridlines);

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto path = folder.filePath(u"table-layout.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    QTextDocument document;
    reopened.populate(document);
    auto *saved = qobject_cast<QTextTable *>(document.rootFrame()->childFrames().first());
    QVERIFY(saved);
    QCOMPARE(saved->format().headerRowCount(), 1);
    QVERIFY(qAbs(saved->cellAt(0, 0).format().doubleProperty(TableCellMinimumHeight) - 1.35 * 96 / 2.54) < .2);
    const auto margin = saved->cellAt(0, 1).format().toTableCellFormat();
    QCOMPARE(margin.topPadding(), 7.0);
    QCOMPARE(margin.rightPadding(), 8.0);
    QCOMPARE(saved->cellAt(2, 1).format().verticalAlignment(), QTextCharFormat::AlignBottom);

    QVERIFY(editor->findText(u"Body"_s));
    QVERIFY(!tabs->isTabVisible(tableTab));
    QCOMPARE(tabs->tabText(tabs->currentIndex()), u"开始"_s);

    QVERIFY(editor->findText(u"R1C1"_s));
    QVERIFY(tabs->isTabVisible(tableTab));
    tabs->setCurrentIndex(tableTab);
    auto *split = button(u"拆分单元格");
    QVERIFY(split && split->isEnabled());
    bool dialogOpened = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog || dialog->windowTitle() != u"拆分单元格")
            return;
        dialogOpened = true;
        for (auto *field : dialog->findChildren<QSpinBox *>())
            field->setValue(2);
        dialog->accept();
    });
    split->click();
    QVERIFY(dialogOpened);
    QCOMPARE(table->rows(), 4);
    QCOMPARE(table->columns(), 4);
    QCOMPARE(table->cellAt(0, 1).columnSpan(), 2);
    QCOMPARE(table->cellAt(1, 0).rowSpan(), 2);
    QCOMPARE(table->cellAt(1, 1).firstCursorPosition().block().text(), u"R1C1"_s);
    QCOMPARE(table->cellAt(3, 3).firstCursorPosition().block().text(), u"R2C2"_s);

    const auto splitPath = folder.filePath(u"split.docx"_s);
    QVERIFY2(file.save(splitPath, editor->document(), error), qPrintable(error));
    DocxFile splitFile;
    QVERIFY2(splitFile.open(splitPath, error), qPrintable(error));
    splitFile.populate(document);
    auto *splitTable = qobject_cast<QTextTable *>(document.rootFrame()->childFrames().first());
    QVERIFY(splitTable);
    QCOMPARE(splitTable->cellAt(0, 1).columnSpan(), 2);
    QCOMPARE(splitTable->cellAt(1, 0).rowSpan(), 2);
    QCOMPARE(splitTable->cellAt(1, 1).firstCursorPosition().block().text(), u"R1C1"_s);
    editor->undo();
    QCOMPARE(table->rows(), 3);
    QCOMPARE(table->columns(), 3);
}

void WordRegressionTests::insertsTableFromToolbarAndMenuBar()
{
    MainWindow window;
    window.resize(1320, 860);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    tabs->setCurrentIndex(1);

    QToolButton *tableButton = nullptr;
    for (auto *button : window.findChildren<QToolButton *>()) {
        if (button->accessibleName() == u"表格") {
            tableButton = button;
            break;
        }
    }
    QVERIFY(tableButton && tableButton->menu());
    const auto *popup = tableButton->menu();
    auto *grid = popup->findChild<TableGrid *>();
    QVERIFY(grid);

    QMenu *insertMenu = nullptr;
    for (auto *action : window.menuBar()->actions()) {
        if (action->text() == u"插入")
            insertMenu = action->menu();
    }
    QVERIFY(insertMenu);
    QAction *insertDialog = nullptr;
    for (auto *action : insertMenu->actions()) {
        // The embedded grid must belong exclusively to the toolbar popup.
        QVERIFY(action->menu() != popup);
        if (action->text() == u"插入表格…")
            insertDialog = action;
    }
    QVERIFY(insertDialog && insertDialog->isEnabled());
    QVERIFY(!insertDialog->menu());
    QVERIFY(popup->actions().contains(insertDialog));
    const auto drawnTableRules = [&] {
        const auto image = editor->viewport()->grab().toImage();
        const int left = image.width() / 4;
        const int right = image.width() * 3 / 4;
        int rules = 0;
        bool previous = false;
        for (int y = 0; y < image.height(); ++y) {
            int stroke = 0;
            for (int x = left; x < right; ++x)
                stroke += isTableInk(image.pixelColor(x, y));
            const bool horizontal = stroke > image.width() / 8;
            if (horizontal && !previous)
                ++rules;
            previous = horizontal;
        }
        return rules;
    };
    QCOMPARE(drawnTableRules(), 0);

    QTextBlockFormat paragraph;
    paragraph.setTextIndent(32);
    editor->formatParagraph(paragraph);
    QInputMethodEvent chinese;
    chinese.setCommitString(u"中文段落内容，用于验证缩进后的表格宽度。"_s.repeated(3));
    QApplication::sendEvent(editor, &chinese);
    editor->setZoom(150);
    const auto chooseGridCell = [&](int rows, int columns) {
        QTest::mouseClick(tableButton, Qt::LeftButton);
        QTRY_VERIFY(grid->isVisible());
        const auto name = u"%1 行 %2 列"_s.arg(rows).arg(columns);
        QPushButton *cell = nullptr;
        for (auto *button : grid->findChildren<QPushButton *>()) {
            if (button->accessibleName() == name)
                cell = button;
        }
        QVERIFY(cell && cell->isEnabled());
        QTest::mouseClick(cell, Qt::LeftButton);
    };
    chooseGridCell(7, 8);
    const auto firstTable = [&] {
        return qobject_cast<QTextTable *>(editor->document().rootFrame()->childFrames().value(0));
    };
    auto *table = firstTable();
    QVERIFY(table);
    QCOMPARE(table->rows(), 7);
    QCOMPARE(table->columns(), 8);
    editor->verticalScrollBar()->setValue(0);
    QVERIFY(!editor->horizontalScrollBar()->maximum());
    const auto image = editor->viewport()->grab().toImage();
    const auto paper = editor->document().pageSize();
    const auto margins = editor->document().rootFrame()->frameFormat();
    const qreal scale = editor->zoom() / 100.0 * editor->logicalDpiX() / 96 * image.devicePixelRatio();
    const qreal paperLeft = (image.width() - paper.width() * scale) / 2;
    const int left = qFloor(paperLeft + margins.leftMargin() * scale);
    const int right = qCeil(paperLeft + (paper.width() - margins.rightMargin()) * scale);
    int gridLines = 0;
    bool previous = false;
    for (int y = 0; y < image.height(); ++y) {
        int first = image.width();
        int last = -1;
        int count = 0;
        for (int x = 0; x < image.width(); ++x) {
            const auto pixel = image.pixelColor(x, y);
            if (pixel.red() < 200 && isTableInk(pixel)) {
                first = qMin(first, x);
                last = x;
                ++count;
            }
        }
        const bool horizontal = count > (right - left) / 2;
        if (horizontal && !previous) {
            ++gridLines;
            QVERIFY2(first >= left && last <= right, qPrintable(u"表格边线 %1–%2，正文范围 %3–%4"_s
                .arg(first).arg(last).arg(left).arg(right)));
        }
        previous = horizontal;
    }
    QCOMPARE(gridLines, 8);
    QVERIFY(insertDialog->isEnabled());
    QVERIFY(tableButton->isEnabled());
    chooseGridCell(2, 2);
    const auto *nested = qobject_cast<QTextTable *>(table->childFrames().value(0));
    QVERIFY(nested);
    QCOMPARE(nested->rows(), 2);
    QCOMPARE(nested->columns(), 2);
    editor->undo();
    QVERIFY(table->childFrames().isEmpty());
    editor->undo();
    QVERIFY(!firstTable());
    QVERIFY(insertDialog->isEnabled());
    QVERIFY(tableButton->isEnabled());
    editor->setZoom(100);
    QTest::keyClicks(editor, "First page");
    editor->insertPageBreak();
    QCOMPARE(editor->currentPage(), 2);
    // At the page break the viewport can include the preceding page edge and its shadow.
    QVERIFY(drawnTableRules() <= 2);

    bool configured = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        const auto fields = dialog->findChildren<QSpinBox *>();
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        if (fields.size() != 2 || !buttons) {
            dialog->reject();
            return;
        }
        fields.at(0)->setFocus();
        fields.at(0)->selectAll();
        QTest::keyClicks(fields.at(0), "12");
        fields.at(1)->setFocus();
        fields.at(1)->selectAll();
        QTest::keyClicks(fields.at(1), "4");
        configured = true;
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    insertDialog->trigger();
    QVERIFY(configured);
    table = firstTable();
    QVERIFY(table);
    QCOMPARE(table->rows(), 12);
    QCOMPARE(table->columns(), 4);
    QCOMPARE(editor->currentPage(), 2);
    QTRY_VERIFY(drawnTableRules() >= 13);
}

void WordRegressionTests::preservesTablePageBreakOnReopen()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"分页表格.docx"_s);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QTest::keyClicks(&editor, "First page");
    editor.insertPageBreak();
    const QString following = u"Text below the table"_s;
    QTest::keyClicks(&editor, following);
    for (qsizetype i = 0; i < following.size(); ++i)
        QTest::keyClick(&editor, Qt::Key_Left);
    editor.insertTable(2, 2);
    QCOMPARE(editor.currentPage(), 2);
    QTest::keyClicks(&editor, "Table on page two");

    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.pageCount(), 2);
    QVERIFY(editor.findText(u"Table on page two"_s));
    QVERIFY(editor.isInTable());
    QCOMPARE(editor.currentPage(), 2);
    QVERIFY(editor.findText(u"Text below the table"_s));
    QCOMPARE(editor.currentPage(), 2);
}

void WordRegressionTests::editsMergedTableOnLandscapePage()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"横向报价表.docx"_s);
    const auto savedPath = directory.filePath(u"保存.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    QVERIFY2(blank.save(path, empty, error), qPrintable(error));
    ZipPackage original;
    QVERIFY2(readZip(path, original, error), qPrintable(error));
    const auto main = u"word/document.xml"_s;
    original[main] = R"(
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
 <w:body>
  <w:p><w:r><w:t>Portrait</w:t></w:r></w:p>
  <w:p><w:pPr><w:sectPr><w:pgSz w:w="11906" w:h="16838"/></w:sectPr></w:pPr></w:p>
  <w:p><w:r><w:t>Quote</w:t></w:r></w:p>
  <w:tbl>
   <w:tblPr><w:tblW w:w="5000" w:type="pct"/></w:tblPr>
   <w:tblGrid><w:gridCol w:w="1500"/><w:gridCol w:w="2200"/><w:gridCol w:w="4800"/></w:tblGrid>
   <w:tr>
    <w:tc><w:p><w:r><w:lastRenderedPageBreak/><w:t>Qty</w:t></w:r></w:p></w:tc>
    <w:tc><w:p><w:r><w:t>Description</w:t></w:r></w:p></w:tc>
    <w:tc><w:p><w:r><w:t>Notes</w:t></w:r></w:p></w:tc>
   </w:tr>
   <w:tr>
    <w:trPr><w:trHeight w:val="900" w:hRule="exact"/></w:trPr>
    <w:tc><w:tcPr><w:gridSpan w:val="2"/></w:tcPr>
     <w:p><w:bookmarkStart w:id="9" w:name="Total"/><w:r><w:t>Total</w:t></w:r><w:bookmarkEnd w:id="9"/></w:p>
    </w:tc>
    <w:tc><w:p><w:r><w:t>100</w:t></w:r></w:p></w:tc>
   </w:tr>
  </w:tbl>
  <w:sectPr><w:pgSz w:w="16838" w:h="11906" w:orient="landscape"/></w:sectPr>
 </w:body>
</w:document>)";
    QVERIFY2(writeZip(path, original, error), qPrintable(error));
    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.resize(1000, 700);
    editor.load(file);
    editor.setZoom(60);
    editor.show();
    QCOMPARE(editor.pageCount(), 2);
    QCOMPARE(file.sections().first().paper.transposed(), file.sections().last().paper);
    auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QCOMPARE(table->cellAt(1, 1).columnSpan(), 2);
    QVERIFY2(file.save(savedPath, editor.document(), error), qPrintable(error));
    ZipPackage unchanged;
    QVERIFY2(readZip(savedPath, unchanged, error), qPrintable(error));
    QCOMPARE(unchanged, original);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto editCell = [&](int row, int column) {
        const auto cell = table->cellAt(row, column);
        const auto caret = layout.locateCursor(cell.firstPosition());
        QCOMPARE(caret.page, 1);
        const auto &page = layout.pages().at(caret.page);
        const qreal scale = editor.zoom() / 100.0 * editor.logicalDpiX() / device.logicalDpiX();
        const qreal left = qMax(24.0, (editor.viewport()->width() - page.paper.width() * scale) / 2);
        const qreal top = 24 + page.top * scale + caret.page * 20;
        editor.verticalScrollBar()->setValue(qRound(top));
        const QPointF origin(left, top - editor.verticalScrollBar()->value());
        const auto point = (origin + caret.rect.center() * scale).toPoint();
        QVERIFY(editor.viewport()->rect().contains(point));
        QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, point);
        QVERIFY(editor.isInTable());
        QCOMPARE(editor.currentPage(), 2);
        QInputMethodEvent input;
        input.setCommitString(u"已改"_s);
        QApplication::sendEvent(&editor, &input);
        QVERIFY(cell.firstCursorPosition().block().text().contains(u"已改"));
    };
    editCell(0, 0);
    editCell(1, 1);
    QVERIFY2(file.save(savedPath, editor.document(), error), qPrintable(error));
    ZipPackage edited;
    QVERIFY2(readZip(savedPath, edited, error), qPrintable(error));
    const auto xml = edited.value(main);
    QVERIFY(xml.contains("w:orient=\"landscape\""));
    QVERIFY(xml.contains("w:hRule=\"exact\""));
    QVERIFY(xml.contains("w:name=\"Total\""));
    QVERIFY(xml.contains("bookmarkEnd"));
    DocxFile reopened;
    QVERIFY2(reopened.open(savedPath, error), qPrintable(error));
    editor.load(reopened);
    table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QCOMPARE(table->cellAt(1, 0).columnSpan(), 2);
    QVERIFY(table->cellAt(0, 0).firstCursorPosition().block().text().contains(u"已改"));
    QVERIFY(table->cellAt(1, 0).firstCursorPosition().block().text().contains(u"已改"));
}

void WordRegressionTests::editsVerticallyMergedTableOnContinuationPage()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"跨页站点表.docx"_s);
    const auto output = directory.filePath(u"保存.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    QVERIFY2(blank.save(path, empty, error), qPrintable(error));
    ZipPackage original;
    QVERIFY2(readZip(path, original, error), qPrintable(error));
    const auto main = u"word/document.xml"_s;
    QByteArray xml = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
        <w:body><w:tbl><w:tblPr><w:tblW w:w="5000" w:type="pct"/></w:tblPr>
        <w:tblGrid><w:gridCol w:w="1500"/><w:gridCol w:w="2800"/><w:gridCol w:w="1200"/></w:tblGrid>)";
    for (int row = 0; row < 36; ++row) {
        xml += "<w:tr><w:tc><w:tcPr>";
        xml += row == 0 ? "<w:vMerge w:val=\"restart\"/>" : row % 2 ? "<w:vMerge/>" : "<w:vMerge w:val=\"continue\"/>";
        xml += "</w:tcPr>";
        xml += row == 0 ? "<w:p><w:r><w:t>Region</w:t></w:r></w:p>" : "<w:p/>";
        xml += "</w:tc><w:tc><w:p>";
        const bool proofing = row == 0 || row == 26;
        if (proofing)
            xml += R"(<w:proofErr w:type="gramStart"/>)";
        xml += "<w:r><w:t>Station ";
        xml += QByteArray::number(row);
        xml += "</w:t></w:r>";
        if (proofing)
            xml += R"(<w:proofErr w:type="gramEnd"/>)";
        xml += "</w:p></w:tc><w:tc><w:p>";
        if (proofing) {
            xml += R"(<w:smartTag w:uri="urn:schemas-microsoft-com:office:smarttags" w:element="chmetcnv">
                  <w:smartTagPr><w:attr w:name="year" w:val="2014"/></w:smartTagPr>
                  <w:r><w:t>2014</w:t></w:r><w:r><w:t>-10-23</w:t></w:r></w:smartTag>)";
            if (row == 0)
                xml += R"(<w:r><w:t xml:space="preserve"> confirmed</w:t></w:r>)";
        } else {
            xml += "<w:r><w:t>100</w:t></w:r>";
        }
        xml += "</w:p></w:tc></w:tr>";
    }
    xml += R"(</w:tbl><w:sectPr><w:pgSz w:w="7200" w:h="4600"/>
              <w:pgMar w:top="480" w:bottom="480" w:left="480" w:right="480"/></w:sectPr></w:body></w:document>)";
    original[main] = xml;
    QVERIFY2(writeZip(path, original, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.resize(800, 450);
    editor.load(file);
    editor.show();
    auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QCOMPARE(table->cellAt(26, 0).row(), 0);
    QCOMPARE(table->cellAt(26, 0).rowSpan(), 36);
    QCOMPARE(table->cellAt(26, 2).firstCursorPosition().block().text(), u"2014-10-23"_s);
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage unchanged;
    QVERIFY2(readZip(output, unchanged, error), qPrintable(error));
    QCOMPARE(unchanged, original);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const int position = table->cellAt(26, 1).firstPosition();
    const auto caret = layout.locateCursor(position);
    QVERIFY(caret.page > layout.locateCursor(table->cellAt(0, 1).firstPosition()).page);
    const auto &page = layout.pages().at(caret.page);
    QVERIFY(page.body.contains(caret.rect.center()));
    auto neighbor = layout.locateCursor(table->cellAt(27, 1).firstPosition());
    if (neighbor.page != caret.page)
        neighbor = layout.locateCursor(table->cellAt(25, 1).firstPosition());
    QCOMPARE(neighbor.page, caret.page);
    QImage image(page.paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        layout.drawPage(painter, caret.page, QPalette());
    }
    const int mergedColumn = qRound((page.body.left() + caret.rect.left()) / 2);
    const int regularColumn = qRound(page.body.right() - 24);
    const int topLine = qCeil(qMin(caret.rect.center().y(), neighbor.rect.center().y()));
    const int bottomLine = qFloor(qMax(caret.rect.center().y(), neighbor.rect.center().y()));
    bool rowBorder = false;
    for (int y = topLine; y < bottomLine; ++y) {
        QVERIFY(image.pixelColor(mergedColumn, y).lightness() > 190);
        rowBorder |= image.pixelColor(regularColumn, y).lightness() < 190;
    }
    QVERIFY(rowBorder);
    const qreal scale = qreal(editor.logicalDpiX()) / device.logicalDpiX();
    const qreal left = qMax(24.0, (editor.viewport()->width() - page.paper.width() * scale) / 2);
    const qreal top = 24 + page.top * scale + caret.page * 20;
    editor.verticalScrollBar()->setValue(qRound(top));
    const QPointF origin(left, top - editor.verticalScrollBar()->value());
    const auto point = (origin + caret.rect.center() * scale).toPoint();
    QVERIFY(editor.viewport()->rect().contains(point));
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(editor.currentPage(), caret.page + 1);
    QVERIFY(editor.isInTable());
    QInputMethodEvent input;
    input.setCommitString(u"已改"_s);
    QApplication::sendEvent(&editor, &input);
    QVERIFY(table->cellAt(26, 1).firstCursorPosition().block().text().contains(u"已改"));
    QTest::keyClick(&editor, Qt::Key_Tab);
    QTest::keyClick(&editor, Qt::Key_Right);
    QTest::keyClicks(&editor, "5");
    QCOMPARE(table->cellAt(26, 2).firstCursorPosition().block().text(), u"25014-10-23"_s);
    QVERIFY(editor.replaceText(u"confirmed"_s, u"scheduled"_s));
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage edited;
    QVERIFY2(readZip(output, edited, error), qPrintable(error));
    QCOMPARE(edited.value(main).count("<w:vMerge"), 36);
    // The untouched first cell keeps its original proofing marks.
    QCOMPARE(edited.value(main).count("<w:proofErr"), 2);
    QCOMPARE(edited.value(main).count("<w:smartTag "), 1);
    QCOMPARE(edited.value(main).count("<w:smartTagPr"), 1);
    QCOMPARE(edited.value(main).count("w:val=\"continue\""), 17);

    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor.load(reopened);
    table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QCOMPARE(table->cellAt(26, 0).rowSpan(), 36);
    QVERIFY(table->cellAt(26, 1).firstCursorPosition().block().text().contains(u"已改"));
    QCOMPARE(table->cellAt(0, 2).firstCursorPosition().block().text(), u"2014-10-23 scheduled"_s);
    QCOMPARE(table->cellAt(26, 2).firstCursorPosition().block().text(), u"25014-10-23"_s);
}

void WordRegressionTests::insertsAfterTrailingPreviewTable()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"表格结尾.docx"_s);
    DocxFile blank;
    QTextDocument blankDocument;
    blank.populate(blankDocument);
    QString error;
    QVERIFY2(blank.save(path, blankDocument, error), qPrintable(error));

    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    const auto main = u"word/document.xml"_s;
    parts[main] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
      <w:body><w:tbl><w:tblGrid><w:gridCol w:w="3000"/><w:gridCol w:w="3000"/></w:tblGrid>
        <w:tr><w:trPr><w:cantSplit/></w:trPr><w:tc><w:tcPr><w:gridSpan w:val="2"/></w:tcPr><w:p><w:r><w:t>Merged cell</w:t></w:r></w:p></w:tc></w:tr>
      </w:tbl></w:body></w:document>)";
    QVERIFY2(writeZip(path, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    QVERIFY(DocumentBlock::isProtected(editor.document().firstBlock()));
    QCOMPARE(file.tables().size(), 1);

    const auto output = directory.filePath(u"检查.docx"_s);
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage unchanged;
    QVERIFY2(readZip(output, unchanged, error), qPrintable(error));
    QCOMPARE(unchanged, parts);

    const auto end = QKeySequence(QKeySequence::MoveToEndOfDocument)[0];
    QTest::keyClick(&editor, end.key(), end.keyboardModifiers());
    QVERIFY(editor.canEdit());
    editor.insertTable(2, 2);
    QVERIFY(editor.isInTable());
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(reopened.tables().size(), 1);
    QCOMPARE(editor.document().rootFrame()->childFrames().size(), 1);
    QVERIFY(DocumentBlock::isProtected(editor.document().firstBlock()));
    QCOMPARE(reopened.tables().first().rows.first().cells.first().columnSpan, 2);
}

void WordRegressionTests::paintsWideTableInsideSectionMargins_data()
{
    QTest::addColumn<int>("dotsPerMeter");
    QTest::newRow("96 dpi") << 3780;
    QTest::newRow("128 dpi") << 5039;
}

void WordRegressionTests::paintsWideTableInsideSectionMargins()
{
    QFETCH(int, dotsPerMeter);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.insertTable(12, 30);
    const auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    for (int column = 0; column < table->columns(); ++column)
        table->cellAt(0, column).firstCursorPosition().insertText(u"表"_s);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(dotsPerMeter);
    device.setDotsPerMeterY(dotsPerMeter);
    DocumentLayout layout(editor.document(), device);
    PageSection section;
    section.paper = QSizeF(422.2, 280.5);
    section.margins = QMarginsF(65.5, 31.3, 131.9, 38.75);
    layout.setSections({section});
    const int left = qCeil(section.margins.left());
    const int right = qFloor(section.paper.width() - section.margins.right());
    QVERIFY(layout.pages().size() > 1);

    int rules = 0;
    for (int page = 0; page < layout.pages().size(); ++page) {
        QImage image(section.paper.toSize(), QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        {
            QPainter painter(&image);
            layout.drawPage(painter, page, QPalette());
        }
        QRect borderBounds;
        bool previous = false;
        for (int y = 0; y < image.height(); ++y) {
            int ink = 0;
            for (int x = 0; x < image.width(); ++x) {
                if (isTableInk(image.pixelColor(x, y))) {
                    borderBounds |= QRect(x, y, 1, 1);
                    ++ink;
                }
            }
            const bool horizontal = ink > (right - left) / 2;
            if (horizontal && !previous)
                ++rules;
            previous = horizontal;
        }
        QVERIFY(!borderBounds.isEmpty());
        QVERIFY2(borderBounds.left() >= left && borderBounds.right() <= right, qPrintable(u"第 %1 页边框 %2–%3，正文范围 %4–%5"_s
            .arg(page + 1).arg(borderBounds.left()).arg(borderBounds.right()).arg(left).arg(right)));
    }
    QVERIFY(rules >= table->rows());
    for (int row = 0; row < table->rows(); ++row) {
        const auto cell = table->cellAt(row, table->columns() - 1);
        const auto lastColumn = layout.locateCursor(cell.firstCursorPosition().position());
        QVERIFY(lastColumn.rect.left() < right);
    }
}

void WordRegressionTests::nestedTablesRoundTrip()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"嵌套表格.docx"_s);
    const auto copy = directory.filePath(u"重开后保存.docx"_s);
    DocxFile file;
    PagedEditor editor;
    editor.resize(1060, 820);
    editor.load(file);
    editor.show();
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto clickCell = [&](const DocumentLayout::CursorLocation &cursor) {
        const qreal scale = editor.logicalDpiX() / 96.0;
        const qreal pageWidth = file.sections().first().paper.width() * scale;
        const qreal left = (editor.viewport()->width() - pageWidth) / 2;
        editor.verticalScrollBar()->setValue(0);
        QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier,
                          (QPointF(left, 24) + cursor.rect.center() * scale).toPoint());
    };
    editor.insertTable(2, 3);
    const auto firstTable = [](const QTextFrame *frame) {
        return qobject_cast<QTextTable *>(frame->childFrames().value(0));
    };
    auto *outer = firstTable(editor.document().rootFrame());
    QVERIFY(outer);
    QTest::keyClicks(&editor, "BeforeAfter");
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(&editor, Qt::Key_Left);
    QVERIFY(editor.tableColumnLimit() >= 3);
    editor.insertTable(2, 3);
    QVERIFY(firstTable(outer));
    editor.undo();
    QVERIFY(!firstTable(outer));
    QCOMPARE(outer->cellAt(0, 0).firstCursorPosition().block().text(), u"BeforeAfter"_s);
    editor.redo();
    auto *inner = firstTable(outer);
    QVERIFY(inner);
    QCOMPARE(inner->rows(), 2);
    QCOMPARE(inner->columns(), 3);
    QVERIFY(editor.isInTable());
    QCOMPARE(outer->cellAt(0, 0).firstCursorPosition().block().text(), u"Before"_s);
    QCOMPARE(outer->cellAt(0, 0).lastCursorPosition().block().text(), u"After"_s);

    clickCell(layout.locateCursor(inner->firstPosition()));
    QTest::keyClicks(&editor, "Inner first");
    QTest::keyClick(&editor, Qt::Key_Tab);
    QTest::keyClicks(&editor, "Inner second");
    QCOMPARE(inner->cellAt(0, 1).firstCursorPosition().block().text(), u"Inner second"_s);
    editor.insertTable(1, 2);
    auto *third = firstTable(inner);
    QVERIFY(third);
    QInputMethodEvent ime;
    ime.setCommitString(u"内层"_s);
    QApplication::sendEvent(&editor, &ime);
    QCOMPARE(third->cellAt(0, 0).firstCursorPosition().block().text(), u"内层"_s);

    QTextCursor across = outer->cellAt(0, 0).firstCursorPosition();
    across.setPosition(outer->cellAt(0, 0).lastCursorPosition().position(), QTextCursor::KeepAnchor);
    QVERIFY(!TableEditor::canEditCellRange(*outer, across));

    const auto target = inner->cellAt(1, 2).firstCursorPosition();
    const auto cursor = layout.locateCursor(target.position());
    const auto lines = layout.linesForParagraph(target.position());
    QCOMPARE(lines.size(), 1);
    QCOMPARE(lines.first().paragraphPosition, target.position());
    QCOMPARE(lines.first().pageIndex, cursor.page);
    const auto neighbor = layout.locateCursor(outer->cellAt(0, 1).firstCursorPosition().position());
    QCOMPARE(cursor.page, 0);
    QVERIFY(cursor.rect.right() < neighbor.rect.left());
    QCOMPARE(layout.positionAt(0, cursor.rect.center(), -1), target.position());

    clickCell(cursor);
    QTest::keyClicks(&editor, "Last inner");
    QCOMPARE(target.block().text(), u"Last inner"_s);
    QTest::keyClick(&editor, Qt::Key_Tab);
    QTest::keyClicks(&editor, "Tail ");
    QCOMPARE(outer->cellAt(0, 0).lastCursorPosition().block().text(), u"Tail After"_s);

    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    ZipPackage original;
    QVERIFY2(readZip(path, original, error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    const auto *outerModel = std::get_if<std::shared_ptr<const Table>>(&reopened.model().body.blocks.first());
    QVERIFY(outerModel);
    const auto &cellModel = (*outerModel)->rows.first().cells.first().content;
    QCOMPARE(cellModel.kind, StoryKind::Cell);
    QCOMPARE(cellModel.partName, reopened.model().body.partName);
    QCOMPARE(std::get<Paragraph>(cellModel.blocks.first()).plainText(), u"Before"_s);
    const auto &innerModel = std::get<std::shared_ptr<const Table>>(cellModel.blocks.at(1));
    QCOMPARE(innerModel->columns.size(), 3);
    QCOMPARE(std::get<Paragraph>(cellModel.blocks.last()).plainText(), u"Tail After"_s);
    editor.load(reopened);
    outer = firstTable(editor.document().rootFrame());
    QVERIFY(outer);
    inner = firstTable(outer);
    QVERIFY(inner);
    third = firstTable(inner);
    QVERIFY(third);
    QVERIFY(editor.findText(u"内层"_s));
    QVERIFY(editor.isInTable());
    QCOMPARE(inner->cellAt(1, 2).firstCursorPosition().block().text(), u"Last inner"_s);
    QCOMPARE(outer->cellAt(0, 0).lastCursorPosition().block().text(), u"Tail After"_s);
    QVERIFY2(reopened.save(copy, editor.document(), error), qPrintable(error));
    ZipPackage roundTrip;
    QVERIFY2(readZip(copy, roundTrip, error), qPrintable(error));
    QCOMPARE(roundTrip, original);

    QVERIFY(editor.replaceText(u"内层"_s, u"修改后的内层"_s));
    QVERIFY2(reopened.save(copy, editor.document(), error), qPrintable(error));
    DocxFile edited;
    QVERIFY2(edited.open(copy, error), qPrintable(error));
    editor.load(edited);
    QVERIFY(editor.findText(u"修改后的内层"_s));
    outer = firstTable(editor.document().rootFrame());
    QVERIFY(outer);
    inner = firstTable(outer);
    QVERIFY(inner);
    third = firstTable(inner);
    QVERIFY(third);
    QCOMPARE(third->columns(), 2);

    // A special row rule makes the nested tree read-only. Its table still renders inside the parent cell.
    const auto main = u"word/document.xml"_s;
    QDomDocument xml;
    QVERIFY(bool(xml.setContent(original.value(main))));
    auto childTable = xml.documentElement().firstChildElement(u"w:body"_s).firstChildElement(u"w:tbl"_s)
        .firstChildElement(u"w:tr"_s).firstChildElement(u"w:tc"_s).firstChildElement(u"w:tbl"_s);
    QVERIFY(!childTable.isNull());
    auto rowProperties = xml.createElement(u"w:trPr"_s);
    rowProperties.appendChild(xml.createElement(u"w:cantSplit"_s));
    auto row = childTable.firstChildElement(u"w:tr"_s);
    row.insertBefore(rowProperties, row.firstChild());
    auto border = childTable.firstChildElement(u"w:tblPr"_s).firstChildElement(u"w:tblBorders"_s)
        .firstChildElement(u"w:top"_s);
    border.setAttribute(u"w:color"_s, u"C90020"_s);
    original.insert(main, xml.toByteArray(-1));
    QVERIFY2(writeZip(path, original, error), qPrintable(error));
    DocxFile complex;
    QVERIFY2(complex.open(path, error), qPrintable(error));
    editor.load(complex);
    QVERIFY(editor.document().rootFrame()->childFrames().isEmpty());
    QCOMPARE(complex.tables().size(), 1);
    const auto &child = std::get<std::shared_ptr<const Table>>(complex.tables().first().rows.first().cells.first().content.blocks.at(1));
    QVERIFY(child->rows.first().keepOnPage);
    layout.setSections(complex.sections());
    layout.setTables(complex.tables());
    QImage rendered(layout.pages().first().paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    rendered.fill(Qt::white);
    {
        QPainter painter(&rendered);
        layout.drawPage(painter, 0, QPalette());
    }
    int redBorder = 0;
    for (int y = 0; y < rendered.height(); ++y) {
        for (int x = 0; x < rendered.width(); ++x) {
            const auto pixel = rendered.pixelColor(x, y);
            redBorder += pixel.red() - pixel.green() > 60;
        }
    }
    QVERIFY(redBorder > 20);
    QVERIFY2(complex.save(copy, editor.document(), error), qPrintable(error));
    QVERIFY2(readZip(copy, roundTrip, error), qPrintable(error));
    QCOMPARE(roundTrip, original);
}

void WordRegressionTests::nestedTablesPaginateInsideCell()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.insertTable(2, 12);
    const auto *outer = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(outer);
    const int limit = editor.tableColumnLimit();
    QVERIFY(limit >= 3 && limit < TableEditor::MaxColumns);
    editor.insertTable(2, limit + 1);
    QVERIFY(outer->childFrames().isEmpty());
    editor.insertTable(60, 3);
    const auto *inner = qobject_cast<QTextTable *>(outer->childFrames().value(0));
    QVERIFY(inner);
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto first = layout.locateCursor(inner->firstPosition());
    const auto last = layout.locateCursor(inner->lastPosition());
    const auto neighbor = layout.locateCursor(outer->cellAt(0, 1).firstCursorPosition().position());
    QVERIFY(last.page > first.page);
    QVERIFY(last.rect.right() < neighbor.rect.left());
    QCOMPARE(layout.positionAt(last.page, last.rect.center(), -1), inner->lastPosition());
    const int position = inner->firstPosition();
    const auto &firstHandles = layout.pages().at(first.page).tableHandles;
    QVERIFY(std::any_of(firstHandles.cbegin(), firstHandles.cend(),
                        [position](const auto &handle) { return handle.position == position; }));
    const auto &lastHandles = layout.pages().at(last.page).tableHandles;
    QVERIFY(std::none_of(lastHandles.cbegin(), lastHandles.cend(),
                         [position](const auto &handle) { return handle.position == position; }));
}

void WordRegressionTests::selectsTextAndNestedCellRectangles()
{
    DocxFile file;
    PagedEditor editor;
    editor.resize(1080, 850);
    editor.load(file);
    editor.show();
    editor.insertTable(2, 2);
    auto *outer = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(outer);
    editor.insertTable(3, 4);
    auto *inner = qobject_cast<QTextTable *>(outer->childFrames().value(0));
    QVERIFY(inner);
    for (int row = 0; row < inner->rows(); ++row) {
        for (int col = 0; col < inner->columns(); ++col)
            inner->cellAt(row, col).firstCursorPosition().insertText(u"R%1C%2"_s.arg(row).arg(col));
    }
    auto outside = outer->cellAt(0, 1).firstCursorPosition();
    outside.insertText(u"Outer"_s);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const qreal scale = editor.logicalDpiX() / 96.0;
    const auto paper = file.sections().first().paper;
    editor.verticalScrollBar()->setValue(0);
    const QPointF origin((editor.viewport()->width() - paper.width() * scale) / 2, 24);
    const auto point = [&](int position) {
        return (origin + layout.locateCursor(position).rect.center() * scale).toPoint();
    };
    const auto cell = [&](int row, int col, int offset = 0) {
        return point(inner->cellAt(row, col).firstCursorPosition().position() + offset);
    };
    const auto drag = [&](QPoint pos) {
        QMouseEvent move(QEvent::MouseMove, pos, editor.viewport()->mapToGlobal(pos),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(editor.viewport(), &move);
    };
    auto *viewport = editor.viewport();

    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, cell(0, 0, 1));
    drag(cell(0, 0, 3));
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, cell(0, 0, 3));
    QCOMPARE(editor.selectedText(), u"0C"_s);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, cell(0, 0, 1));
    QTest::keyClick(&editor, Qt::Key_Right, Qt::ShiftModifier);
    QCOMPARE(editor.selectedText(), u"0"_s);

    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, cell(0, 2, 1));
    drag(cell(1, 1, 1));
    drag(cell(2, 1, 1));
    const auto rectangle = u"R0C1\tR0C2\nR1C1\tR1C2\nR2C1\tR2C2"_s;
    QCOMPARE(editor.selectedText(), rectangle);
    const auto outsidePoint = point(outside.position());
    drag(outsidePoint);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, outsidePoint);
    QCOMPARE(editor.selectedText(), rectangle);
    editor.copy();
    QCOMPARE(QApplication::clipboard()->text(), rectangle);

    const QImage highlighted = viewport->grab().toImage();
    const auto highlightAt = [&](QPoint pos) {
        return highlighted.pixelColor(((QPointF(pos) + QPointF(50, 1) * scale)
                                       * highlighted.devicePixelRatio()).toPoint());
    };
    QCOMPARE(highlightAt(cell(1, 1)), QColor(u"#c9dcfa"_s));
    QCOMPARE(highlightAt(cell(1, 0)), QColor(Qt::white));

    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, cell(2, 2, 2));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ShiftModifier, cell(1, 1, 2));
    QCOMPARE(editor.selectedText(), u"R1C1\tR1C2\nR2C1\tR2C2"_s);
    QVERIFY(editor.canCut());
    QVERIFY(editor.canFormat());
    QTextCharFormat italic;
    italic.setFontItalic(true);
    editor.formatText(italic);
    QVERIFY(inner->cellAt(1, 1).firstCursorPosition().block().begin().fragment().charFormat().fontItalic());
    QVERIFY(!inner->cellAt(1, 0).firstCursorPosition().block().begin().fragment().charFormat().fontItalic());
    QTest::keyClick(&editor, Qt::Key_Delete);
    QVERIFY(inner->cellAt(1, 1).firstCursorPosition().block().text().isEmpty());
    QVERIFY(inner->cellAt(2, 2).firstCursorPosition().block().text().isEmpty());
    QCOMPARE(inner->cellAt(0, 1).firstCursorPosition().block().text(), u"R0C1"_s);
    QCOMPARE(outside.block().text(), u"Outer"_s);
    editor.undo();
    QCOMPARE(inner->cellAt(2, 2).firstCursorPosition().block().text(), u"R2C2"_s);

    const auto handles = layout.pages().first().tableHandles;
    QCOMPARE(handles.size(), 2);
    const auto handle = std::find_if(handles.cbegin(), handles.cend(),
                                     [&](const auto &candidate) { return candidate.position == inner->firstPosition(); });
    QVERIFY(handle != handles.cend());
    const auto handlePoint = (origin + handle->rect.center() * scale).toPoint();
    QTimer::singleShot(0, &editor, [&editor] {
        if (auto *menu = editor.findChild<QMenu *>())
            menu->close();
    });
    QContextMenuEvent context(QContextMenuEvent::Mouse, handlePoint, viewport->mapToGlobal(handlePoint));
    QApplication::sendEvent(viewport, &context);
    const auto whole = u"R0C0\tR0C1\tR0C2\tR0C3\nR1C0\tR1C1\tR1C2\tR1C3\nR2C0\tR2C1\tR2C2\tR2C3"_s;
    QCOMPARE(editor.selectedText(), whole);
    const auto outerHandle = std::find_if(handles.cbegin(), handles.cend(),
                                          [&](const auto &candidate) { return candidate.position == outer->firstPosition(); });
    QVERIFY(outerHandle != handles.cend());
    QVERIFY(!handle->rect.intersects(outerHandle->rect));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier,
                      (origin + outerHandle->rect.center() * scale).toPoint());
    QCOMPARE(editor.selectedText(), u"R0C0 R0C1 R0C2 R0C3 R1C0 R1C1 R1C2 R1C3 R2C0 R2C1 R2C2 R2C3\tOuter\n\t"_s);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, handlePoint);
    editor.cut();
    QCOMPARE(QApplication::clipboard()->text(), whole);
    QCOMPARE(outside.block().text(), u"Outer"_s);
    QVERIFY(outer->childFrames().isEmpty());
    editor.undo();
    inner = qobject_cast<QTextTable *>(outer->childFrames().value(0));
    QVERIFY(inner);
    QCOMPARE(inner->cellAt(2, 3).firstCursorPosition().block().text(), u"R2C3"_s);
}

static bool invokeContextAction(PagedEditor &editor, const QStringList &path,
                                const std::function<void(QAction &)> &visit = {})
{
    bool found = false;
    QTimer::singleShot(0, &editor, [&] {
        auto *root = editor.findChild<QMenu *>(u"editorContextMenu"_s);
        if (!root)
            return;
        auto *menu = root;
        QAction *action = nullptr;
        for (const auto &entry : path) {
            action = nullptr;
            if (!menu)
                break;
            for (auto *candidate : menu->actions()) {
                if (candidate->text() == entry) {
                    action = candidate;
                    break;
                }
            }
            if (!action)
                break;
            menu = action->menu();
        }
        root->close();
        if (!action || !action->isEnabled())
            return;
        found = true;
        if (visit)
            visit(*action);
        else
            action->trigger();
    });
    QContextMenuEvent context(QContextMenuEvent::Keyboard, QPoint(), QPoint());
    QApplication::sendEvent(&editor, &context);
    return found;
}

void WordRegressionTests::contextMenuFormatsAndLinks()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(920, 650);
    editor.show();
    QTest::keyClicks(&editor, "alpha beta");
    QVERIFY(editor.findText(u"alpha"_s));
    QVERIFY(invokeContextAction(editor, {u"字体"_s, u"加粗"_s}, [](QAction &action) {
        QVERIFY(action.isCheckable());
        QVERIFY(!action.isChecked());
        QVERIFY(!action.shortcut().isEmpty());
        action.trigger();
    }));
    QCOMPARE(editor.characterFormat().fontWeight(), int(QFont::Bold));
    QVERIFY(invokeContextAction(editor, {u"段落"_s, u"居中"_s}));
    QVERIFY(editor.alignment().testFlag(Qt::AlignHCenter));

    bool opened = false;
    QVERIFY(invokeContextAction(editor, {u"超链接…"_s}, [&](QAction &action) {
        QTimer::singleShot(0, &editor, [&] {
            auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            opened = true;
            dialog->setTextValue(u"https://example.com/path?q=one"_s);
            dialog->accept();
        });
        action.trigger();
    }));
    QVERIFY(opened);
    QCOMPARE(editor.characterFormat().anchorHref(), u"https://example.com/path?q=one"_s);

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto path = folder.filePath(u"linked.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    QVERIFY(editor.findText(u"alpha"_s));
    QCOMPARE(editor.characterFormat().anchorHref(), u"https://example.com/path?q=one"_s);
    QVERIFY(invokeContextAction(editor, {u"取消超链接"_s}));
    QVERIFY(!editor.characterFormat().isAnchor());
    QCOMPARE(editor.document().toPlainText(), u"alpha beta"_s);
    const auto unlinkedPath = folder.filePath(u"unlinked.docx"_s);
    QVERIFY2(reopened.save(unlinkedPath, editor.document(), error), qPrintable(error));
    DocxFile unlinked;
    QVERIFY2(unlinked.open(unlinkedPath, error), qPrintable(error));
    QTextDocument document;
    unlinked.populate(document);
    QVERIFY(!document.find(u"alpha"_s).charFormat().isAnchor());

    QSignalSpy find(&editor, &PagedEditor::findRequested);
    QVERIFY(invokeContextAction(editor, {u"替换"_s}));
    QCOMPARE(find.size(), 1);
    QCOMPARE(find.first().first().toBool(), true);
}

void WordRegressionTests::contextMenuEditsImportedTable()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"original.docx"_s);
    DocxFile original;
    PagedEditor editor;
    editor.load(original);
    editor.resize(980, 700);
    editor.show();
    editor.insertTable(2, 3);
    const auto currentTable = [&]() {
        return qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    };
    auto *table = currentTable();
    QVERIFY(table);
    for (int row = 0; row < 2; ++row)
        for (int column = 0; column < 3; ++column)
            table->cellAt(row, column).firstCursorPosition().insertText(u"R%1C%2"_s.arg(row).arg(column));
    QVERIFY2(original.save(path, editor.document(), error), qPrintable(error));
    DocxFile imported;
    QVERIFY2(imported.open(path, error), qPrintable(error));
    editor.load(imported);
    QVERIFY(editor.findText(u"R0C1"_s));
    QVERIFY(invokeContextAction(editor, {u"插入"_s, u"在上方插入行"_s}));
    QCOMPARE(currentTable()->rows(), 3);
    QVERIFY(invokeContextAction(editor, {u"插入"_s, u"在右侧插入列"_s}));
    QCOMPARE(currentTable()->columns(), 4);
    QVERIFY(invokeContextAction(editor, {u"删除"_s, u"删除行"_s}));
    QCOMPARE(currentTable()->rows(), 2);
    QVERIFY(invokeContextAction(editor, {u"删除"_s, u"删除列"_s}));
    QCOMPARE(currentTable()->columns(), 3);
    editor.undo();
    QCOMPARE(currentTable()->columns(), 4);

    const auto changedPath = folder.filePath(u"changed.docx"_s);
    QVERIFY2(imported.save(changedPath, editor.document(), error), qPrintable(error));
    DocxFile changed;
    QVERIFY2(changed.open(changedPath, error), qPrintable(error));
    editor.load(changed);
    table = currentTable();
    QVERIFY(table);
    QCOMPARE(table->columns(), 4);
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"R0C1"_s);
    QCOMPARE(table->cellAt(0, 3).firstCursorPosition().block().text(), u"R0C2"_s);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(changed.sections());
    const auto scale = editor.logicalDpiX() / 96.0;
    const QPointF origin(qMax(24.0, (editor.viewport()->width() - changed.sections().first().paper.width() * scale) / 2), 24);
    const auto cellPoint = [&](int column) {
        return (origin + layout.locateCursor(table->cellAt(0, column).firstPosition()).rect.center() * scale).toPoint();
    };
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, cellPoint(0));
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::ShiftModifier, cellPoint(1));
    QVERIFY(invokeContextAction(editor, {u"合并单元格"_s}));
    QCOMPARE(table->cellAt(0, 0).columnSpan(), 2);

    const auto mergedPath = folder.filePath(u"merged.docx"_s);
    QVERIFY2(changed.save(mergedPath, editor.document(), error), qPrintable(error));
    DocxFile merged;
    QVERIFY2(merged.open(mergedPath, error), qPrintable(error));
    editor.load(merged);
    QVERIFY(editor.findText(u"R0C0"_s));
    QCOMPARE(currentTable()->cellAt(0, 0).columnSpan(), 2);
    QVERIFY(invokeContextAction(editor, {u"拆分单元格"_s}));
    QCOMPARE(currentTable()->cellAt(0, 0).columnSpan(), 1);

    QVERIFY(invokeContextAction(editor, {u"删除"_s, u"删除表格"_s}));
    QVERIFY(!currentTable());
    editor.undo();
    QVERIFY(currentTable());
}

void WordRegressionTests::contextMenuChangesPictureWrapping()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(900, 620);
    editor.show();
    QImage image(40, 32, QImage::Format_RGB32);
    image.fill(Qt::blue);
    editor.insertPicture(image);
    const auto entries = editor.drawingEntries();
    QCOMPARE(entries.size(), 1);
    editor.selectDrawingFromPane(entries.first().position);
    QVERIFY(invokeContextAction(editor, {u"文字环绕"_s, u"嵌入型"_s}, [](QAction &action) {
        QVERIFY(action.isChecked());
    }));
    QVERIFY(invokeContextAction(editor, {u"文字环绕"_s, u"四周型"_s}));
    QVERIFY(editor.drawingEntries().first().drawing->anchor);
    QCOMPARE(editor.drawingEntries().first().drawing->anchor->wrap, PictureWrap::Square);
    QVERIFY(invokeContextAction(editor, {u"删除"_s}));
    QVERIFY(editor.drawingEntries().isEmpty());
    editor.undo();
    QCOMPARE(editor.drawingEntries().size(), 1);
}

void WordRegressionTests::targetsContextMenuSelection()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(950, 680);
    editor.show();
    QTest::keyClicks(&editor, "alpha beta gamma");

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const qreal scale = editor.logicalDpiX() / 96.0;
    auto *viewport = editor.viewport();
    const QPointF origin(qMax(24.0, (viewport->width() - file.sections().first().paper.width() * scale) / 2), 24);
    const auto point = [&](int position) {
        return (origin + layout.locateCursor(position).rect.center() * scale).toPoint();
    };
    const auto openContext = [&](QContextMenuEvent::Reason reason, QPoint at, bool expectedCut) {
        QTimer::singleShot(0, &editor, [&editor] {
            if (auto *menu = editor.findChild<QMenu *>())
                menu->close();
        });
        QContextMenuEvent context(reason, at, viewport->mapToGlobal(at));
        auto *target = reason == QContextMenuEvent::Keyboard ? &editor : viewport;
        QApplication::sendEvent(target, &context);
        QCOMPARE(editor.canCut(), expectedCut);
    };

    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, point(6));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ShiftModifier, point(10));
    QCOMPARE(editor.selectedText(), u"beta"_s);
    openContext(QContextMenuEvent::Mouse, point(10), true);
    openContext(QContextMenuEvent::Keyboard, point(14), true);
    QCOMPARE(editor.selectedText(), u"beta"_s);
    openContext(QContextMenuEvent::Mouse, point(14), false);
    QVERIFY(!editor.hasSelection());
    QTest::keyClicks(&editor, "X");
    QCOMPARE(editor.document().toPlainText(), u"alpha beta gamXma"_s);
}

void WordRegressionTests::pastesStructuredSelection()
{
    DocxFile original;
    PagedEditor source;
    source.load(original);
    QTest::keyClicks(&source, "Lead");
    QTextCursor first(&source.document());
    first.select(QTextCursor::Document);
    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    first.mergeCharFormat(bold);
    source.insertTable(1, 2);
    auto *table = qobject_cast<QTextTable *>(source.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    auto cell = table->cellAt(0, 0).firstCursorPosition();
    cell.insertText(u"Cell"_s);
    QImage image(18, 13, QImage::Format_ARGB32);
    image.fill(Qt::magenta);
    PictureObject::insert(cell, std::make_shared<Drawing>(Drawing{image, QSizeF(image.size())}), {});
    table->cellAt(0, 1).firstCursorPosition().insertText(u"Right"_s);
    QTextCursor tail(&source.document());
    tail.setPosition(table->lastPosition() + 1);
    tail.insertText(u"Tail"_s);
    auto shape = std::make_shared<Drawing>();
    shape->shape.emplace();
    shape->shape->preset = ShapePreset::Star;
    shape->size = QSizeF(35, 31);
    PictureObject::insert(tail, shape, {});
    source.selectAll();
    source.cut();
    QVERIFY(source.document().rootFrame()->childFrames().isEmpty());

    DocxFile destination;
    PagedEditor editor;
    editor.load(destination);
    editor.paste();
    const auto &document = editor.document();
    table = qobject_cast<QTextTable *>(document.rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QCOMPARE(document.firstBlock().text(), u"Lead"_s);
    QCOMPARE(document.firstBlock().begin().fragment().charFormat().fontWeight(), QFont::Bold);
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"Right"_s);
    QCOMPARE(document.lastBlock().text(), u"Tail"_s + QChar::ObjectReplacementCharacter);
    QCOMPARE(editor.drawingEntries().size(), 2);
    QCOMPARE(editor.drawingEntries().first().drawing->shape->preset, ShapePreset::Star);

    QTemporaryDir folder;
    QString error;
    const auto output = folder.filePath(u"clipboard.docx"_s);
    QVERIFY2(destination.save(output, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor.undo();
    QVERIFY(editor.document().toPlainText().isEmpty());
    editor.load(reopened);
    QCOMPARE(editor.drawingEntries().size(), 2);
    QCOMPARE(editor.drawingEntries().first().drawing->shape->preset, ShapePreset::Star);
    QCOMPARE(editor.drawingEntries().last().drawing->image.pixelColor(1, 1), QColor(Qt::magenta));
}

void WordRegressionTests::extendsSelectionByVisualColumn()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(950, 650);
    editor.show();
    QTest::keyClicks(&editor, "abcdefghijklmnop");
    QTest::keyClick(&editor, Qt::Key_Return);
    QTest::keyClicks(&editor, "x");
    QTest::keyClick(&editor, Qt::Key_Return);
    QTest::keyClicks(&editor, "abcdefghijklmnop");
    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const qreal scale = editor.logicalDpiX() / 96.0;
    const qreal width = file.sections().first().paper.width() * scale;
    auto *viewport = editor.viewport();
    const QPointF origin(qMax(24.0, (viewport->width() - width) / 2), 24);
    const auto start = (origin + layout.locateCursor(9).rect.center() * scale).toPoint();
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, start);
    QTest::keyClick(&editor, Qt::Key_Down, Qt::ShiftModifier);
    QCOMPARE(editor.selectedText(), u"jklmnop\nx"_s);
    QTest::keyClick(&editor, Qt::Key_Down, Qt::ShiftModifier);
    QCOMPARE(editor.selectedText(), u"jklmnop\nx\nabcdefghi"_s);

    editor.load(file);
    QTest::keyClicks(&editor, "abcdefghijklmnop");
    editor.insertPageBreak();
    QTest::keyClicks(&editor, "abcdefghijklmnop");
    QCOMPARE(editor.pageCount(), 2);
    editor.verticalScrollBar()->setValue(0);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, start);
    QTest::keyClick(&editor, Qt::Key_PageDown, Qt::ShiftModifier);
    QCOMPARE(editor.selectedText(), u"jklmnop\nabcdefghi"_s);
    QTest::keyClick(&editor, Qt::Key_PageUp, Qt::ShiftModifier);
    QVERIFY(!editor.hasSelection());
}

void WordRegressionTests::keepsCellRectangleAcrossSeparateTables()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(950, 650);
    editor.show();
    editor.insertTable(1, 2);
    auto *first = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(first);
    first->cellAt(0, 0).firstCursorPosition().insertText(u"Left"_s);
    first->cellAt(0, 1).firstCursorPosition().insertText(u"Right"_s);
    QTextCursor next(&editor.document());
    next.setPosition(first->lastPosition() + 1);
    next.insertText(u"Between"_s);
    auto *second = next.insertTable(1, 2, first->format());
    second->cellAt(0, 0).firstCursorPosition().insertText(u"Other"_s);

    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const qreal scale = editor.logicalDpiX() / 96.0;
    auto *viewport = editor.viewport();
    const qreal width = file.sections().first().paper.width() * scale;
    const QPointF origin(qMax(24.0, (viewport->width() - width) / 2), 24);
    const auto point = [&](const QTextTable &table, int column) {
        const int position = table.cellAt(0, column).firstPosition() + 1;
        return (origin + layout.locateCursor(position).rect.center() * scale).toPoint();
    };
    const auto drag = [&](QPoint at) {
        QMouseEvent move(QEvent::MouseMove, at, viewport->mapToGlobal(at),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &move);
    };
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, point(*first, 0));
    drag(point(*first, 1));
    QCOMPARE(editor.selectedText(), u"Left\tRight"_s);
    drag(point(*second, 0));
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, point(*second, 0));
    QCOMPARE(editor.selectedText(), u"Left\tRight"_s);
}

void WordRegressionTests::managesDrawingSelectionPane()
{
    MainWindow window;
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *pane = window.findChild<QDockWidget *>(u"drawingSelectionPane"_s);
    QVERIFY(editor && pane);
    editor->insertShape(ShapePreset::Ellipse, u"椭圆"_s);
    editor->setPictureWrapping(PictureWrap::None);
    editor->insertShape(ShapePreset::Star, u"星星"_s);
    editor->setPictureWrapping(PictureWrap::None);
    pane->toggleViewAction()->trigger();
    auto *items = pane->findChild<QListWidget *>();
    QVERIFY(items);
    QTRY_COMPARE(items->count(), 2);
    QCOMPARE(items->item(0)->text(), u"星星"_s);
    items->item(0)->setCheckState(Qt::Unchecked);
    QTRY_VERIFY(editor->drawingEntries().first().drawing->hidden);
    editor->moveDrawingLayer(editor->drawingEntries().first().position, 1);
    QTRY_COMPARE(items->item(0)->text(), u"椭圆"_s);
    editor->undo();
    QTRY_COMPARE(items->item(0)->text(), u"星星"_s);
    QTemporaryDir folder;
    DocxFile file;
    const auto output = folder.filePath(u"visibility.docx"_s);
    QString error;
    QVERIFY2(file.save(output, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor->load(reopened);
    QVERIFY(editor->drawingEntries().first().drawing->hidden);
}

void WordRegressionTests::insertsTextBoxWithIndependentEditor()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(950, 680);
    editor.show();
    QTest::keyClicks(&editor, "Body");
    QTimer::singleShot(0, &editor, [&] {
        auto *dialog = editor.findChild<QDialog *>(u"textRegionEditor"_s);
        QVERIFY(dialog);
        auto *text = dialog->findChild<QTextEdit *>();
        QVERIFY(text);
        text->insertPlainText(u"独立文本框\n第二行"_s);
        text->selectAll();
        QVERIFY(text->textCursor().hasSelection());
        dialog->accept();
    });
    editor.insertTextBox();
    QVERIFY(editor.document().firstBlock().text().startsWith(u"Body"));
    QVERIFY(editor.selectedShape() && editor.selectedShape()->text);

    QTemporaryDir folder;
    const auto output = folder.filePath(u"textbox.docx"_s);
    QString error;
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor.load(reopened);
    const auto entries = editor.drawingEntries();
    QCOMPARE(entries.size(), 1);
    QVERIFY(entries.first().drawing->shape && entries.first().drawing->shape->text);
    QCOMPARE(entries.first().drawing->shape->text->text, u"独立文本框\n第二行"_s);

    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(reopened.sections());
    const qreal scale = editor.logicalDpiX() / 96.0;
    auto *viewport = editor.viewport();
    const qreal width = reopened.sections().first().paper.width() * scale;
    const QPointF origin(qMax(24.0, (viewport->width() - width) / 2), 24);
    const auto point = (origin + layout.locateInlinePicture(entries.first().position).rect.center() * scale).toPoint();
    QTimer::singleShot(0, &editor, [&] {
        auto *dialog = editor.findChild<QDialog *>(u"textRegionEditor"_s);
        if (!dialog)
            return;
        auto *text = dialog->findChild<QTextEdit *>();
        text->selectAll();
        text->insertPlainText(u"改过的文本框"_s);
        dialog->accept();
    });
    QTest::mouseDClick(viewport, Qt::LeftButton, Qt::NoModifier, point);
    const auto updated = editor.drawingEntries().first().drawing;
    QCOMPARE(updated->shape->text->text, u"改过的文本框"_s);
    QVERIFY2(reopened.save(output, editor.document(), error), qPrintable(error));
    DocxFile edited;
    QVERIFY2(edited.open(output, error), qPrintable(error));
    editor.load(edited);
    QCOMPARE(editor.drawingEntries().first().drawing->shape->text->text, u"改过的文本框"_s);
}

void WordRegressionTests::selectsTextPicturesAndTablesTogether()
{
    DocxFile file;
    PagedEditor editor;
    editor.resize(1080, 830);
    editor.load(file);
    editor.show();
    auto &document = editor.document();
    auto *viewport = editor.viewport();
    QImage inlineImage(90, 53, QImage::Format_RGB32);
    inlineImage.fill(QColor(234, 34, 143));
    QImage cellImage(70, 39, QImage::Format_RGB32);
    cellImage.fill(QColor(50, 110, 220));
    QImage floatingImage(95, 62, QImage::Format_RGB32);
    floatingImage.fill(QColor(49, 180, 150));
    QTest::keyClicks(&editor, "Lead");
    editor.insertPicture(inlineImage);
    editor.insertTable(2, 2);
    const auto *table = qobject_cast<QTextTable *>(document.rootFrame()->childFrames().value(0));
    QVERIFY(table);
    auto cell = table->cellAt(0, 0).firstCursorPosition();
    cell.insertText(u"Cell "_s);
    PictureObject::insert(cell, std::make_shared<const Picture>(Picture{cellImage, QSizeF(cellImage.size()), {}, {}}), {});
    table->cellAt(0, 1).firstCursorPosition().insertText(u"Right"_s);
    table->cellAt(1, 0).firstCursorPosition().insertText(u"Bottom"_s);
    QTextCursor tail(&document);
    tail.movePosition(QTextCursor::End);
    const int floatingPosition = tail.position();
    PictureAnchor anchor;
    anchor.simplePosition = QPointF(430, 410);
    anchor.wrap = PictureWrap::None;
    PictureObject::insert(tail, std::make_shared<const Picture>(Picture{floatingImage, QSizeF(floatingImage.size()), {}, {}, anchor}), {});
    tail.insertText(u"Tail"_s, QTextCharFormat{});

    QImage device(1, 1, QImage::Format_RGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(document, device);
    layout.setSections(file.sections());
    const qreal scale = editor.zoom() * editor.logicalDpiX() / 9600.0;
    const auto screen = [&](QPointF location) {
        const QPointF origin(qMax(24.0, (viewport->width() - layout.pages().first().paper.width() * scale) / 2)
                                 - editor.horizontalScrollBar()->value(), 24 - editor.verticalScrollBar()->value());
        return (origin + location * scale).toPoint();
    };
    const auto pixel = [&](const QImage &shot, QPointF point) {
        return shot.pixelColor((QPointF(screen(point)) * shot.devicePixelRatio()).toPoint());
    };
    const auto move = [&](QPoint point) {
        QMouseEvent event(QEvent::MouseMove, point, viewport->mapToGlobal(point), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &event);
    };

    const QChar marker = QChar::ObjectReplacementCharacter;
    const auto before = layout.locateCursor(2).rect.center();
    const auto inlineRect = layout.locateInlinePicture(4).rect;
    QVERIFY(!inlineRect.isEmpty());
    QCOMPARE(layout.pages().first().pictures.size(), 1);
    const auto floating = layout.pages().first().pictures.first();
    QCOMPARE(floating.position, floatingPosition);
    const int cellPosition = table->cellAt(0, 0).firstPosition() + 5;
    const auto cellPicture = layout.locateInlinePicture(cellPosition).rect;
    QVERIFY(!cellPicture.isEmpty());
    const auto emptyCell = layout.locateCursor(table->cellAt(1, 1).firstPosition()).rect.center() + QPointF(37, 0);

    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, screen(inlineRect.center()));
    QCOMPARE(editor.selectedText(), QString(marker));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ShiftModifier, screen(before));
    QCOMPARE(editor.selectedText(), u"ad"_s + marker);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, screen(before));
    for (int i = 0; i < 3; ++i)
        QTest::keyClick(&editor, Qt::Key_Right, Qt::ShiftModifier);
    QCOMPARE(editor.selectedText(), u"ad"_s + marker);

    const auto cellText = layout.locateCursor(cellPosition - 2).rect.center();
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, screen(cellText));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ShiftModifier, screen(cellPicture.center()));
    QCOMPARE(editor.selectedText(), u"l "_s + marker);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, screen(before));

    const auto original = viewport->grab().toImage();
    QCOMPARE(pixel(original, inlineRect.center()), inlineImage.pixelColor(0, 0));
    QCOMPARE(pixel(original, cellPicture.center()), cellImage.pixelColor(0, 0));
    QCOMPARE(pixel(original, floating.rect.center()), floatingImage.pixelColor(0, 0));
    QCOMPARE(pixel(original, emptyCell), QColor(Qt::white));

    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, screen(before));
    const auto end = screen(floating.rect.center());
    move(end);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, end);
    const auto selection = editor.selectedText();
    QVERIFY(selection.startsWith(u"ad"_s + marker));
    QCOMPARE(selection.count(marker), 3);
    QVERIFY(selection.contains(u"Cell "_s + marker));
    QVERIFY(selection.contains(u"Right"));
    QVERIFY(selection.contains(u"Bottom"));
    QVERIFY(selection.endsWith(marker));
    QVERIFY(editor.canCut());
    QVERIFY(editor.canFormat());
    QVERIFY(!editor.canTransformPicture());

    QTimer::singleShot(0, &editor, [&editor] {
        if (auto *menu = editor.findChild<QMenu *>())
            menu->close();
    });
    const auto menuPoint = screen(cellPicture.center());
    QContextMenuEvent context(QContextMenuEvent::Mouse, menuPoint, viewport->mapToGlobal(menuPoint));
    QApplication::sendEvent(viewport, &context);
    QCOMPARE(editor.selectedText(), selection);

    const auto highlighted = viewport->grab().toImage();
    QVERIFY(pixel(highlighted, inlineRect.center()) != inlineImage.pixelColor(0, 0));
    QVERIFY(pixel(highlighted, cellPicture.center()) != cellImage.pixelColor(0, 0));
    QVERIFY(pixel(highlighted, floating.rect.center()) != floatingImage.pixelColor(0, 0));
    QCOMPARE(pixel(highlighted, emptyCell), QColor(u"#c9dcfa"_s));

    const auto raw = document.toRawText();
    QTest::keyClick(&editor, Qt::Key_Delete);
    QCOMPARE(document.toRawText().count(marker), 0);
    QVERIFY(document.rootFrame()->childFrames().isEmpty());
    QVERIFY(document.toPlainText().contains(u"Tail"));
    editor.undo();
    QCOMPARE(document.toRawText(), raw);

    // A table handle is also an atomic origin for a Shift-click in preceding text.
    const auto handles = layout.pages().first().tableHandles;
    QCOMPARE(handles.size(), 1);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, screen(handles.first().rect.center()));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ShiftModifier, screen(before));
    QCOMPARE(editor.selectedText().count(marker), 2);
    QVERIFY(editor.selectedText().contains(u"Bottom"));
}

void WordRegressionTests::editsMixedTextAndTableSelections()
{
    MainWindow window;
    window.resize(1080, 900);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    QVERIFY(editor);
    auto &document = editor->document();
    auto *viewport = editor->viewport();
    editor->setFocus();
    QTest::keyClicks(editor, "Before");
    editor->insertTable(2, 2);
    const auto tableIn = [&] {
        return qobject_cast<QTextTable *>(document.rootFrame()->childFrames().value(0));
    };
    auto *table = tableIn();
    QVERIFY(table);
    table->cellAt(0, 0).firstCursorPosition().insertText(u"Alpha"_s);
    table->cellAt(0, 1).firstCursorPosition().insertText(u"Bravo"_s);
    table->cellAt(1, 0).firstCursorPosition().insertText(u"Charlie"_s);
    table->cellAt(1, 1).firstCursorPosition().insertText(u"Delta"_s);
    QTextCursor tail(&document);
    tail.movePosition(QTextCursor::End);
    tail.insertText(u"After"_s);

    QAction *bold = nullptr;
    for (auto *menu : window.findChildren<QMenu *>()) {
        for (auto *action : menu->actions()) {
            if (action->text() == u"加粗")
                bold = action;
        }
    }
    QVERIFY(bold);
    auto *font = ribbonCombo(window, u"字体");
    auto *size = ribbonCombo(window, u"字号");
    QVERIFY(font && size);

    DocxFile blank;
    QTextDocument blankDocument;
    blank.populate(blankDocument);
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(document, device);
    layout.setSections(blank.sections());
    const auto click = [&](int position, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        editor->verticalScrollBar()->setValue(0);
        const qreal scale = editor->logicalDpiX() / 96.0;
        const qreal width = blank.sections().first().paper.width() * scale;
        const QPointF origin((viewport->width() - width) / 2, 24);
        QTest::mouseClick(viewport, Qt::LeftButton, modifiers,
                          (origin + layout.locateCursor(position).rect.center() * scale).toPoint());
    };
    const auto formatAt = [](const QTextBlock &block, int offset) {
        QTextCursor cursor(block);
        cursor.setPosition(block.position() + offset + 1);
        return cursor.charFormat();
    };
    const auto selectPartial = [&] {
        click(document.firstBlock().position() + 2);
        click(tableIn()->cellAt(0, 1).firstPosition() + 2, Qt::ShiftModifier);
    };

    selectPartial();
    QCOMPARE(editor->selectedText(), u"fore\nAlpha\nBr"_s);
    QVERIFY(bold->isEnabled());
    QVERIFY(font->isEnabled());
    QVERIFY(size->isEnabled());
    const auto boldKey = QKeySequence(QKeySequence::Bold)[0];
    QSignalSpy triggered(bold, &QAction::triggered);
    QApplication::processEvents();
    QTest::keyClick(editor, boldKey.key(), boldKey.keyboardModifiers());
    QCOMPARE(triggered.size(), 1);
    const auto bravo = table->cellAt(0, 1).firstCursorPosition().block();
    QCOMPARE(formatAt(document.firstBlock(), 1).fontWeight(), QFont::Normal);
    QCOMPARE(formatAt(document.firstBlock(), 2).fontWeight(), QFont::Bold);
    QCOMPARE(formatAt(bravo, 1).fontWeight(), QFont::Bold);
    QCOMPARE(formatAt(bravo, 2).fontWeight(), QFont::Normal);

    QTextCharFormat pointSize;
    pointSize.setFontPointSize(18);
    editor->formatText(pointSize);
    QCOMPARE(formatAt(bravo, 1).fontPointSize(), 18);
    QVERIFY(formatAt(bravo, 2).fontPointSize() != 18);
    editor->alignText(Qt::AlignHCenter);
    QCOMPARE(document.firstBlock().blockFormat().alignment(), Qt::AlignHCenter);
    QCOMPARE(bravo.blockFormat().alignment(), Qt::AlignHCenter);
    QVERIFY(table->cellAt(1, 0).firstCursorPosition().block().blockFormat().alignment() != Qt::AlignHCenter);
    QVERIFY(editor->hasSelection());
    editor->undo();
    editor->undo();
    editor->undo();
    QCOMPARE(formatAt(bravo, 1).fontWeight(), QFont::Normal);

    selectPartial();
    QTest::keyClick(editor, Qt::Key_Backspace);
    QCOMPARE(document.firstBlock().text(), u"Be"_s);
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().text(), QString());
    QCOMPARE(bravo.text(), u"avo"_s);
    QCOMPARE(table->cellAt(1, 0).firstCursorPosition().block().text(), u"Charlie"_s);
    editor->undo();
    QCOMPARE(document.firstBlock().text(), u"Before"_s);
    QCOMPARE(bravo.text(), u"Bravo"_s);

    click(document.lastBlock().position() + 2);
    click(table->cellAt(0, 1).firstPosition() + 2, Qt::ShiftModifier);
    const auto cut = QKeySequence(QKeySequence::Cut)[0];
    QTest::keyClick(editor, cut.key(), cut.keyboardModifiers());
    QCOMPARE(QApplication::clipboard()->text(), u"avo\nCharlie\nDelta\nAf"_s);
    QCOMPARE(bravo.text(), u"Br"_s);
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().text(), u"Alpha"_s);
    QVERIFY(table->cellAt(1, 1).firstCursorPosition().block().text().isEmpty());
    QCOMPARE(document.lastBlock().text(), u"ter"_s);
    editor->undo();
    QCOMPARE(bravo.text(), u"Bravo"_s);
    QCOMPARE(document.lastBlock().text(), u"After"_s);

    click(document.lastBlock().position() + 2);
    click(document.firstBlock().position() + 2, Qt::ShiftModifier);
    QVERIFY(editor->canCut());
    QTest::keyClick(editor, Qt::Key_Delete);
    QVERIFY(!tableIn());
    QCOMPARE(document.toPlainText(), u"Beter"_s);
    editor->undo();
    table = tableIn();
    QVERIFY(table);
    QCOMPARE(document.firstBlock().text(), u"Before"_s);
    QCOMPARE(document.lastBlock().text(), u"After"_s);
    QCOMPARE(table->cellAt(1, 1).firstCursorPosition().block().text(), u"Delta"_s);

    click(table->cellAt(1, 1).firstPosition() + 1);
    const auto all = QKeySequence(QKeySequence::SelectAll)[0];
    QTest::keyClick(editor, all.key(), all.keyboardModifiers());
    QVERIFY(bold->isEnabled());
    QVERIFY(editor->canCut());
    QApplication::clipboard()->setText(u"替换"_s);
    const auto paste = QKeySequence(QKeySequence::Paste)[0];
    QTest::keyClick(editor, paste.key(), paste.keyboardModifiers());
    QCOMPARE(document.toPlainText(), u"替换"_s);
    QVERIFY(!tableIn());
    editor->undo();
    QVERIFY(tableIn());
    QCOMPARE(document.firstBlock().text(), u"Before"_s);
}

void WordRegressionTests::insertsAndEditsTableCells()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"表格.docx"_s);
    const auto editedPath = directory.filePath(u"表格-已修改.docx"_s);
    DocxFile file;
    PagedEditor editor;
    editor.resize(930, 720);
    editor.load(file);
    editor.show();
    QTest::keyClicks(&editor, "BeforeAfter");
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(&editor, Qt::Key_Left);
    editor.insertTable(2, 3);
    const auto tableIn = [](QTextDocument &document) {
        return qobject_cast<QTextTable *>(document.rootFrame()->childFrames().value(0));
    };
    auto *table = tableIn(editor.document());
    QVERIFY(table);
    QCOMPARE(table->rows(), 2);
    QCOMPARE(table->columns(), 3);
    QCOMPARE(editor.document().firstBlock().text(), u"Before"_s);
    QCOMPARE(editor.document().lastBlock().text(), u"After"_s);
    QVERIFY(editor.isInTable());
    editor.undo();
    QVERIFY(!tableIn(editor.document()));
    QCOMPARE(editor.document().toPlainText(), u"BeforeAfter"_s);
    editor.redo();
    table = tableIn(editor.document());
    QVERIFY(table);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto first = layout.locateCursor(table->firstPosition());
    QVERIFY(first.rect.height() > 0);
    const auto &paper = layout.pages().at(first.page).paper;
    QImage rendered(paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    rendered.fill(Qt::white);
    {
        QPainter painter(&rendered);
        layout.drawPage(painter, first.page, QPalette());
    }
    bool hasHorizontalBorder = false;
    const int center = rendered.width() / 2;
    for (int y = int(first.rect.top()) - 10; y < first.rect.bottom() + 10; ++y) {
        if (rendered.pixelColor(center, y).lightness() < 235)
            hasHorizontalBorder = true;
    }
    QVERIFY(hasHorizontalBorder);
    const qreal zoom = editor.zoom() / 100.0 * editor.logicalDpiX() / 96;
    const qreal x = qMax(24.0, (editor.viewport()->width() - paper.width() * zoom) / 2);
    const QPoint click = (QPointF(x, 24) + (first.rect.topLeft() + QPointF(10, 3)) * zoom).toPoint();
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, click);
    QVERIFY(editor.isInTable());
    QInputMethodEvent commit;
    commit.setCommitString(u"中文"_s);
    QApplication::sendEvent(&editor, &commit);
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().text(), u"中文"_s);
    QTest::keyClick(&editor, Qt::Key_Tab);
    QTest::keyClicks(&editor, "English");
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"English"_s);
    QTest::keyClick(&editor, Qt::Key_Backtab, Qt::ShiftModifier);
    QTest::keyClick(&editor, Qt::Key_Backspace);
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().text(), u"中文"_s);
    QVERIFY(editor.isInTable());
    QVERIFY(editor.findText(u"English"_s));
    QVERIFY(editor.replaceText(u"English"_s, u"ABC"_s));
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"ABC"_s);
    editor.undo();
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"English"_s);
    editor.redo();
    QVERIFY(editor.findText(u"ABC"_s));
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(&editor, Qt::Key_Tab);
    QVERIFY(!editor.isInTable());

    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    const auto main = u"word/document.xml"_s;
    const auto before = package.value(main);
    QDomDocument xml;
    QVERIFY(bool(xml.setContent(before, QDomDocument::ParseOption::UseNamespaceProcessing)));
    QCOMPARE(xml.elementsByTagNameNS(u"http://schemas.openxmlformats.org/wordprocessingml/2006/main"_s, u"tbl"_s).count(), 1);
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    table = tableIn(editor.document());
    QVERIFY(table);
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().text(), u"中文"_s);
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"ABC"_s);
    QCOMPARE(editor.document().lastBlock().text(), u"After"_s);
    QVERIFY2(reopened.save(editedPath, editor.document(), error), qPrintable(error));
    QVERIFY2(readZip(editedPath, package, error), qPrintable(error));
    QCOMPARE(package.value(main), before);
    QVERIFY(editor.findText(u"中文"_s));
    QApplication::clipboard()->setText(u"第一段\n第二段"_s);
    editor.paste();
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().next().text(), u"第二段"_s);
    QVERIFY2(reopened.save(editedPath, editor.document(), error), qPrintable(error));
    DocxFile changed;
    QVERIFY2(changed.open(editedPath, error), qPrintable(error));
    editor.load(changed);
    table = tableIn(editor.document());
    QVERIFY(table);
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().text(), u"第一段"_s);
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().next().text(), u"第二段"_s);
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"ABC"_s);
}

void WordRegressionTests::editsParagraphSettingsAndReopens()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"排版.docx"_s);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    const auto text = u"中文ABC与100元\n第二段English"_s;
    QApplication::clipboard()->setText(text);
    editor.paste();
    editor.selectAll();
    editor.copy();
    QCOMPARE(QApplication::clipboard()->text(), text);

    QTextBlockFormat format;
    format.setLeftMargin(32);
    format.setRightMargin(16);
    format.setTopMargin(12);
    format.setBottomMargin(8);
    format.setLineHeight(24, QTextBlockFormat::FixedHeight);
    format.setProperty(DocumentBlock::FirstLineChars, 200);
    format.setProperty(DocumentBlock::AutoSpaceLetters, false);
    editor.formatParagraph(format);
    QCOMPARE(editor.document().firstBlock().blockFormat().leftMargin(), 32);
    QCOMPARE(editor.document().lastBlock().blockFormat().leftMargin(), 32);
    editor.undo();
    QCOMPARE(editor.document().firstBlock().blockFormat().leftMargin(), 0);
    QCOMPARE(editor.document().lastBlock().blockFormat().leftMargin(), 0);
    editor.redo();

    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.document().toPlainText(), text);
    for (auto block = editor.document().begin(); block.isValid(); block = block.next()) {
        const auto restored = block.blockFormat();
        QCOMPARE(restored.leftMargin(), 32);
        QCOMPARE(restored.rightMargin(), 16);
        QCOMPARE(restored.topMargin(), 12);
        QCOMPARE(restored.bottomMargin(), 8);
        QCOMPARE(restored.lineHeightType(), QTextBlockFormat::FixedHeight);
        QCOMPARE(restored.lineHeight(), 24);
        QCOMPARE(restored.intProperty(DocumentBlock::FirstLineChars), 200);
        QVERIFY(restored.hasProperty(DocumentBlock::AutoSpaceLetters));
        QVERIFY(!restored.boolProperty(DocumentBlock::AutoSpaceLetters));
    }
}

void WordRegressionTests::inputAndSave()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(u"中文文档.docx"_s);

    DocxFile file;
    PagedEditor editor;
    editor.resize(960, 720);
    editor.load(file);
    editor.show();

    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    editor.formatText(bold);
    QInputMethodEvent preedit(u"zhongwen"_s, {});
    QApplication::sendEvent(&editor, &preedit);
    QVERIFY(preedit.isAccepted());
    QVERIFY(editor.document().isEmpty());
    QVERIFY(!editor.document().isModified());

    QInputMethodEvent commit;
    commit.setCommitString(u"中文"_s);
    QApplication::sendEvent(&editor, &commit);
    QCOMPARE(editor.document().toPlainText(), u"中文"_s);
    QVERIFY(editor.document().isModified());
    editor.undo();
    QVERIFY(editor.document().isEmpty());
    editor.redo();
    QCOMPARE(editor.document().toPlainText(), u"中文"_s);

    // Composition must not widen the source change to the whole paragraph.
    QSignalSpy changes(&editor.document(), &QTextDocument::contentsChange);
    const auto beforePreedit = editor.document().toPlainText();
    for (const auto &text : {u"pinyin"_s, u"pin'yin'shu'ru"_s.repeated(12)}) {
        QInputMethodEvent pending(text, {});
        QApplication::sendEvent(&editor, &pending);
        QCOMPARE(editor.document().toPlainText(), beforePreedit);
        QCOMPARE(changes.size(), 0);
    }
    QInputMethodEvent replacement(u"hou'xu"_s, {});
    replacement.setCommitString(u"汉字"_s, -1, 1);
    QApplication::sendEvent(&editor, &replacement);
    QCOMPARE(editor.document().toPlainText(), u"中汉字"_s);
    QCOMPARE(changes.size(), 1);
    QCOMPARE(changes.takeFirst(), QList<QVariant>({1, 1, 2}));
    QInputMethodEvent canceled;
    QApplication::sendEvent(&editor, &canceled);
    QCOMPARE(editor.document().toPlainText(), u"中汉字"_s);
    QCOMPARE(changes.size(), 0);
    editor.undo();
    QCOMPARE(editor.document().toPlainText(), u"中文"_s);

    editor.insertPageBreak();
    QTest::keyClicks(&editor, "English");
    QCOMPARE(editor.document().toPlainText(), u"中文\nEnglish"_s);
    QCOMPARE(editor.pageCount(), 2);
    QCOMPARE(editor.currentPage(), 2);

    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.document().toPlainText(), u"中文\nEnglish"_s);
    QCOMPARE(editor.pageCount(), 2);
    const auto first = editor.document().begin().begin().fragment();
    QCOMPARE(first.charFormat().fontWeight(), QFont::Bold);
    const QImage image = editor.viewport()->grab().toImage();
    QVERIFY(!image.isNull());
    const int y = qRound(35 * image.devicePixelRatio());
    QVERIFY(image.pixelColor(image.width() / 2, y).lightness() > image.pixelColor(10, y).lightness());
}

void WordRegressionTests::paginatePastedText()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    const QString text = u"分页测试文字\n"_s.repeated(160) + u"结束"_s;
    QApplication::clipboard()->setText(text);
    editor.paste();
    QCOMPARE(editor.document().toPlainText(), text);
    QVERIFY(editor.pageCount() > 1);
    QCOMPARE(editor.currentPage(), editor.pageCount());
    editor.selectAll();
    editor.cut();
    QVERIFY(editor.document().isEmpty());
    QCOMPARE(QApplication::clipboard()->text(), text);
    editor.undo();
    QCOMPARE(editor.document().toPlainText(), text);
}

void WordRegressionTests::scrollsWithWheelAndTrackpad()
{
    DocxFile file;
    PagedEditor editor;
    editor.resize(620, 500);
    editor.load(file);
    editor.setZoom(150);
    editor.show();
    auto *vertical = editor.verticalScrollBar();
    auto *horizontal = editor.horizontalScrollBar();
    vertical->setValue(0);
    horizontal->setValue(0);
    QVERIFY(vertical->maximum() > 400);
    QVERIFY(horizontal->maximum() > 50);

    auto *viewport = editor.viewport();
    const QPoint center = viewport->rect().center();
    QWheelEvent mouse(center, viewport->mapToGlobal(center), {}, {0, -120},
                      Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(viewport, &mouse);
    const int afterMouse = vertical->value();
    QVERIFY(afterMouse >= 32);
    QCOMPARE(horizontal->value(), 0);

    QWheelEvent trackpad(center, viewport->mapToGlobal(center), {-13, -17}, {0, -120},
                         Qt::NoButton, Qt::NoModifier, Qt::ScrollUpdate, true);
    QApplication::sendEvent(viewport, &trackpad);
    QCOMPARE(vertical->value(), afterMouse + 17);
    QCOMPARE(horizontal->value(), 13);

    QWheelEvent toTop(center, viewport->mapToGlobal(center), {40, afterMouse + 100}, {},
                      Qt::NoButton, Qt::NoModifier, Qt::ScrollMomentum, false);
    QApplication::sendEvent(viewport, &toTop);
    QCOMPARE(vertical->value(), 0);
    QCOMPARE(horizontal->value(), 0);
    QVERIFY(!editor.document().isModified());
}

void WordRegressionTests::statusBarFollowsViewport()
{
    MainWindow window;
    window.resize(1000, 690);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *page = window.findChild<QLabel *>(u"statusPage"_s);
    auto *characters = window.findChild<QLabel *>(u"statusCharacters"_s);
    auto *zoomIn = window.findChild<QToolButton *>(u"statusZoomIn"_s);
    auto *zoomReset = window.findChild<QToolButton *>(u"statusZoomReset"_s);
    auto *zoom = window.findChild<QSlider *>(u"statusZoom"_s);
    QVERIFY(editor && page && characters && zoomIn && zoomReset && zoom);
    QCOMPARE(page->text(), u"第 1 页 / 共 1 页"_s);
    QCOMPARE(characters->text(), u"0 个字符"_s);

    QTest::keyClicks(editor, "One ");
    QInputMethodEvent title;
    title.setCommitString(u"中😀"_s);
    QApplication::sendEvent(editor, &title);
    editor->insertPageBreak();
    QTest::keyClicks(editor, "Two");
    editor->insertPageBreak();
    QTest::keyClicks(editor, "Three");
    editor->insertTable(1, 2);
    QTest::keyClicks(editor, "7");
    QTest::keyClick(editor, Qt::Key_Tab);
    QTest::keyClicks(editor, "8");
    QTextCursor tail(&editor->document());
    tail.movePosition(QTextCursor::End);
    auto drawing = std::make_shared<Drawing>();
    drawing->size = QSizeF(100, 36);
    drawing->shape.emplace().text = ShapeText{u"框 内"_s};
    PictureObject::insert(tail, drawing, {});
    QTRY_COMPARE(characters->text(), u"17 个字符"_s);

    QCOMPARE(editor->pageCount(), 3);
    QCOMPARE(editor->currentPage(), 3);
    auto *bar = editor->verticalScrollBar();
    bar->setValue(0);
    QCOMPARE(page->text(), u"第 1 页 / 共 3 页"_s);
    const int stride = qRound(editor->document().pageSize().height() * editor->logicalDpiX() / 96.0) + 20;
    auto *viewport = editor->viewport();
    const QPoint center = viewport->rect().center();
    QWheelEvent wheel(center, viewport->mapToGlobal(center), {0, -stride}, {}, Qt::NoButton,
                      Qt::NoModifier, Qt::ScrollUpdate, false);
    QApplication::sendEvent(viewport, &wheel);
    QCOMPARE(page->text(), u"第 2 页 / 共 3 页"_s);
    QCOMPARE(editor->currentPage(), 3);

    zoomIn->click();
    QCOMPARE(editor->zoom(), 125);
    QCOMPARE(page->text(), u"第 2 页 / 共 3 页"_s);
    QCOMPARE(zoom->value(), 125);
    zoom->setValue(75);
    QTRY_COMPARE(editor->zoom(), 75);
    QCOMPARE(page->text(), u"第 2 页 / 共 3 页"_s);
    QCOMPARE(zoomReset->text(), u"75%"_s);
    zoomReset->click();
    QCOMPARE(editor->zoom(), 100);
    QCOMPARE(editor->currentPage(), 3);

    bar->setValue(bar->maximum());
    QCOMPARE(page->text(), u"第 3 页 / 共 3 页"_s);
    const auto start = QKeySequence(QKeySequence::MoveToStartOfDocument)[0];
    QTest::keyClick(editor, start.key(), start.keyboardModifiers());
    QCOMPARE(page->text(), u"第 1 页 / 共 3 页"_s);
    QTest::keyClick(editor, Qt::Key_PageDown);
    QCOMPARE(editor->currentPage(), 2);
    QCOMPARE(page->text(), u"第 2 页 / 共 3 页"_s);
}

void WordRegressionTests::findsAndReplacesEditableText()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QTextCursor text(&editor.document());
    text.insertText(u"Alpha alphabet alpha ALPHA"_s);
    const auto start = QKeySequence(QKeySequence::MoveToStartOfDocument)[0];
    QTest::keyClick(&editor, start.key(), start.keyboardModifiers());

    const auto whole = QTextDocument::FindWholeWords;
    const auto sensitive = whole | QTextDocument::FindCaseSensitively;
    QVERIFY(editor.findText(u"alpha"_s, whole));
    QCOMPARE(editor.selectedText(), u"Alpha"_s);
    QVERIFY(editor.findText(u"alpha"_s, whole | QTextDocument::FindBackward));
    QCOMPARE(editor.selectedText(), u"ALPHA"_s);
    QVERIFY(editor.findText(u"alpha"_s, sensitive));
    QCOMPARE(editor.selectedText(), u"alpha"_s);
    QVERIFY(!editor.findText(u"missing"_s));

    const QColor color(u"#285C9A"_s);
    QTextCharFormat format;
    format.setForeground(color);
    format.setFontStrikeOut(true);
    format.setVerticalAlignment(QTextCharFormat::AlignSuperScript);
    editor.formatText(format);
    QVERIFY(editor.replaceText(u"alpha"_s, u"中文"_s, sensitive));
    QCOMPARE(editor.document().toPlainText(), u"Alpha alphabet 中文 ALPHA"_s);
    QCOMPARE(editor.replaceAllText(u"alpha"_s, u"alpha!"_s, whole), 2);
    QCOMPARE(editor.document().toPlainText(), u"alpha! alphabet 中文 alpha!"_s);
    editor.undo();
    QCOMPARE(editor.document().toPlainText(), u"Alpha alphabet 中文 ALPHA"_s);
    editor.redo();
    QCOMPARE(editor.document().toPlainText(), u"alpha! alphabet 中文 alpha!"_s);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"editing.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.document().toPlainText(), u"alpha! alphabet 中文 alpha!"_s);
    const auto styled = editor.document().find(u"中文"_s).charFormat();
    QCOMPARE(styled.foreground().color(), color);
    QCOMPARE(styled.verticalAlignment(), QTextCharFormat::AlignSuperScript);
    QVERIFY(styled.fontStrikeOut());

    QCOMPARE(editor.replaceAllText(u"alpha"_s, QString(), sensitive), 2);
    QCOMPARE(editor.document().toPlainText(), u"! alphabet 中文 !"_s);
    editor.undo();
    QCOMPARE(editor.document().toPlainText(), u"alpha! alphabet 中文 alpha!"_s);
    QVERIFY(!editor.document().isModified());
}

void WordRegressionTests::roundTripPreservesComplexContent()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto input = directory.filePath(u"input.docx"_s);
    const auto output = directory.filePath(u"output.docx"_s);
    const auto untouched = directory.filePath(u"untouched.docx"_s);
    QString error;

    DocxFile blank;
    QTextDocument text;
    blank.populate(text);
    QVERIFY2(blank.save(input, text, error), qPrintable(error));

    ZipPackage parts;
    QVERIFY2(readZip(input, parts, error), qPrintable(error));
    const QString mainPart = u"word/document.xml"_s;
    const QString headerPart = u"word/header1.xml"_s;
    const QByteArray header = "<w:hdr xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:p><w:r><w:t>Header</w:t></w:r></w:p></w:hdr>";
    parts.insert(headerPart, header);
    parts.insert(mainPart, R"(<?xml version="1.0" encoding="UTF-8"?>
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
            xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006"
            xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"
            xmlns:w14="http://schemas.microsoft.com/office/word/2010/wordml" mc:Ignorable="w14">
  <w:body>
    <w:p><w:r><w:rPr><w:b/><w:lang w:val="en-US"/></w:rPr><w:t xml:space="preserve"> hello </w:t></w:r></w:p>
    <w:tbl>
      <w:tblPr><w:tblW w:type="dxa" w:w="6000"/></w:tblPr>
      <w:tblGrid><w:gridCol w:w="1400"/><w:gridCol w:w="2600"/><w:gridCol w:w="2000"/></w:tblGrid>
      <w:tr>
        <w:trPr><w:trHeight w:val="600" w:hRule="atLeast"/><w:cantSplit/></w:trPr>
        <w:tc><w:tcPr><w:gridSpan w:val="2"/><w:vMerge w:val="restart"/><w:shd w:fill="F4D281"/></w:tcPr>
          <w:p><w:r><w:t>cell text</w:t></w:r></w:p></w:tc>
        <w:tc><w:p><w:r><w:t>R1C3</w:t></w:r></w:p></w:tc>
      </w:tr>
      <w:tr>
        <w:tc><w:tcPr><w:gridSpan w:val="2"/><w:vMerge/></w:tcPr><w:p/></w:tc>
        <w:tc><w:p><w:r><w:t>R2C3</w:t></w:r></w:p></w:tc>
      </w:tr>
    </w:tbl>
    <mc:AlternateContent xmlns:ext="urn:test:extension"><mc:Choice Requires="ext"><w:p/></mc:Choice><mc:Fallback><w:p/></mc:Fallback></mc:AlternateContent>
    <w:p><w:r><w:t>last paragraph</w:t></w:r></w:p>
    <w:sectPr><w:headerReference w:type="default" r:id="rId1"/><w:pgSz w:w="11906" w:h="16838"/></w:sectPr>
  </w:body>
</w:document>)");
    QVERIFY2(writeZip(input, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(input, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    QCOMPARE(editor.document().firstBlock().text(), u" hello "_s);
    QCOMPARE(editor.characterCount(), 34);
    const auto tableBlock = editor.document().firstBlock().next();
    QVERIFY(DocumentBlock::isProtected(tableBlock));
    QCOMPARE(file.tables().size(), 1);
    const auto &table = file.tables().first();
    QCOMPARE(table.rows.size(), 2);
    QCOMPARE(table.rows.first().heightRule, TableRowHeightRule::Minimum);
    QCOMPARE(table.rows.first().height, 40);
    QVERIFY(table.rows.first().keepOnPage);
    QCOMPARE(table.columns.size(), 3);
    QVERIFY(table.columns.at(0).gridWidth < table.columns.at(1).gridWidth);
    QCOMPARE(table.rows.first().cells.first().columnSpan, 2);
    QCOMPARE(table.rows.first().cells.first().rowSpan, 2);
    QCOMPARE(std::get<Paragraph>(table.rows.first().cells.first().content.blocks.first()).runs.first().text, u"cell text"_s);

    QImage metrics(1, 1, QImage::Format_ARGB32_Premultiplied);
    DocumentLayout layout(editor.document(), metrics);
    layout.setSections(file.sections());
    layout.setTables(file.tables());
    QCOMPARE(layout.pages().size(), 1);
    auto image = QImage(layout.pages().first().paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    layout.drawPage(painter, 0, QPalette());
    painter.end();
    const auto merged = layout.locateCursor(tableBlock.position());
    const auto below = layout.locateCursor(editor.document().lastBlock().position());
    QVERIFY(below.rect.top() > merged.rect.top() + 30);
    const auto inside = (merged.rect.topLeft() + QPointF(110, 8)).toPoint();
    QCOMPARE(image.pixelColor(inside), QColor(u"#F4D281"_s));
    QCOMPARE(layout.positionAt(merged.page, inside, 0), tableBlock.position());
    QCOMPARE(layout.positionAt(below.page, below.rect.topLeft() + QPointF(0, 3), 0),
             editor.document().lastBlock().position());
    QVERIFY(!editor.findText(u"cell text"_s));
    QVERIFY(!editor.replaceText(u"cell text"_s, u"changed"_s));
    QCOMPARE(editor.replaceAllText(u"cell text"_s, u"changed"_s), 0);
    QVERIFY(!editor.document().isModified());
    QVERIFY2(file.save(untouched, editor.document(), error), qPrintable(error));
    ZipPackage unchanged;
    QVERIFY2(readZip(untouched, unchanged, error), qPrintable(error));
    QCOMPARE(unchanged, parts);

    QTest::keyClicks(&editor, "Edited ");
    editor.alignText(Qt::AlignHCenter);
    const auto end = QKeySequence(QKeySequence::MoveToEndOfDocument)[0];
    QTest::keyClick(&editor, end.key(), end.keyboardModifiers());
    QTest::keyClicks(&editor, " edited");
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage written;
    QVERIFY2(readZip(output, written, error), qPrintable(error));
    QCOMPARE(written.value(headerPart), header);
    const auto main = written.value(mainPart);
    QVERIFY(main.contains("cell text"));
    QVERIFY(main.contains("headerReference"));
    QVERIFY(main.contains("en-US"));
    QVERIFY(main.contains("xmlns:w14="));
    QVERIFY(main.contains("xmlns:ext="));
    QDomDocument namespaced;
    QVERIFY(bool(namespaced.setContent(main, QDomDocument::ParseOption::UseNamespaceProcessing)));

    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    reopened.populate(text);
    QCOMPARE(text.firstBlock().text(), u"Edited  hello "_s);
    QCOMPARE(text.firstBlock().blockFormat().alignment(), Qt::AlignHCenter);
    QCOMPARE(text.lastBlock().text(), u"last paragraph edited"_s);
    QCOMPARE(reopened.tables().first().rows.first().cells.first().rowSpan, 2);
    QVERIFY(reopened.tables().first().rows.first().keepOnPage);

    // Reject a save if a caller bypasses the editor and removes a protected block.
    QTextCursor remove(text.firstBlock().next());
    remove.select(QTextCursor::BlockUnderCursor);
    remove.removeSelectedText();
    QVERIFY(!reopened.save(output, text, error));
    ZipPackage stillWritten;
    QVERIFY2(readZip(output, stillWritten, error), qPrintable(error));
    QCOMPARE(stillWritten, written);
}

void WordRegressionTests::readsDocumentModelBeforeLayout()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto input = directory.filePath(u"模型.docx"_s);
    const auto output = directory.filePath(u"模型-编辑.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    QVERIFY2(blank.save(input, empty, error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(input, parts, error), qPrintable(error));
    parts[u"word/_rels/document.xml.rels"_s] = R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>
<Relationship Id="rId2" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering" Target="numbering.xml"/>
<Relationship Id="rId3" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/header" Target="header1.xml"/>
</Relationships>)";
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
 xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"><w:body>
 <w:p><w:pPr><w:pStyle w:val="Clause"/></w:pPr><w:r><w:t>Terms</w:t></w:r></w:p>
 <w:p><w:pPr><w:pStyle w:val="Clause"/><w:numPr><w:numId w:val="0"/></w:numPr></w:pPr><w:r><w:t>Plain</w:t></w:r></w:p>
 <w:sectPr><w:headerReference w:type="default" r:id="rId3"/></w:sectPr>
 </w:body></w:document>)";
    parts[u"word/styles.xml"_s] = R"(<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
 <w:style w:type="paragraph" w:styleId="Base" w:default="1"><w:name w:val="Base"/>
 <w:pPr><w:numPr><w:ilvl w:val="1"/><w:numId w:val="8"/></w:numPr></w:pPr><w:rPr><w:b/></w:rPr></w:style>
 <w:style w:type="paragraph" w:styleId="Clause"><w:name w:val="Clause"/><w:basedOn w:val="Base"/></w:style>
 </w:styles>)";
    const auto numberingPart = u"word/numbering.xml"_s;
    parts[numberingPart] = R"(<w:numbering xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
 <w:abstractNum w:abstractNumId="2"><w:lvl w:ilvl="1"><w:start w:val="1"/><w:numFmt w:val="decimal"/>
 <w:lvlText w:val="%1.%2"/><w:suff w:val="space"/></w:lvl></w:abstractNum>
 <w:num w:numId="8"><w:abstractNumId w:val="2"/><w:lvlOverride w:ilvl="1"><w:startOverride w:val="6"/></w:lvlOverride></w:num>
 </w:numbering>)";
    parts[u"word/header1.xml"_s] = R"(<w:hdr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
 <w:p><w:fldSimple w:instr="PAGE"><w:r><w:t>1</w:t></w:r></w:fldSimple></w:p></w:hdr>)";
    QVERIFY2(writeZip(input, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(input, error), qPrintable(error));
    const auto &model = file.model();
    QCOMPARE(model.body.kind, StoryKind::Body);
    QCOMPARE(model.body.partName, u"word/document.xml"_s);
    QCOMPARE(model.body.blocks.size(), 2);
    QCOMPARE(model.styles.defaultParagraph, u"Base"_s);
    QCOMPARE(model.styles.definitions.value(u"Clause"_s).basedOn, u"Base"_s);
    const auto &first = std::get<Paragraph>(model.body.blocks.first());
    QCOMPARE(first.styleId, u"Clause"_s);
    QCOMPARE(first.plainText(), u"Terms"_s);
    QCOMPARE(first.runs.first().format.fontWeight(), QFont::Bold);
    QVERIFY(first.numbering.has_value());
    QCOMPARE(first.numbering->id, 8);
    QCOMPARE(first.numbering->level, 1);
    const auto *level = model.numbering.level(*first.numbering);
    QVERIFY(level);
    QCOMPARE(level->start, 6);
    QCOMPARE(level->label, u"%1.%2"_s);
    const auto &second = std::get<Paragraph>(model.body.blocks.last());
    QVERIFY(second.numbering.has_value());
    QCOMPARE(second.numbering->id, 0);
    const auto &header = model.sections.first().headers[int(HeaderFooterType::Default)];
    QVERIFY(header);
    QCOMPARE(header->kind, StoryKind::Header);
    QCOMPARE(header->partName, u"word/header1.xml"_s);
    QCOMPARE(std::get<Paragraph>(header->blocks.first()).runs.first().field, PageField::Page);

    PagedEditor editor;
    editor.load(file);
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage unchanged;
    QVERIFY2(readZip(output, unchanged, error), qPrintable(error));
    QCOMPARE(unchanged, parts);
    QVERIFY(editor.replaceText(u"Terms"_s, u"Revised terms"_s));
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage changed;
    QVERIFY2(readZip(output, changed, error), qPrintable(error));
    QCOMPARE(changed.value(numberingPart), parts.value(numberingPart));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    const auto &edited = std::get<Paragraph>(reopened.model().body.blocks.first());
    QCOMPARE(edited.plainText(), u"Revised terms"_s);
    QVERIFY(edited.numbering == first.numbering);
}

void WordRegressionTests::sectionPageGeometry()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto input = directory.filePath(u"sections.docx"_s);
    QString error;
    DocxFile blank;
    PagedEditor editor;
    editor.load(blank);
    QVERIFY2(blank.save(input, editor.document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(input, parts, error), qPrintable(error));
    parts.insert(u"word/document.xml"_s, R"(
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:body>
    <w:p><w:r><w:t>First</w:t></w:r></w:p>
    <w:p><w:pPr><w:sectPr><w:pgSz w:w="11906" w:h="16838"/></w:sectPr></w:pPr></w:p>
    <w:p><w:r><w:t>Landscape</w:t></w:r></w:p>
    <w:sectPr>
      <w:type w:val="oddPage"/>
      <w:pgSz w:w="16838" w:h="11906"/>
      <w:pgMar w:left="720" w:right="720" w:top="720" w:bottom="720"/>
    </w:sectPr>
  </w:body>
</w:document>)");
    QVERIFY2(writeZip(input, parts, error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(input, error), qPrintable(error));
    editor.resize(740, 490);
    editor.setZoom(40);
    editor.load(reopened);
    editor.show();
    QCOMPARE(editor.pageCount(), 3);
    QCOMPARE(editor.viewportPage(), 1);
    QCOMPARE(reopened.sections().size(), 2);
    const auto first = reopened.sections().first().paper;
    const auto last = reopened.sections().last().paper;
    QCOMPARE(first.transposed(), last);

    const auto end = QKeySequence(QKeySequence::MoveToEndOfDocument)[0];
    QTest::keyClick(&editor, end.key(), end.keyboardModifiers());
    QCOMPARE(editor.currentPage(), 3);
    editor.verticalScrollBar()->setValue(editor.verticalScrollBar()->maximum());
    QCOMPARE(editor.viewportPage(), 3);
    const auto landscape = editor.viewport()->grab().toImage();
    const qreal scale = editor.zoom() / 100.0 * editor.logicalDpiX() / 96 * landscape.devicePixelRatio();
    const int y = landscape.height() - qRound(40 * landscape.devicePixelRatio());
    const int inside = qRound((landscape.width() - last.width() * 0.85 * scale) / 2);
    const int outside = qRound((landscape.width() - last.width() * 1.10 * scale) / 2);
    QVERIFY(landscape.pixelColor(inside, y).lightness() > landscape.pixelColor(outside, y).lightness());
    QTest::keyClicks(&editor, " edit");
    QCOMPARE(editor.document().lastBlock().text(), u"Landscape edit"_s);
    QCOMPARE(editor.currentPage(), 3);
    QVERIFY2(reopened.save(input, editor.document(), error), qPrintable(error));
    QVERIFY2(reopened.open(input, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.pageCount(), 3);
    QCOMPARE(editor.document().lastBlock().text(), u"Landscape edit"_s);

    auto &main = parts[u"word/document.xml"_s];
    main.replace("oddPage", "continuous");
    main.replace("<w:pgSz w:w=\"16838\" w:h=\"11906\"/>", "<w:pgSz w:w=\"11906\" w:h=\"16838\"/>");
    main.replace("<w:pgMar w:left=\"720\" w:right=\"720\" w:top=\"720\" w:bottom=\"720\"/>", "");
    QVERIFY2(writeZip(input, parts, error), qPrintable(error));
    QVERIFY2(reopened.open(input, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.pageCount(), 1);
    QTest::keyClick(&editor, end.key(), end.keyboardModifiers());
    QCOMPARE(editor.currentPage(), 1);
}

void WordRegressionTests::wordPageMarginsZoomAndGuides()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto input = directory.filePath(u"页面边界.docx"_s);
    const auto output = directory.filePath(u"保存.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument document;
    blank.populate(document);
    QVERIFY2(blank.save(input, document, error), qPrintable(error));

    ZipPackage parts;
    QVERIFY2(readZip(input, parts, error), qPrintable(error));
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
<w:body>
<w:p><w:r><w:t>Odd page</w:t></w:r></w:p>
<w:p><w:pPr><w:pageBreakBefore/></w:pPr><w:r><w:t>Even page</w:t></w:r></w:p>
<w:sectPr><w:pgSz w:w="14400" w:h="11520"/><w:pgMar w:left="5400" w:right="720" w:top="1440"
w:bottom="1440" w:header="720" w:footer="720" w:gutter="360"/></w:sectPr>
</w:body></w:document>)";
    parts[u"word/_rels/document.xml.rels"_s] = R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings" Target="settings.xml"/>
</Relationships>)";
    parts[u"word/settings.xml"_s] = R"(<w:settings xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
<w:zoom w:percent="75%"/><w:mirrorMargins/>
</w:settings>)";
    QVERIFY2(writeZip(input, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(input, error), qPrintable(error));
    PagedEditor editor;
    editor.resize(1080, 830);
    editor.load(file);
    editor.show();
    QCOMPARE(editor.zoom(), 75);

    QImage metrics(1, 1, QImage::Format_ARGB32_Premultiplied);
    metrics.setDotsPerMeterX(3780);
    metrics.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), metrics);
    const auto &section = file.sections().first();
    QCOMPARE(section.paper, QSizeF(960, 768));
    QCOMPARE(section.margins.left(), 360);
    layout.setSections(file.sections());
    QCOMPARE(layout.pages().size(), 2);
    const auto odd = layout.pages().at(0).body;
    const auto even = layout.pages().at(1).body;
    QCOMPARE(odd, QRectF(384, 96, 528, 576));
    QCOMPARE(even, QRectF(48, 96, 528, 576));
    const int second = editor.document().lastBlock().position();
    const auto caret = layout.locateCursor(second);
    QCOMPARE(caret.page, 1);
    QCOMPARE(caret.rect.left(), even.left());
    QCOMPARE(layout.positionAt(1, caret.rect.topLeft() + QPointF(0, 2), -1), second);

    editor.verticalScrollBar()->setValue(0);
    const auto shown = editor.viewport()->grab().toImage();
    const qreal ratio = shown.devicePixelRatio();
    const qreal scale = 0.75 * editor.logicalDpiX() / 96;
    const int scanY = qRound(42 * ratio);
    int paperPixels = 0;
    for (int x = 0; x < shown.width(); ++x)
        paperPixels += shown.pixelColor(x, scanY) == QColor(Qt::white);
    QVERIFY(qAbs(paperPixels / ratio - section.paper.width() * scale) <= 3);
    const qreal viewLeft = (editor.viewport()->width() - section.paper.width() * scale) / 2;
    const auto cornerVisible = [&](const QImage &image, QPointF corner) {
        const auto point = ((QPointF(viewLeft, 24) + corner * scale) * ratio).toPoint();
        for (int y = point.y() - 4; y <= point.y() + 4; ++y) {
            for (int x = point.x() - 4; x <= point.x() + 4; ++x) {
                if (image.pixelColor(x, y) == QColor(139, 0, 0))
                    return true;
            }
        }
        return false;
    };
    QVERIFY(cornerVisible(shown, odd.topLeft()));
    QVERIFY(cornerVisible(shown, odd.bottomRight()));
    editor.setPageGuidesVisible(false);
    const auto hidden = editor.viewport()->grab().toImage();
    QVERIFY(!cornerVisible(hidden, odd.topLeft()));
    QVERIFY(!cornerVisible(hidden, odd.bottomRight()));

    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage saved;
    QVERIFY2(readZip(output, saved, error), qPrintable(error));
    QCOMPARE(saved, parts);
}

void WordRegressionTests::webSamples()
{
    const auto samplePath = qEnvironmentVariable("WORD_NATIVE_SAMPLE_DIR");
    if (samplePath.isEmpty())
        QSKIP("Set WORD_NATIVE_SAMPLE_DIR to the online editor's DOCX fixture directory.");

    const QDir samples(samplePath);
    const auto names = samples.entryList({u"*.docx"_s}, QDir::Files);
    QVERIFY2(!names.isEmpty(), qPrintable(samplePath));
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    for (const auto &name : names) {
        DocxFile file;
        QString error;
        const auto input = samples.absoluteFilePath(name);
        QVERIFY2(file.open(input, error), qPrintable(name + u" " + error));
        QTextDocument text;
        file.populate(text);
        if (name == u"pages-demo.docx") {
            QCOMPARE(text.pageCount(), 3);
            PagedEditor editor;
            editor.resize(720, 520);
            editor.load(file);
            editor.setZoom(40);
            editor.show();
            const auto &section = file.sections().first();
            QVERIFY(section.footers[0]);
            const auto footer = [&] {
                editor.verticalScrollBar()->setValue(0);
                const qreal scale = 0.4 * editor.logicalDpiX() / 96;
                const int top = int(24 + (section.paper.height() - section.footerDistance - 32) * scale);
                return editor.viewport()->grab(QRect(260, top, 190, 18)).toImage();
            };
            const auto original = footer();
            const auto end = QKeySequence(QKeySequence::MoveToEndOfDocument)[0];
            QTest::keyClick(&editor, end.key(), end.keyboardModifiers());
            editor.insertPageBreak();
            QTest::keyClicks(&editor, "New page");
            QCOMPARE(editor.pageCount(), 4);
            QVERIFY(footer() != original);
            editor.undo();
            editor.undo();
            QCOMPARE(editor.pageCount(), 3);
            QCOMPARE(footer(), original);
        } else if (name == u"shape-demo.docx") {
            int shapes = 0;
            QStringList textBoxes;
            for (const auto &block : file.model().body.blocks) {
                if (const auto *paragraph = std::get_if<Paragraph>(&block)) {
                    for (const auto &run : paragraph->runs) {
                        if (!run.picture || !run.picture->shape)
                            continue;
                        ++shapes;
                        if (const auto &box = run.picture->shape->text)
                            textBoxes.append(box->text);
                    }
                }
            }
            QCOMPARE(shapes, 12);
            QCOMPARE(textBoxes.size(), 3);
            QVERIFY(textBoxes.last().contains(u"两行文本框\n第二行仍然在框内。"));
        } else if (name == u"wrap-demo.docx") {
            int floatingPictures = 0;
            for (const auto &block : file.model().body.blocks) {
                const auto *paragraph = std::get_if<Paragraph>(&block);
                if (!paragraph)
                    continue;
                for (const auto &run : paragraph->runs) {
                    if (run.picture && run.picture->anchor)
                        ++floatingPictures;
                }
            }
            QCOMPARE(floatingPictures, 4);
            QCOMPARE(text.toRawText().count(QChar::ObjectReplacementCharacter), 4);
            QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
            device.setDotsPerMeterX(3780);
            device.setDotsPerMeterY(3780);
            DocumentLayout layout(text, device);
            layout.setSections(file.sections());
            int placed = 0;
            for (const auto &page : layout.pages()) {
                for (const auto &picture : page.pictures) {
                    QVERIFY(picture.rect.intersects(QRectF(QPointF(), page.paper)));
                    ++placed;
                }
            }
            QCOMPARE(placed, 4);
        } else if (name == u"header-demo.docx") {
            PagedEditor editor;
            editor.load(file);
            QCOMPARE(editor.pageCount(), 4);
            const auto &sections = file.sections();
            QCOMPARE(sections.size(), 2);
            QVERIFY(sections.first().differentFirst);
            QVERIFY(sections.first().differentEven);
            QCOMPARE(std::get<Paragraph>(sections.first().headers[1]->blocks.first()).runs.first().text, u"首页页眉"_s);
            QCOMPARE(std::get<Paragraph>(sections.first().headers[2]->blocks.first()).runs.first().text, u"偶数页页眉"_s);
            QCOMPARE(std::get<Paragraph>(sections.first().headers[0]->blocks.at(1)).runs.last().field, PageField::Page);
            QCOMPARE(sections.last().headers[2], sections.first().headers[2]);
            QCOMPARE(sections.last().firstPageNumber, 1);
            QCOMPARE(sections.last().numberFormat, u"lowerRoman"_s);
            DocxFile bands;
            QVERIFY2(bands.open(input, error), qPrintable(error));
            PagedEditor regionEditor;
            regionEditor.load(bands);
            regionEditor.resize(930, 650);
            regionEditor.setZoom(75);
            regionEditor.show();
            auto *regionViewport = regionEditor.viewport();
            const auto &page = bands.sections().first();
            const qreal scale = 0.75 * regionEditor.logicalDpiX() / 96.0;
            const qreal paperLeft = qMax(24.0, (regionViewport->width() - page.paper.width() * scale) / 2);
            const auto headerPoint = QPointF(paperLeft + (page.layoutMargins().left() + 18) * scale,
                                              24 + (page.headerDistance + 6) * scale).toPoint();
            QTimer::singleShot(0, &regionEditor, [&] {
                auto *dialog = regionEditor.findChild<QDialog *>(u"textRegionEditor"_s);
                if (!dialog)
                    return;
                auto *text = dialog->findChild<QTextEdit *>();
                text->selectAll();
                text->insertPlainText(u"独立编辑的首页页眉"_s);
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                buttons->button(QDialogButtonBox::Ok)->click();
            });
            QTest::mouseDClick(regionViewport, Qt::LeftButton, Qt::NoModifier, headerPoint);
            QCOMPARE(std::get<Paragraph>(bands.sections().first().headers[1]->blocks.first()).plainText(),
                     u"独立编辑的首页页眉"_s);
            QTextDocument header, footer;
            const auto headerPart = sections.first().headers[0]->partName;
            const auto footerPart = sections.first().footers[0]->partName;
            QVERIFY(bands.populateEditableBand(headerPart, header));
            QVERIFY(bands.populateEditableBand(footerPart, footer));
            auto headerText = header.find(u"奇数页页眉"_s);
            QVERIFY(headerText.hasSelection());
            headerText.insertText(u"改过的页眉"_s);
            auto footerText = footer.find(u"奇数页"_s);
            QVERIFY(footerText.hasSelection());
            footerText.insertText(u"改过的页脚"_s);
            QVERIFY(bands.updateBand(headerPart, header));
            QVERIFY(bands.updateBand(footerPart, footer));
            QVERIFY(bands.hasBandChanges());
            QTextDocument body;
            bands.populate(body);
            const auto bandsPath = directory.filePath(u"edited-bands.docx"_s);
            QVERIFY2(bands.save(bandsPath, body, error), qPrintable(error));
            DocxFile reopened;
            QVERIFY2(reopened.open(bandsPath, error), qPrintable(error));
            const auto &saved = reopened.sections().first();
            QCOMPARE(std::get<Paragraph>(saved.headers[0]->blocks.first()).plainText(), u"改过的页眉"_s);
            QCOMPARE(std::get<Paragraph>(saved.headers[0]->blocks.at(1)).runs.last().field, PageField::Page);
            const auto &foot = std::get<Paragraph>(saved.footers[0]->blocks.first());
            QVERIFY(foot.plainText().startsWith(u"改过的页脚"));
            QCOMPARE(foot.runs.at(1).field, PageField::Page);
            QCOMPARE(foot.runs.at(3).field, PageField::PageCount);
        }
        auto block = text.firstBlock();
        while (block.isValid() && DocumentBlock::isProtected(block))
            block = block.next();
        QVERIFY2(block.isValid(), qPrintable(name));
        QTextCursor edit(block);
        edit.insertText(u"测试 "_s);

        const QString output = directory.filePath(name);
        QVERIFY2(file.save(output, text, error), qPrintable(name + u" " + error));
        ZipPackage before, after;
        QVERIFY2(readZip(input, before, error), qPrintable(error));
        QVERIFY2(readZip(output, after, error), qPrintable(error));
        const QString mainPart = u"word/document.xml"_s;
        QDomDocument namespaced;
        QVERIFY2(bool(namespaced.setContent(after.value(mainPart), QDomDocument::ParseOption::UseNamespaceProcessing)),
                 qPrintable(name));
        before.remove(mainPart);
        after.remove(mainPart);
        QCOMPARE(before, after);

        DocxFile reopened;
        QVERIFY2(reopened.open(output, error), qPrintable(name + u" " + error));
        QTextDocument result;
        reopened.populate(result);
        QCOMPARE(result.toPlainText(), text.toPlainText());
        qInfo().noquote() << name;
    }
}

int main(int argc, char **argv)
{
    // QTEST_MAIN forces 96 DPI, which hides differences in native Qt layout.
    QApplication application(argc, argv);
    WordRegressionTests tests;
    return QTest::qExec(&tests, argc, argv);
}
#include "WordRegressionTests.moc"
