#include "io/docx/DocxFile.h"
#include "io/doc/DocTable.h"
#include "io/doc/DocXml.h"
#include "io/docx/drawing/EmfPlusRaster.h"
#include "editor/qt/DocumentBlock.h"
#include "ui/window/MainWindow.h"
#include "ui/print/DocumentPrinting.h"
#include "ui/drawing/PicturePositionDialog.h"
#include "editor/PagedEditor.h"
#include "editor/qt/PictureObject.h"
#include "editor/qt/DocumentAdapter.h"
#include "layout/drawing/PictureGeometry.h"
#include "layout/drawing/ShapeGeometry.h"
#include "layout/text/WordFont.h"
#include "ui/ribbon/FontFamilyNames.h"
#include "ui/ribbon/TableGrid.h"
#include "model/style/GalleryStyles.h"
#include "model/table/CellBorders.h"
#include "io/zip/ZipPackage.h"
#include "LegacyDocFixture.h"

#include <QBuffer>
#include <QButtonGroup>
#include <QCheckBox>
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
#include <QFile>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QInputMethodEvent>
#include <QInputDialog>
#include <QLineF>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStyleOptionComboBox>
#include <QTabBar>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTest>
#include <QTextFrame>
#include <QTextEdit>
#include <QTextTable>
#include <QTreeWidget>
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

static QPoint bodyPoint(PagedEditor &editor, const DocxFile &file, QPointF relative)
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto &page = layout.pages().first();
    const qreal scale = editor.zoom() * editor.logicalDpiX() / 9600.0;
    const auto origin = QPointF(qMax(24.0, (editor.viewport()->width() - page.paper.width() * scale) / 2)
                                   - editor.horizontalScrollBar()->value(),
                               24 - editor.verticalScrollBar()->value());
    return (origin + (page.body.topLeft() + relative) * scale).toPoint();
}

static void drawOnPage(PagedEditor &editor, const DocxFile &file, QPointF from, QPointF to)
{
    auto *viewport = editor.viewport();
    const auto start = bodyPoint(editor, file, from);
    const auto end = bodyPoint(editor, file, to);
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, start);
    QMouseEvent move(QEvent::MouseMove, end, viewport->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &move);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, end);
}

class WordRegressionTests : public QObject
{
    Q_OBJECT

private slots:
    void inputAndSave();
    void insertsCoverAndBlankPages();
    void savesInsertionLinksCommentsAndPageBands();
    void reviewsCommentsAndWordCounts();
    void composesCommentsAlongsideDocument();
    void insertsAndUpdatesContents();
    void readsWordContentsControl();
    void insertsNotesCitationsAndBibliography();
    void createsCaptionsAndCrossReferences();
    void tracksAndResolvesTextRevisions();
    void tracksTextInTablesAndShapes();
    void insertsTabInBodyWithOtherFocusableWidgets();
    void editsRunsWithDiscretionaryHyphens();
    void readsAndReopensStrictMeasures();
    void readsThemeTabAndCompatibilityProperties();
    void appliesLineUnitMarginsAndCellEndMark();
    void homeRibbonFormattingAndRoundTrip();
    void homeSortAndTableBorders();
    void opensHomeListGalleries();
    void opensLatestRequestedDocument();
    void importsLegacyWordAndSavesDocx();
    void editsLegacyTextNearSectionAndPageBreaks();
    void editsUnevenLegacyTableRows();
    void importsCenteredLegacyTableBorders();
    void importsLegacyInlinePicture();
    void editsLegacyMetafilePlaceholder();
    void editsBandTextBesidePicture();
    void rejectsInvalidLegacyWord();
    void editsParagraphSettingsAndReopens();
    void laysOutWordParagraphDefaults();
    void laysOutImportedPunctuationSpacing();
    void calibratesMissingEastAsianFontAdvance();
    void fitsJustifiedLineUsingPunctuationWhitespace();
    void keepsWordDefaultSpacingAcrossScripts_data();
    void keepsWordDefaultSpacingAcrossScripts();
    void keepsEmptyParagraphFontSize();
    void opensReadableFontMenus();
    void readsLocalizedFontFamilyNames();
    void showsChineseFontNamesWithoutRenamingDocumentFonts();
    void scrollsRibbonWithoutBottomBar();
    void opensPrintPreviewFromRibbon();
    void printsPageRangesAndExportsMixedPaperSizes();
    void insertsTableFromToolbarAndMenuBar();
    void tableLayoutFollowsSelectionAndSavesProperties();
    void dragsCellBordersAndReopens();
    void findsResizeEdgesOnContinuedTables();
    void insertsAndEditsTableCells();
    void keepsEditableLineAfterInsertedTable();
    void inlinePicturesRoundTrip();
    void insertsAndEditsVectorShapes();
    void paintsPictureWithinTableCell();
    void changesPictureGeometryAndReopens_data();
    void changesPictureGeometryAndReopens();
    void dragsInlinePictureControls();
    void movesBodyPictureAcrossPages();
    void movesInlinePictureBetweenTableCells();
    void movesShapeFromBodyAndFrame();
    void resizesPictureThroughRibbon();
    void formatsAndCompressesPictureThroughRibbon();
    void arrangesPicturesOnPage();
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
    void drawsAndEditsTextBoxInPage();
    void formatsShapeRunsThroughEditor();
    void editsMixedTextAndTableSelections();
    void selectsTextPicturesAndTablesTogether();
    void preservesTablePageBreakOnReopen();
    void editsCrossParagraphBookmarksAndPreservesLeadingPageBreaks();
    void editsHeadingWithLeadingAndInlineBookmarkEnds();
    void editsCaptionsAndLegacyHyperlinks();
    void editsMergedTableOnLandscapePage();
    void editsVerticallyMergedTableOnContinuationPage();
    void insertsAfterTrailingPreviewTable();
    void laysOutCenteredFixedTableAcrossPages();
    void inheritsRowCellMargins();
    void paintsWideTableInsideSectionMargins_data();
    void paintsWideTableInsideSectionMargins();
    void paginatePastedText();
    void scrollsWithWheelAndTrackpad();
    void keepsViewAndSelectionWhenClickingOutsidePaper();
    void statusBarFollowsViewport();
    void navigatesDocumentAndFitsView();
    void dragsRulerAndTogglesViewGrid();
    void findsAndReplacesEditableText();
    void roundTripPreservesComplexContent();
    void rendersEmbeddedObjectPreview();
    void rasterizesEmfPlusWithQt();
    void preservesFloatingCoverTableAndCharacterWidth();
    void sectionPageGeometry();
    void readsDocumentModelBeforeLayout();
    void wordPageMarginsZoomAndGuides();
    void webSamples();
};

void WordRegressionTests::editsRunsWithDiscretionaryHyphens()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"hyphen.docx"_s);
    DocxFile initial;
    PagedEditor editor;
    editor.load(initial);
    QVERIFY2(initial.save(path, editor.document(), error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    package[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
        <w:body><w:p><w:r><w:t>re</w:t><w:softHyphen/><w:t>flow</w:t><w:noBreakHyphen/><w:t>test</w:t><w:cr/><w:t>Z</w:t></w:r></w:p></w:body>
    </w:document>)";
    QVERIFY2(writeZip(path, package, error), qPrintable(error));
    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    QCOMPARE(editor.document().begin().text(), u"re\u00adflow\u2011test\u2028Z"_s);
    QTest::keyClicks(&editor, "X");
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    const auto xml = package.value(u"word/document.xml"_s);
    QVERIFY(xml.contains("<w:softHyphen"));
    QVERIFY(xml.contains("<w:noBreakHyphen"));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    QCOMPARE(editor.document().begin().text(), u"Xre\u00adflow\u2011test\u2028Z"_s);
}

void WordRegressionTests::readsAndReopensStrictMeasures()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"strict.docx"_s);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    parts[u"_rels/.rels"_s] = R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="rId1" Type="http://purl.oclc.org/ooxml/officeDocument/relationships/officeDocument" Target="word/document.xml"/>
</Relationships>)";
    parts[u"word/_rels/document.xml.rels"_s] = R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"/>)";
    parts[u"word/document.xml"_s] = R"(<s:document xmlns:s="http://purl.oclc.org/ooxml/wordprocessingml/main"><s:body>
<s:p><s:pPr><s:spacing s:before="3pt" s:line="12.5pt" s:lineRule="exact"/><s:ind s:start="0.5in"/></s:pPr>
<s:r><s:rPr><s:sz s:val="12pt"/><s:spacing s:val="1.5pt"/></s:rPr><s:t>Strict</s:t></s:r></s:p>
<s:tbl><s:tblPr><s:tblW s:type="pct" s:w="50%"/></s:tblPr><s:tblGrid><s:gridCol s:w="2.54cm"/></s:tblGrid>
<s:tr><s:trPr><s:trHeight s:hRule="exact" s:val="12.5pt"/></s:trPr>
<s:tc><s:tcPr><s:tcMar><s:start s:type="dxa" s:w="0.1in"/></s:tcMar></s:tcPr><s:p/></s:tc>
</s:tr></s:tbl><s:sectPr><s:pgSz s:w="8.5in" s:h="11in"/>
<s:pgMar s:top="-0.25in" s:left="1in" s:bottom="1in" s:right="1in" s:header="0.5in" s:footer="0.5in" s:gutter="0"/>
</s:sectPr></s:body></s:document>)";
    QVERIFY2(writeZip(path, parts, error), qPrintable(error));
    for (int pass = 0; pass < 2; ++pass) {
        QVERIFY2(file.open(path, error), qPrintable(error));
        editor.load(file);
        const auto paragraph = editor.document().firstBlock();
        QCOMPARE(paragraph.text(), pass == 0 ? u"Strict"_s : u"XStrict"_s);
        QCOMPARE(paragraph.blockFormat().leftMargin(), 48.0);
        QCOMPARE(paragraph.blockFormat().topMargin(), 4.0);
        QCOMPARE(paragraph.blockFormat().lineHeight(), 250.0 / 15.0);
        const auto text = paragraph.begin().fragment().charFormat();
        QCOMPARE(text.fontPointSize(), 12.0);
        QCOMPARE(text.fontLetterSpacing(), 2.0);
        QCOMPARE(text.fontLetterSpacingType(), QFont::AbsoluteSpacing);
        QCOMPARE(file.sections().first().paper, QSizeF(816, 1056));
        QCOMPARE(file.sections().first().margins.top(), -24.0);
        const auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
        QVERIFY(table);
        QCOMPARE(table->format().width(), QTextLength(QTextLength::PercentageLength, 50));
        QCOMPARE(table->cellAt(0, 0).format().toTableCellFormat().leftPadding(), 9.6);
        if (pass == 0) {
            QTest::keyClicks(&editor, "X");
            QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
        }
    }
}

void WordRegressionTests::readsThemeTabAndCompatibilityProperties()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"theme-and-compat.docx"_s);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    parts[u"word/_rels/document.xml.rels"_s] = R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="s" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings" Target="../config/settings.xml"/>
<Relationship Id="t" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/theme" Target="../config/theme.xml"/>
</Relationships>)";
    parts[u"config/settings.xml"_s] = R"(<w:settings xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
<w:defaultTabStop w:val="960"/><w:themeFontLang w:val="en-US" w:eastAsia="zh-TW"/><w:decimalSymbol w:val=","/>
</w:settings>)";
    parts[u"config/theme.xml"_s] = R"(<a:theme xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"><a:themeElements><a:fontScheme>
<a:majorFont><a:latin typeface="Theme Latin"/></a:majorFont>
<a:minorFont><a:latin typeface="Minor Latin"/><a:ea typeface=""/><a:font script="Hant" typeface="Theme Hant"/></a:minorFont>
</a:fontScheme></a:themeElements></a:theme>)";
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
 xmlns:mc="http://schemas.openxmlformats.org/markup-compatibility/2006" xmlns:ext="urn:test:extension"
 mc:Ignorable="ext" mc:ProcessContent="ext:wrap"><w:body>
<w:p><w:pPr><w:tabs><w:tab w:val="decimal" w:pos="1500"/></w:tabs></w:pPr>
<w:r><w:rPr><w:rFonts w:ascii="Literal" w:asciiTheme="majorHAnsi" w:eastAsiaTheme="minorEastAsia"/></w:rPr>
<w:tab/><w:t>12,5</w:t></w:r></w:p>
<w:p><mc:AlternateContent><mc:Choice Requires="w ext"><w:r><w:t>wrong</w:t></w:r></mc:Choice>
<mc:Fallback><ext:skip><w:r><w:t>discard</w:t></w:r></ext:skip>
<ext:wrap><w:r><w:t>fallback</w:t></w:r></ext:wrap></mc:Fallback></mc:AlternateContent></w:p>
</w:body></w:document>)";
    QVERIFY2(writeZip(path, parts, error), qPrintable(error));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    const auto paragraph = editor.document().firstBlock();
    const auto style = paragraph.begin().fragment().charFormat();
    QCOMPARE(style.stringProperty(DocumentBlock::LatinFont), u"Theme Latin"_s);
    QCOMPARE(style.stringProperty(DocumentBlock::EastAsianFont), u"Theme Hant"_s);
    QCOMPARE(editor.document().defaultTextOption().tabStopDistance(), 64.0);
    const auto tab = paragraph.blockFormat().tabPositions().first();
    QCOMPARE(tab.type, QTextOption::DelimiterTab);
    QCOMPARE(tab.delimiter, QChar(u','));
    const auto preview = paragraph.next();
    QVERIFY(DocumentBlock::isProtected(preview));
    QVERIFY(preview.text().endsWith(u"fallback"));
    QVERIFY(!preview.text().contains(u"wrong") && !preview.text().contains(u"discard"));
    QTest::keyClicks(&editor, "X");
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    QVERIFY(parts.value(u"word/document.xml"_s).contains("<ext:wrap>"));
    QVERIFY(parts.value(u"config/theme.xml"_s).contains("Theme Hant"));
}

void WordRegressionTests::appliesLineUnitMarginsAndCellEndMark()
{
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"line-unit-table.docx"_s);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    parts[u"word/_rels/document.xml.rels"_s] = R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Id="s" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles" Target="styles.xml"/>
<Relationship Id="x" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings" Target="settings.xml"/>
</Relationships>)";
    parts[u"word/settings.xml"_s] = R"(<w:settings xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
<w:compat><w:doNotUseHTMLParagraphAutoSpacing/></w:compat></w:settings>)";
    parts[u"word/styles.xml"_s] = R"(<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
<w:style w:type="table" w:styleId="Base"><w:tblPr>
<w:tblBorders><w:top w:val="single" w:sz="12" w:color="113355"/></w:tblBorders>
<w:tblCellMar><w:left w:w="120" w:type="dxa"/></w:tblCellMar>
</w:tblPr></w:style><w:style w:type="table" w:styleId="Derived"><w:basedOn w:val="Base"/></w:style>
</w:styles>)";
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>
<w:p><w:r><w:t>anchor</w:t></w:r></w:p>
<w:p><w:pPr><w:spacing w:before="15" w:beforeLines="100" w:after="15" w:afterAutospacing="1" w:line="300" w:lineRule="exact"/></w:pPr><w:r><w:t>before</w:t></w:r></w:p>
<w:p><w:r><w:t>measure automatic space</w:t></w:r></w:p>
<w:tbl><w:tblPr><w:tblStyle w:val="Derived"/><w:tblCellMar><w:right w:w="60" w:type="dxa"/></w:tblCellMar></w:tblPr>
<w:tblGrid><w:gridCol w:w="1800"/></w:tblGrid>
<w:tr><w:tc><w:tcPr><w:hideMark/></w:tcPr><w:p><w:pPr><w:spacing w:line="1500" w:lineRule="exact"/></w:pPr></w:p></w:tc></w:tr>
<w:tr><w:tc><w:p><w:pPr><w:spacing w:line="1500" w:lineRule="exact"/></w:pPr></w:p></w:tc></w:tr>
</w:tbl><w:p><w:r><w:t>after</w:t></w:r></w:p>
<w:sectPr><w:docGrid w:type="lines" w:linePitch="300"/></w:sectPr>
</w:body></w:document>)";
    QVERIFY2(writeZip(path, parts, error), qPrintable(error));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    const auto &body = editor.document();
    const auto *table = qobject_cast<QTextTable *>(body.rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QCOMPARE(file.sections().first().lineGridPitch, 20.0);
    const auto cell = table->cellAt(0, 0).format().toTableCellFormat();
    QCOMPARE(cell.leftPadding(), 8.0);
    QCOMPARE(cell.rightPadding(), 4.0);
    QCOMPARE(cell.topBorder(), 2.0);
    QCOMPARE(cell.topBorderBrush().color(), QColor(u"#113355"_s));
    const auto lineTop = [&] {
        return editor.layoutForPrinting().linesForParagraph(body.firstBlock().next().position()).first().box.top();
    };
    const qreal importedTop = lineTop();
    QTextBlockFormat absolute;
    absolute.setTopMargin(1);
    editor.jumpToText(body.firstBlock().next().position());
    editor.formatParagraph(absolute);
    const auto marginDelta = importedTop - lineTop();
    QVERIFY2(qAbs(marginDelta - 19) < 0.1, qPrintable(QString::number(marginDelta)));
    QVERIFY(body.firstBlock().next().blockFormat().boolProperty(DocumentBlock::FixedAutoSpacing));
    QVERIFY(body.firstBlock().next().blockFormat().boolProperty(DocumentBlock::AfterAutoSpacing));
    const auto trailingTop = [&] {
        return editor.layoutForPrinting().linesForParagraph(body.firstBlock().next().next().position()).first().box.top();
    };
    const auto withAutoSpacing = trailingTop();
    QTextBlockFormat after;
    after.setBottomMargin(1);
    editor.formatParagraph(after);
    const qreal afterDelta = withAutoSpacing - trailingTop();
    QVERIFY2(qAbs(afterDelta - (10 * 96.0 / 72 - 1)) < 0.2, qPrintable(QString::number(afterDelta)));
    const auto lines = editor.layoutForPrinting().linesForParagraph(body.lastBlock().position());
    QVERIFY(!lines.isEmpty());
    const auto distance = lines.first().box.top() - trailingTop();
    QVERIFY2(distance < 185, qPrintable(QString::number(distance)));
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    const auto xml = parts.value(u"word/document.xml"_s);
    QVERIFY(xml.contains("w:beforeLines=\"0\""));
    QVERIFY(xml.contains("<w:hideMark"));
    QVERIFY(xml.contains("w:afterAutospacing=\"0\""));
    QVERIFY(parts.value(u"word/settings.xml"_s).contains("doNotUseHTMLParagraphAutoSpacing"));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    QCOMPARE(editor.document().firstBlock().next().blockFormat().intProperty(DocumentBlock::BeforeSpacingLines), 0);
}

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

void WordRegressionTests::importsLegacyWordAndSavesDocx()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto source = directory.filePath(u"混排.doc"_s);
    const auto bytes = legacyDocFixture();
    QFile input(source);
    QVERIFY(input.open(QIODevice::WriteOnly));
    QCOMPARE(input.write(bytes), bytes.size());
    input.close();

    MainWindow window;
    window.openPath(source);
    auto *editor = window.findChild<PagedEditor *>();
    QVERIFY(editor);
    QTRY_COMPARE(editor->document().toPlainText(), u"Hi\t江西\n正文"_s);
    QCOMPARE(window.windowFilePath(), source);
    QVERIFY(editor->document().find(u"江西"_s).charFormat().fontWeight() >= QFont::Bold);

    DocxFile imported;
    QString error;
    QVERIFY2(imported.open(source, error), qPrintable(error));
    QVERIFY(imported.isLegacyImport());
    QTextDocument text;
    imported.populate(text);
    QTextCursor cursor(&text);
    cursor.movePosition(QTextCursor::End);
    cursor.insertText(u"已编辑"_s);
    QVERIFY(!imported.save(source, text, error));
    QVERIFY(input.open(QIODevice::ReadOnly));
    QCOMPARE(input.readAll(), bytes);
    const auto target = directory.filePath(u"混排.docx"_s);
    QVERIFY2(imported.save(target, text, error), qPrintable(error));
    DocxFile roundTrip;
    QVERIFY2(roundTrip.open(target, error), qPrintable(error));
    QVERIFY(!roundTrip.isLegacyImport());
    roundTrip.populate(text);
    QCOMPARE(text.toPlainText(), u"Hi\t江西\n正文已编辑"_s);
    QVERIFY(text.find(u"江西"_s).charFormat().fontWeight() >= QFont::Bold);

    const bool usedNativeDialogs = !QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs);
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    const auto restore = qScopeGuard([&] {
        QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs, !usedNativeDialogs);
    });
    auto *save = window.menuBar()->actions().first()->menu()->actions().at(2);
    QCOMPARE(save->text(), u"保存"_s);
    bool offeredDocx = false;
    QTimer saver;
    connect(&saver, &QTimer::timeout, &window, [&] {
        if (auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget())) {
            offeredDocx = dialog->selectedFiles().value(0).endsWith(u"混排.docx");
            dialog->setDirectory(directory.path());
            if (auto *name = dialog->findChild<QLineEdit *>(u"fileNameEdit"_s))
                name->setText(u"编辑副本.doc"_s);
            QMetaObject::invokeMethod(dialog, "accept", Qt::QueuedConnection);
            saver.stop();
        }
    });
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &window, [] {
        if (auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
            dialog->reject();
    });
    saver.start(20);
    timeout.start(2000);
    save->trigger();
    QVERIFY(offeredDocx);
    const auto savedPath = directory.filePath(u"编辑副本.docx"_s);
    QCOMPARE(window.windowFilePath(), savedPath);
    QVERIFY(roundTrip.open(savedPath, error));
    QVERIFY(!QFile::exists(directory.filePath(u"编辑副本.doc"_s)));
}

void WordRegressionTests::editsLegacyTextNearSectionAndPageBreaks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto bytes = legacyDocFixture(false, false, {}, LegacyDocLayout::PageAndSectionBreaks);
    QFile source(directory.filePath(u"sections.doc"_s));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(bytes), bytes.size());
    source.close();

    DocxFile file;
    QString error;
    QVERIFY2(file.open(source.fileName(), error), qPrintable(error));
    QCOMPARE(file.sections().size(), 2);
    PagedEditor editor;
    editor.load(file);
    for (const auto label : {u"江西", u"正文", u"续写"}) {
        QVERIFY(editor.findText(QString(label)));
        QVERIFY(editor.canEdit());
        QTest::keyClicks(&editor, "edited");
    }
    const auto nextPage = editor.document().lastBlock();
    QVERIFY(nextPage.blockFormat().pageBreakPolicy().testFlag(QTextFormat::PageBreak_AlwaysBefore));
    const auto output = directory.filePath(u"sections.docx"_s);
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    DocxFile restored;
    QVERIFY2(restored.open(output, error), qPrintable(error));
    QCOMPARE(restored.sections().size(), 2);
    editor.load(restored);
    QCOMPARE(editor.document().toPlainText().count(u"edited"_s), 3);
    QVERIFY(editor.document().lastBlock().blockFormat().pageBreakPolicy().testFlag(QTextFormat::PageBreak_AlwaysBefore));
}

void WordRegressionTests::editsUnevenLegacyTableRows()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    const auto path = directory.filePath(u"uneven-rows.docx"_s);
    QVERIFY2(blank.save(path, empty, error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));

    auto xml = LegacyDoc::wordPart(u"document", true);
    auto body = LegacyDoc::wordElement(xml.documentElement(), u"body");
    LegacyDoc::DocTable table(body);
    const QByteArray keep(1, 1);
    QByteArray fixed(2, Qt::Uninitialized);
    qToLittleEndian(qint16(-720), fixed.data());
    const auto cell = [&](const QString &value) {
        auto p = LegacyDoc::wordElement(table.activeCell(), u"p");
        auto r = LegacyDoc::wordElement(p, u"r");
        LegacyDoc::wordElement(r, u"t").appendChild(xml.createTextNode(value));
        table.endCell();
    };
    cell(u"第一列"_s);
    cell(u"第二列"_s);
    table.endRow({});
    cell(u"短行"_s);
    table.endRow({{0x3403, keep}, {0x9407, fixed}});
    table.finish();
    LegacyDoc::wordElement(body, u"sectPr");
    package.insert(u"word/document.xml"_s, xml.toByteArray(-1));
    QVERIFY2(writeZip(path, package, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    auto *frame = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(frame);
    QCOMPARE(frame->rows(), 2);
    QCOMPARE(frame->columns(), 2);
    editor.setFocus();
    QVERIFY(editor.findText(u"短行"_s));
    QVERIFY(editor.canEdit());
    QTest::keyClicks(&editor, "editable");
    const auto output = directory.filePath(u"edited.docx"_s);
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor.load(reopened);
    QVERIFY(editor.findText(u"editable"_s));
    QVERIFY(editor.canEdit());
}

void WordRegressionTests::importsCenteredLegacyTableBorders()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"legacy-table.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    QVERIFY2(blank.save(path, empty, error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));

    auto xml = LegacyDoc::wordPart(u"document", true);
    auto body = LegacyDoc::wordElement(xml.documentElement(), u"body");
    LegacyDoc::DocTable table(body);
    // Two columns measuring 4000 and 5500 twips with no first-row TC80 border overrides.
    const QByteArray definition = QByteArray::fromHex("020000a00f1c25") + QByteArray(40, 0);
    auto secondDefinition = definition;
    // An explicit nil outer-left border in the second row's first TC80.
    secondDefinition.replace(15, 4, QByteArray::fromHex("ffffffff"));
    const auto left = QByteArray::fromHex("0000");
    const auto center = QByteArray::fromHex("0100");
    const auto autoWidth = QByteArray::fromHex("010000");
    const auto tableBorders = QByteArray::fromHex("000000ff06010000").repeated(6);
    const auto margins = QByteArray::fromHex("00010a031c00");
    const auto rowMargins = QByteArray::fromHex("00010a036c00");
    // Explicitly remove the right border of the second cell.
    const auto noRight = QByteArray::fromHex("01020800000000ffffffff");
    table.endRow({{0xd608, definition}, {0x5400, left}, {0x548a, center}, {0xf614, autoWidth},
                  {0xd613, tableBorders}, {0xd634, margins}});
    table.endRow({{0xd608, secondDefinition}, {0xd62f, noRight}, {0xd634, rowMargins}});
    table.finish();
    LegacyDoc::wordElement(body, u"sectPr");
    const auto imported = body.firstChildElement(u"w:tbl"_s).firstChildElement(u"w:tblPr"_s);
    QCOMPARE(imported.firstChildElement(u"w:tblW"_s).attribute(u"w:type"_s), u"auto"_s);
    package.insert(u"word/document.xml"_s, xml.toByteArray(-1));
    QVERIFY2(writeZip(path, package, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    auto *frame = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(frame);
    QCOMPARE(frame->format().alignment(), Qt::AlignHCenter);
    const auto width = frame->format().width();
    QCOMPARE(width.type(), QTextLength::FixedLength);
    QVERIFY(qAbs(width.rawValue() - 9500.0 / 15) < 0.01);
    const auto widths = frame->format().columnWidthConstraints();
    QCOMPARE(widths.size(), 2);
    QCOMPARE(widths.first().type(), QTextLength::PercentageLength);
    QVERIFY(qAbs(widths.first().rawValue() - 100.0 * 4000 / 9500) < 0.01);
    const auto first = frame->cellAt(0, 0).format().toTableCellFormat();
    QCOMPARE(first.leftBorderStyle(), QTextFrameFormat::BorderStyle_Solid);
    QCOMPARE(first.rightBorderStyle(), QTextFrameFormat::BorderStyle_Solid);
    QVERIFY(qAbs(first.leftPadding() - 28.0 / 15) < 0.01);
    const auto lastLeft = frame->cellAt(1, 0).format().toTableCellFormat();
    const auto lastRight = frame->cellAt(1, 1).format().toTableCellFormat();
    QCOMPARE(lastLeft.leftBorderStyle(), QTextFrameFormat::BorderStyle_None);
    QCOMPARE(lastRight.rightBorderStyle(), QTextFrameFormat::BorderStyle_None);
    QCOMPARE(lastRight.bottomBorderStyle(), QTextFrameFormat::BorderStyle_Solid);
    QVERIFY(qAbs(lastLeft.leftPadding() - 108.0 / 15) < 0.01);
}

void WordRegressionTests::rejectsInvalidLegacyWord()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    DocxFile file;
    QString error;
    for (const bool encrypted : {true, false}) {
        QFile input(directory.filePath(encrypted ? u"encrypted.doc"_s : u"cycle.doc"_s));
        const auto bytes = legacyDocFixture(encrypted, !encrypted);
        QVERIFY(input.open(QIODevice::WriteOnly));
        QCOMPARE(input.write(bytes), bytes.size());
        input.close();
        QVERIFY(!file.open(input.fileName(), error));
        QVERIFY(error.contains(encrypted ? u"加密" : u"循环"));
        QVERIFY(!file.isLegacyImport());
    }
}

void WordRegressionTests::importsLegacyInlinePicture()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QImage raster(16, 8, QImage::Format_RGB32);
    raster.fill(QColor(u"#2184ac"_s));
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(raster.save(&buffer, "PNG"));
    const auto bytes = legacyDocFixture(false, false, png);
    QFile source(directory.filePath(u"picture.doc"_s));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(bytes), bytes.size());
    source.close();

    DocxFile file;
    QString error;
    QVERIFY2(file.open(source.fileName(), error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    const auto drawings = editor.drawingEntries();
    QCOMPARE(drawings.size(), 1);
    QVERIFY(drawings.first().editable);
    QCOMPARE(drawings.first().drawing->size, QSizeF(96, 48));
    QCOMPARE(drawings.first().drawing->image.pixels().pixelColor(5, 3), raster.pixelColor(5, 3));
    const auto output = directory.filePath(u"picture.docx"_s);
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(output, package, error), qPrintable(error));
    QCOMPARE(package.value(u"word/media/image1.png"_s), png);
}

void WordRegressionTests::editsLegacyMetafilePlaceholder()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QByteArray emf(108, '\0');
    const auto set = [&](int at, quint32 value) { qToLittleEndian(value, emf.data() + at); };
    set(0, 1);
    set(4, 88);
    set(40, 0x464d4520);
    set(48, emf.size());
    set(52, 2);
    set(88, 14);
    set(92, 20);
    const auto bytes = legacyDocFixture(false, false, emf);
    QFile source(directory.filePath(u"metafile.doc"_s));
    QVERIFY(source.open(QIODevice::WriteOnly));
    QCOMPARE(source.write(bytes), bytes.size());
    source.close();

    DocxFile file;
    QString error;
    QVERIFY2(file.open(source.fileName(), error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    QVERIFY(!DocumentBlock::isProtected(editor.document().firstBlock()));
    const auto pictures = editor.drawingEntries();
    QCOMPARE(pictures.size(), 1);
    QVERIFY(pictures.first().editable);
    QVERIFY(pictures.first().drawing->image.hasOnlyPlaceholder());
    editor.selectDrawingFromPane(pictures.first().position);
    editor.setPictureSize(QSizeF(144, 72), true);
    editor.transformPicture(PictureTransform::RotateRight);
    QVERIFY(!editor.compressPicture());
    QVERIFY(!editor.removePictureBackground());
    const auto edited = editor.selectedPicture();
    QVERIFY(edited && edited->rotation == 90.0);
    QTextCursor cursor(&editor.document());
    cursor.movePosition(QTextCursor::End);
    cursor.insertBlock();
    PictureObject::insert(cursor, edited, {});

    const auto output = directory.filePath(u"metafile.docx"_s);
    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    ZipPackage saved;
    QVERIFY2(readZip(output, saved, error), qPrintable(error));
    QCOMPARE(saved.value(u"word/media/image1.emf"_s), emf);
    QCOMPARE(saved.value(u"word/media/humpk-picture-1.emf"_s), emf);
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.drawingEntries().size(), 2);
    for (const auto &drawing : editor.drawingEntries()) {
        QVERIFY(drawing.editable);
        QCOMPARE(drawing.drawing->size, QSizeF(144, 72));
        QCOMPARE(drawing.drawing->rotation, 90.0);
    }
}

void WordRegressionTests::editsBandTextBesidePicture()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    const auto path = directory.filePath(u"band-picture.docx"_s);
    QVERIFY2(blank.save(path, empty, error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    QImage image(12, 10, QImage::Format_ARGB32);
    image.fill(QColor(u"#236492"_s));
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "PNG"));

    const auto part = u"word/logo-header.xml"_s;
    package.insert(part, R"(<w:hdr xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
        xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"
        xmlns:wp="http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"
        xmlns:a="http://schemas.openxmlformats.org/drawingml/2006/main"
        xmlns:pic="http://schemas.openxmlformats.org/drawingml/2006/picture">
      <w:p><w:r><w:drawing><wp:inline><wp:extent cx="114300" cy="95250"/><wp:docPr id="1" name="Logo"/>
        <a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture"><pic:pic>
          <pic:nvPicPr><pic:cNvPr id="0" name="Logo"/><pic:cNvPicPr/></pic:nvPicPr>
          <pic:blipFill><a:blip r:embed="rId1"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>
          <pic:spPr><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr>
        </pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r>
        <w:r><w:t>正文标题</w:t></w:r>
        <w:fldSimple w:instr="PAGE"><w:r><w:t>1</w:t></w:r></w:fldSimple>
      </w:p></w:hdr>)");
    package.insert(u"word/_rels/logo-header.xml.rels"_s, R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
      <Relationship Id="rId1" Target="media/logo.png" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image"/>
    </Relationships>)");
    package.insert(u"word/media/logo.png"_s, png);
    const auto appendXml = [&](const QString &name, QByteArray tag, QByteArray child) {
        auto bytes = package.value(name);
        const auto position = bytes.lastIndexOf(tag);
        if (position < 0)
            return false;
        bytes.insert(position, child);
        package.insert(name, bytes);
        return true;
    };
    QVERIFY(appendXml(u"word/_rels/document.xml.rels"_s, "</Relationships>",
                      R"(<Relationship Id="rIdLogo" Target="logo-header.xml" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/header"/>)"));
    QVERIFY(appendXml(u"[Content_Types].xml"_s, "</Types>",
                      R"(<Default Extension="png" ContentType="image/png"/><Override PartName="/word/logo-header.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.header+xml"/>)"));
    const auto mainPart = u"word/document.xml"_s;
    QDomDocument xml;
    QVERIFY(bool(xml.setContent(package.value(mainPart))));
    auto section = xml.documentElement().elementsByTagName(u"w:sectPr"_s).at(0);
    QVERIFY(!section.isNull());
    auto reference = xml.createElement(u"w:headerReference"_s);
    reference.setAttribute(u"w:type"_s, u"default"_s);
    reference.setAttribute(u"xmlns:r"_s, QString(LegacyDoc::RelationshipNamespace));
    reference.setAttribute(u"r:id"_s, u"rIdLogo"_s);
    section.insertBefore(reference, section.firstChild());
    package.insert(mainPart, xml.toByteArray(-1));
    QVERIFY2(writeZip(path, package, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    QTextDocument header;
    QVERIFY(file.populateEditableBand(part, header));
    auto cursor = header.find(u"正文标题"_s);
    QVERIFY(!cursor.isNull());
    cursor.insertText(u"已修改页眉"_s);
    QVERIFY(file.updateBand(part, header));
    auto band = file.sections().first().headers[0];
    QVERIFY(band);
    const auto &runs = std::get<Paragraph>(band->blocks.first()).runs;
    QVERIFY(std::ranges::any_of(runs, [](const Run &run) { return run.picture != nullptr; }));
    file.populate(empty);
    const auto copy = directory.filePath(u"edited-band.docx"_s);
    QVERIFY2(file.save(copy, empty, error), qPrintable(error));
    QVERIFY2(readZip(copy, package, error), qPrintable(error));
    QCOMPARE(package.value(u"word/media/logo.png"_s), png);
    QVERIFY(package.value(part).contains(QStringLiteral("已修改页眉").toUtf8()));
    QVERIFY(package.value(part).contains("fldSimple"));
    QVERIFY(package.value(part).contains("r:embed=\"rId1\""));
}

void WordRegressionTests::insertsCoverAndBlankPages()
{
    MainWindow window;
    window.resize(1080, 760);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    DocxFile file;
    editor->load(file);
    tabs->setCurrentIndex(1);
    const auto ribbonButton = [&](QStringView name) {
        for (auto *button : window.findChildren<QToolButton *>()) {
            if (button->isVisible() && button->accessibleName() == name)
                return button;
        }
        return static_cast<QToolButton *>(nullptr);
    };
    auto *cover = ribbonButton(u"封面");
    auto *blank = ribbonButton(u"空白页");
    QVERIFY(cover && cover->isEnabled() && cover->menu());
    QVERIFY(blank && blank->isEnabled());
    QTest::keyClicks(editor, "LeftRight");
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(editor, Qt::Key_Left);
    blank->defaultAction()->trigger();
    QCOMPARE(editor->pageCount(), 3);
    QCOMPARE(editor->document().toPlainText(), u"Left\n\nRight"_s);

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto blankPath = folder.filePath(u"blank.docx"_s);
    QVERIFY2(file.save(blankPath, editor->document(), error), qPrintable(error));
    DocxFile blankFile;
    QVERIFY2(blankFile.open(blankPath, error), qPrintable(error));
    PagedEditor reopenedBlank;
    reopenedBlank.load(blankFile);
    QCOMPARE(reopenedBlank.pageCount(), 3);
    editor->undo();
    QCOMPARE(editor->pageCount(), 1);
    QCOMPARE(editor->document().toPlainText(), u"LeftRight"_s);

    QTest::mouseClick(cover, Qt::LeftButton);
    QTRY_VERIFY(cover->menu()->isVisible());
    QToolButton *tide = nullptr;
    for (auto *button : cover->menu()->findChildren<QToolButton *>()) {
        if (button->accessibleName() == u"潮汐")
            tide = button;
    }
    QVERIFY(tide);
    QTest::mouseClick(tide, Qt::LeftButton);
    QVERIFY(!cover->menu()->isVisible());
    QCOMPARE(editor->coverTemplate(), u"tide"_s);
    QCOMPARE(editor->selectedText(), u"文档标题"_s);
    QTest::keyClicks(editor, "The title");
    editor->insertCover(u"clarity");
    QCOMPARE(editor->coverTemplate(), u"clarity"_s);
    QCOMPARE(editor->selectedText(), u"The title"_s);
    QCOMPARE(editor->pageCount(), 2);
    const auto path = folder.filePath(u"cover.docx"_s);
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor->load(reopened);
    QCOMPARE(editor->coverTemplate(), u"clarity"_s);
    QVERIFY(editor->document().toPlainText().contains(u"The title"));
    editor->insertCover({});
    QCOMPARE(editor->document().toPlainText(), u"LeftRight"_s);
    QCOMPARE(editor->pageCount(), 1);
    editor->undo();
    QCOMPARE(editor->coverTemplate(), u"clarity"_s);
}

void WordRegressionTests::savesInsertionLinksCommentsAndPageBands()
{
    MainWindow window;
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    DocxFile file;
    editor->load(file);
    tabs->setCurrentIndex(1);
    const auto ribbonButton = [&](QStringView name) {
        for (auto *button : window.findChildren<QToolButton *>()) {
            if (button->isVisible() && button->accessibleName() == name)
                return button;
        }
        return static_cast<QToolButton *>(nullptr);
    };
    QTest::keyClicks(editor, "First Target Last");
    QVERIFY(editor->findText(u"Target"_s));
    auto *link = ribbonButton(u"链接");
    auto *comment = ribbonButton(u"批注");
    auto *header = ribbonButton(u"页眉");
    auto *number = ribbonButton(u"页码");
    QVERIFY(link && link->menu() && comment && comment->menu() && header && number && number->menu());
    QTimer::singleShot(0, editor, [editor] {
        auto *dialog = editor->findChild<QInputDialog *>();
        QVERIFY(dialog);
        dialog->setTextValue(u"https://example.com/report"_s);
        dialog->accept();
    });
    link->menu()->actions().first()->trigger();
    QVERIFY(editor->hasHyperlink());
    QVERIFY(editor->findText(u"Target"_s));
    comment->menu()->actions().first()->trigger();
    auto *draft = window.findChild<QPlainTextEdit *>(u"reviewCommentDraftText"_s);
    auto *submit = window.findChild<QPushButton *>(u"reviewCommentDraftSubmit"_s);
    QVERIFY(draft && draft->isVisible() && submit && !submit->isEnabled());
    QVERIFY(!QApplication::activeModalWidget());
    QCOMPARE(file.comments().size(), 0);
    draft->setPlainText(u"这是批注\n第二行"_s);
    QTest::mouseClick(submit, Qt::LeftButton);
    QVERIFY(!draft->isVisible());
    QCOMPARE(file.comments().size(), 1);
    const auto countMarks = [&] {
        const auto paragraph = DocumentAdapter::captureParagraph(editor->document().firstBlock());
        return std::ranges::count_if(paragraph.runs, [](const auto &run) {
            return run.format.hasProperty(DocumentBlock::CommentIds);
        });
    };
    QCOMPARE(countMarks(), 1);
    editor->undo();
    QCOMPARE(countMarks(), 0);
    editor->redo();
    QCOMPARE(countMarks(), 1);

    QTimer::singleShot(0, editor, [editor] {
        auto *dialog = editor->findChild<QDialog *>(u"textRegionEditor"_s);
        QVERIFY(dialog);
        auto *input = dialog->findChild<QTextEdit *>();
        QVERIFY(input);
        input->insertPlainText(u"原生页眉"_s);
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        QVERIFY(buttons);
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    header->defaultAction()->trigger();
    QVERIFY(file.sections().first().headers[0]);
    number->menu()->actions().last()->trigger();
    QVERIFY(file.sections().first().footers[0]);
    number->menu()->actions().last()->trigger();
    QCOMPARE(file.sections().first().footers[0]->blocks.size(), 1);

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto path = folder.filePath(u"insertion.docx"_s);
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    QVERIFY(reopened.sections().first().headers[0] && reopened.sections().first().footers[0]);
    const auto &headerText = std::get<Paragraph>(reopened.sections().first().headers[0]->blocks.first());
    QCOMPARE(headerText.runs.first().text, u"原生页眉"_s);
    const auto &footerText = std::get<Paragraph>(reopened.sections().first().footers[0]->blocks.first());
    QCOMPARE(footerText.runs.first().field, PageField::Page);
    QCOMPARE(reopened.comments().first(), u"这是批注\n第二行"_s);
    editor->load(reopened);
    QVERIFY(editor->findText(u"Target"_s));
    QVERIFY(editor->canComment() && editor->hasHyperlink());
    QCOMPARE(countMarks(), 1);
}
void WordRegressionTests::reviewsCommentsAndWordCounts()
{
    MainWindow window;
    window.show();
    DocxFile file;
    auto *editor = window.findChild<PagedEditor *>();
    auto *pane = window.findChild<QWidget *>(u"reviewCommentsPane"_s);
    auto *notes = window.findChild<QListWidget *>(u"reviewCommentsList"_s);
    auto *next = window.findChild<QAction *>(u"reviewNextComment"_s);
    auto *previous = window.findChild<QAction *>(u"reviewPreviousComment"_s);
    auto *remove = window.findChild<QAction *>(u"reviewDeleteComment"_s);
    auto *show = window.findChild<QAction *>(u"reviewShowComments"_s);
    auto *count = window.findChild<QAction *>(u"reviewWordCount"_s);
    QVERIFY(editor && pane && notes && next && previous && remove && show && count);
    editor->load(file);

    QInputMethodEvent body;
    body.setCommitString(u"Hello 中英 can't 😀"_s);
    QApplication::sendEvent(editor, &body);
    const auto stats = editor->documentStatistics();
    QCOMPARE(stats.words, 4);
    QCOMPARE(stats.characters, 13);
    QCOMPARE(stats.charactersWithSpaces, 16);
    QCOMPARE(stats.paragraphs, 1);
    QTimer::singleShot(0, &window, [&window] {
        auto *dialog = window.findChild<QDialog *>(u"reviewWordCountDialog"_s);
        if (!dialog || !dialog->isVisible())
            return;
        auto *words = dialog->findChild<QLabel *>(u"reviewStatsWords"_s);
        auto *characters = dialog->findChild<QLabel *>(u"reviewStatsCharactersWithSpaces"_s);
        dialog->reject();
        QVERIFY(words && characters);
        QCOMPARE(words->text(), u"4"_s);
        QCOMPARE(characters->text(), u"16"_s);
    });
    count->trigger();

    QVERIFY(editor->findText(u"Hello"_s));
    QVERIFY(editor->addComment(u"第一条"_s));
    QVERIFY(editor->findText(u"中英"_s));
    QVERIFY(editor->addComment(u"第二条"_s));
    QTRY_COMPARE(notes->count(), 2);
    QVERIFY(pane->isVisible() && show->isChecked());
    show->trigger();
    QVERIFY(!pane->isVisible());
    QTRY_VERIFY(previous->isEnabled() && next->isEnabled());
    previous->trigger();
    QVERIFY(pane->isVisible());
    QCOMPARE(editor->selectedText(), u"Hello"_s);
    next->trigger();
    QCOMPARE(editor->selectedText(), u"中英"_s);

    QTemporaryDir folder;
    QString error;
    const auto initial = folder.filePath(u"comments.docx"_s);
    QVERIFY2(file.save(initial, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(initial, error), qPrintable(error));
    editor->load(reopened);
    QVERIFY(editor->findText(u"中英"_s));
    QTRY_VERIFY(remove->isEnabled());
    remove->trigger();
    QVERIFY(editor->reviewComments().size() == 1);
    editor->undo();
    QCOMPARE(editor->reviewComments().size(), 2);
    editor->redo();
    QCOMPARE(editor->reviewComments().size(), 1);
    const auto updated = folder.filePath(u"comments-deleted.docx"_s);
    QVERIFY2(reopened.save(updated, editor->document(), error), qPrintable(error));
    DocxFile saved;
    QVERIFY2(saved.open(updated, error), qPrintable(error));
    editor->load(saved);
    QCOMPARE(saved.comments().size(), 1);
    QCOMPARE(saved.comments().first(), u"第一条"_s);
    QCOMPARE(editor->document().toPlainText(), u"Hello 中英 can't 😀"_s);
}

void WordRegressionTests::composesCommentsAlongsideDocument()
{
    MainWindow window;
    window.resize(1140, 790);
    window.show();
    DocxFile file;
    auto *editor = window.findChild<PagedEditor *>();
    auto *pane = window.findChild<QWidget *>(u"reviewCommentsPane"_s);
    auto *card = window.findChild<QWidget *>(u"reviewCommentDraft"_s);
    auto *draft = window.findChild<QPlainTextEdit *>(u"reviewCommentDraftText"_s);
    auto *submit = window.findChild<QPushButton *>(u"reviewCommentDraftSubmit"_s);
    auto *error = window.findChild<QLabel *>(u"reviewCommentDraftError"_s);
    auto *newComment = window.findChild<QAction *>(u"reviewNewComment"_s);
    QVERIFY(editor && pane && card && draft && submit && error && newComment);
    editor->load(file);
    QTextCursor text(&editor->document());
    for (int i = 0; i < 7; ++i) {
        text.insertText(u"Leading paragraph"_s);
        text.insertBlock();
    }
    text.insertText(u"Anchor and Other"_s);
    QVERIFY(editor->findText(u"Anchor"_s));
    newComment->trigger();
    QTRY_VERIFY(card->isVisible() && draft->hasFocus());
    QVERIFY(!QApplication::activeModalWidget());
    QVERIFY(pane->geometry().left() > 0);
    const int position = editor->Editor::cursor().selectionStart();
    const auto textY = [&] {
        return editor->viewport()->mapToGlobal(QPoint(0, qRound(editor->viewYForPosition(position)))).y();
    };
    const auto cardY = [&] { return card->mapToGlobal(QPoint(0, 0)).y(); };
    const auto positions = [&] {
        return u"Draft card y = %1, anchor y = %2, pane height = %3"_s.arg(cardY()).arg(textY()).arg(pane->height());
    };
    QTRY_VERIFY2_WITH_TIMEOUT(qAbs(cardY() - textY()) <= 7, qPrintable(positions()), 2000);
    editor->verticalScrollBar()->setValue(editor->verticalScrollBar()->value() + 42);
    QTRY_VERIFY2_WITH_TIMEOUT(qAbs(cardY() - textY()) <= 7, qPrintable(positions()), 2000);

    QInputMethodEvent input;
    input.setCommitString(u"改为下一版"_s);
    QApplication::sendEvent(draft, &input);
    QCOMPARE(draft->toPlainText(), u"改为下一版"_s);
    QVERIFY(submit->isEnabled());
    QCOMPARE(file.comments().size(), 0);

    QTextCursor before(&editor->document());
    before.insertText(u"New "_s);
    QVERIFY(editor->findText(u"Other"_s));
    newComment->trigger();
    QCOMPARE(draft->toPlainText(), u"改为下一版"_s);
    QTest::keyClick(draft, Qt::Key_Return, Qt::ControlModifier);
    QTRY_VERIFY(!card->isVisible());
    QCOMPARE(file.comments().first(), u"改为下一版"_s);
    QCOMPARE(editor->selectedText(), u"Anchor"_s);

    QVERIFY(editor->findText(u"Other"_s));
    newComment->trigger();
    draft->setPlainText(u"取消的批注"_s);
    QTest::keyClick(draft, Qt::Key_Escape);
    QVERIFY(!card->isVisible());
    QCOMPARE(file.comments().size(), 1);

    QVERIFY(editor->findText(u"Other"_s));
    auto removed = editor->commentRange();
    newComment->trigger();
    draft->setPlainText(u"待提交"_s);
    removed.removeSelectedText();
    QTest::mouseClick(submit, Qt::LeftButton);
    QVERIFY(card->isVisible() && error->isVisible());
    QCOMPARE(draft->toPlainText(), u"待提交"_s);
    QCOMPARE(file.comments().size(), 1);
}

void WordRegressionTests::insertsAndUpdatesContents()
{
    MainWindow window;
    window.resize(1100, 790);
    window.show();
    DocxFile file;
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    auto *outline = window.findChild<QComboBox *>(u"referenceOutlineLevel"_s);
    auto *contents = window.findChild<QAction *>(u"referenceContents"_s);
    auto *update = window.findChild<QAction *>(u"referenceUpdateContents"_s);
    QVERIFY(editor && tabs && outline && contents && update);
    editor->load(file);
    tabs->setCurrentIndex(2);
    QVERIFY(outline->isVisible() && outline->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(outline, "activated", Q_ARG(int, 1)));
    QCOMPARE(editor->outlineLevel(), 1);
    QTextCursor text(&editor->document());
    text.insertText(u"First heading"_s);
    text.insertBlock(QTextBlockFormat{});
    text.insertText(u"Body content"_s);
    QTextBlockFormat levelTwo;
    levelTwo.setHeadingLevel(2);
    levelTwo.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    text.insertBlock(levelTwo);
    text.insertText(u"Second heading"_s);
    editor->jumpToText(0);
    contents->trigger();
    QVERIFY(editor->hasReferenceGroup(Reference::Group::Contents));
    QCOMPARE(editor->document().firstBlock().text(), u"目录"_s);
    const auto first = editor->document().firstBlock().next();
    const auto second = first.next();
    QCOMPARE(first.text(), u"First heading\t1"_s);
    QCOMPARE(second.text(), u"Second heading\t2"_s);
    const int expected = editor->referenceTargets().first().block.position();
    const auto body = editor->viewPage(1).body;
    const QPoint link(qRound(body.left() + 8), qRound(editor->viewYForPosition(first.position()) + 4));
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, link);
    QCOMPARE(editor->Editor::cursor().position(), expected);

    QTextCursor rename(editor->referenceTargets().last().block);
    rename.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    rename.insertText(u"Renamed heading"_s);
    QTRY_VERIFY(update->isEnabled());
    update->trigger();
    QCOMPARE(editor->document().firstBlock().next().next().text(), u"Renamed heading\t2"_s);

    QTemporaryDir folder;
    QString error;
    const auto path = folder.filePath(u"contents.docx"_s);
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    const auto xml = package.value(u"word/document.xml"_s);
    QVERIFY(xml.contains(" TOC ") && xml.contains("PAGEREF") && xml.contains("w:bookmarkStart") && xml.contains("w:fldSimple"));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor->load(reopened);
    QVERIFY(editor->hasReferenceGroup(Reference::Group::Contents));
    QCOMPARE(editor->document().firstBlock().next().next().text(), u"Renamed heading\t2"_s);
    QCOMPARE(editor->referenceTargets().size(), 2);
    QVERIFY(editor->insertContents());
    QCOMPARE(editor->document().firstBlock().next().next().text(), u"Renamed heading\t2"_s);
}

void WordRegressionTests::readsWordContentsControl()
{
    QTemporaryDir folder;
    const auto input = folder.filePath(u"word-contents.docx"_s);
    const auto output = folder.filePath(u"saved-contents.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument body;
    blank.populate(body);
    QVERIFY2(blank.save(input, body, error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(input, parts, error), qPrintable(error));
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
<w:body>
  <w:p><w:r><w:t>Cover</w:t></w:r></w:p>
  <w:p><w:pPr><w:sectPr/></w:pPr></w:p>
  <w:sdt>
    <w:sdtPr><w:id w:val="812"/><w:docPartObj><w:docPartGallery w:val="Table of Contents"/></w:docPartObj></w:sdtPr>
    <w:sdtContent>
      <w:p><w:r><w:t>Contents title</w:t></w:r></w:p>
      <w:p>
        <w:pPr><w:tabs><w:tab w:val="right" w:leader="dot" w:pos="9061"/></w:tabs>
          <w:ind w:left="420" w:right="105" w:firstLine="424"/>
        </w:pPr>
        <w:r><w:fldChar w:fldCharType="begin"/></w:r>
        <w:r><w:instrText> TOC \o "1-2" \h </w:instrText></w:r>
        <w:r><w:fldChar w:fldCharType="separate"/></w:r>
        <w:hyperlink w:anchor="_TocTarget">
          <w:r><w:t>Chapter</w:t></w:r>
          <w:r><w:tab/></w:r>
          <w:r><w:rPr><w:webHidden/></w:rPr><w:fldChar w:fldCharType="begin"/></w:r>
          <w:r><w:instrText> PAGEREF _TocTarget \h </w:instrText></w:r>
          <w:r><w:rPr><w:webHidden/></w:rPr></w:r>
          <w:r><w:fldChar w:fldCharType="separate"/></w:r>
          <w:r><w:t>99</w:t></w:r>
          <w:r><w:fldChar w:fldCharType="end"/></w:r>
        </w:hyperlink>
      </w:p>
      <w:p><w:r><w:fldChar w:fldCharType="end"/></w:r></w:p>
    </w:sdtContent>
  </w:sdt>
  <w:p>
    <w:pPr><w:pageBreakBefore/><w:outlineLvl w:val="0"/></w:pPr>
    <w:bookmarkStart w:id="4" w:name="OtherName"/><w:bookmarkStart w:id="5" w:name="_TocTarget"/>
    <w:r><w:t>Chapter</w:t></w:r>
    <w:bookmarkEnd w:id="5"/><w:bookmarkEnd w:id="4"/>
  </w:p>
  <w:sectPr><w:pgNumType w:fmt="upperRoman" w:start="4"/></w:sectPr>
</w:body></w:document>)";
    QVERIFY2(writeZip(input, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(input, error), qPrintable(error));
    PagedEditor editor;
    editor.resize(960, 760);
    editor.load(file);
    editor.show();
    const auto entry = editor.document().find(u"Chapter\tV"_s).block();
    QVERIFY(entry.isValid());
    QVERIFY(editor.hasReferenceGroup(Reference::Group::Contents));
    QVERIFY(!editor.document().isModified() && !editor.document().isUndoAvailable());
    QCOMPARE(entry.previous().text(), u"Contents title"_s);
    QVERIFY(entry.blockFormat().boolProperty(Reference::TabLeader));
    QCOMPARE(entry.begin().fragment().charFormat().anchorHref(), u"#_TocTarget"_s);
    QCOMPARE(editor.pageForPosition(entry.position()), 2);
    QCOMPARE(editor.pageForPosition(editor.document().lastBlock().position()), 3);
    editor.jumpToPage(2);
    const auto &layout = editor.layoutForPrinting();
    QCOMPARE(layout.linesForParagraph(entry.position()).size(), 1);
    const auto position = layout.locateCursor(entry.position() + 1);
    const auto numberEnd = layout.locateCursor(entry.position() + entry.length() - 1).rect.x();
    QVERIFY(numberEnd > layout.pages().at(1).body.right() - 16);
    QVERIFY(numberEnd < layout.pages().at(1).body.right());
    const auto point = (editor.viewPage(2).paper.topLeft() + position.rect.center() * editor.viewScale()).toPoint();
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, point);
    QCOMPARE(editor.Editor::cursor().block(), editor.document().lastBlock());

    QVERIFY2(file.save(output, editor.document(), error), qPrintable(error));
    QVERIFY2(readZip(output, parts, error), qPrintable(error));
    const auto xml = parts.value(u"word/document.xml"_s);
    QVERIFY(xml.contains("w:sdtContent") && xml.contains("812") && xml.contains("Table of Contents"));
    QVERIFY(xml.contains("PAGEREF _TocTarget") && xml.contains(">V</w:t>"));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor.load(reopened);
    QVERIFY(editor.hasReferenceGroup(Reference::Group::Contents));
    QCOMPARE(editor.document().find(u"Chapter\tV"_s).block().previous().text(), u"Contents title"_s);
    QVERIFY(editor.insertContents());
    QCOMPARE(editor.document().find(u"Chapter\tV"_s).block().previous().text(), u"Contents title"_s);
}

void WordRegressionTests::insertsNotesCitationsAndBibliography()
{
    MainWindow window;
    window.show();
    DocxFile file;
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    auto *footnote = window.findChild<QAction *>(u"referenceFootnote"_s);
    auto *citation = window.findChild<QAction *>(u"referenceCitation"_s);
    auto *bibliography = window.findChild<QAction *>(u"referenceBibliography"_s);
    auto *style = window.findChild<QComboBox *>(u"referenceCitationStyle"_s);
    auto *next = window.findChild<QAction *>(u"referenceNextFootnote"_s);
    QVERIFY(editor && tabs && footnote && citation && bibliography && style && next);
    editor->load(file);
    tabs->setCurrentIndex(2);
    QTest::keyClicks(editor, "Introduction");
    QTRY_VERIFY(footnote->isEnabled());
    QTimer::singleShot(0, editor, [editor] {
        auto *dialog = editor->findChild<QInputDialog *>();
        QVERIFY(dialog);
        dialog->setTextValue(u"脚注第一行\n第二行"_s);
        dialog->accept();
    });
    footnote->trigger();
    QVERIFY(editor->insertNote(NoteKind::Endnote, u"尾注内容"_s));
    QCOMPARE(editor->referenceNotes().size(), 2);
    QCOMPARE(editor->referenceNotes().first().text, u"脚注第一行\n第二行"_s);
    QTRY_VERIFY(next->isEnabled());
    next->trigger();
    QCOMPARE(editor->selectedText(), u"1"_s);
    QTest::keyClick(editor, Qt::Key_Delete);
    QCOMPARE(editor->referenceNotes().size(), 1);
    editor->undo();
    QCOMPARE(editor->referenceNotes().size(), 2);
    editor->jumpToText(editor->document().characterCount() - 1);
    QTest::keyClicks(editor, " Source ");
    QTRY_VERIFY(citation->isEnabled());
    QTimer::singleShot(0, editor, [editor] {
        auto *dialog = editor->findChild<QDialog *>(u"referenceCitationDialog"_s);
        QVERIFY(dialog);
        dialog->findChild<QLineEdit *>(u"referenceCitationTitle"_s)->setText(u"Book title"_s);
        dialog->findChild<QLineEdit *>(u"referenceCitationAuthor"_s)->setText(u"Jane Wang"_s);
        dialog->findChild<QLineEdit *>(u"referenceCitationYear"_s)->setText(u"2024"_s);
        dialog->accept();
    });
    citation->trigger();
    QVERIFY(editor->document().toPlainText().contains(u"(Wang, 2024)"));
    QVERIFY(editor->findText(u"(Wang, 2024)"_s));
    editor->clearFormatting();
    QVERIFY(editor->hasCitedSources());
    editor->jumpToText(editor->document().characterCount() - 1);
    QTRY_VERIFY(bibliography->isEnabled());
    bibliography->trigger();
    QVERIFY(editor->hasReferenceGroup(Reference::Group::Bibliography));
    QVERIFY(editor->document().toPlainText().contains(u"Wang, J. (2024). Book title."));
    QVERIFY(QMetaObject::invokeMethod(style, "activated", Q_ARG(int, 1)));
    QCOMPARE(editor->citationStyle(), CitationStyle::MLA);
    QVERIFY(editor->document().toPlainText().contains(u"(Wang)"));
    QVERIFY(editor->document().toPlainText().contains(u"Wang, Jane. Book title. 2024."));
    QCOMPARE(editor->document().toPlainText().count(u"参考文献"), 1);

    QTemporaryDir folder;
    QString error;
    const auto path = folder.filePath(u"notes-and-sources.docx"_s);
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    QVERIFY(package.value(u"word/document.xml"_s).contains("w:footnoteReference"));
    QVERIFY(package.value(u"word/footnotes.xml"_s).contains("w:footnoteRef"));
    QVERIFY(package.value(u"word/endnotes.xml"_s).contains("w:endnoteRef"));
    DocxFile opened;
    QVERIFY2(opened.open(path, error), qPrintable(error));
    const auto before = editor->document().toPlainText();
    editor->load(opened);
    QCOMPARE(editor->document().toPlainText(), before);
    QCOMPARE(editor->citationStyle(), CitationStyle::MLA);
    QCOMPARE(editor->citationSources().first().title, u"Book title"_s);
    QCOMPARE(editor->referenceNotes().size(), 2);
    QVERIFY(editor->hasReferenceGroup(Reference::Group::Bibliography) && editor->hasCitedSources());
}

void WordRegressionTests::createsCaptionsAndCrossReferences()
{
    DocxFile file;
    PagedEditor editor;
    editor.resize(990, 740);
    editor.load(file);
    editor.show();
    QTest::keyClicks(&editor, "Body");
    QVERIFY(editor.insertCaption(CaptionKind::Figure, u"第一张图"_s));
    QVERIFY(editor.insertCaption(CaptionKind::Figure, u"第二张图"_s));
    auto targets = editor.referenceTargets();
    QCOMPARE(targets.size(), 2);
    QCOMPARE(targets.first().text, u"图 1 第一张图"_s);
    QCOMPARE(targets.last().text, u"图 2 第二张图"_s);
    editor.jumpToText(4);
    QTest::keyClick(&editor, Qt::Key_Return);
    editor.insertTable(1, 1);
    QTest::keyClicks(&editor, "value");
    QVERIFY(editor.isInTable());
    QCOMPARE(editor.captionContext(), CaptionKind::Table);
    QVERIFY(editor.insertCaption(CaptionKind::Table, u"数据表"_s));
    targets = editor.referenceTargets();
    const auto table = std::ranges::find(targets, u"表 1 数据表"_s, &PagedEditor::ReferenceTarget::text);
    QVERIFY(table != targets.cend());
    const auto target = table->block;
    editor.jumpToText(4);
    QVERIFY(editor.insertCrossReference(target, false));
    QVERIFY(editor.document().firstBlock().text().contains(u"表 1 数据表"));
    QVERIFY(editor.insertCrossReference(target, true));
    QVERIFY(editor.insertFigureList());
    QVERIFY(editor.hasReferenceGroup(Reference::Group::Figures));
    QVERIFY(editor.document().toPlainText().contains(u"图表目录"));

    QTemporaryDir folder;
    QString error;
    const auto path = folder.filePath(u"figures-and-crossrefs.docx"_s);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile opened;
    QVERIFY2(opened.open(path, error), qPrintable(error));
    editor.load(opened);
    QVERIFY(editor.hasCaptions() && editor.hasReferenceGroup(Reference::Group::Figures));
    QCOMPARE(editor.referenceTargets().size(), 3);
    const auto body = DocumentAdapter::captureParagraph(editor.document().firstBlock());
    QVERIFY(std::ranges::any_of(body.runs, [](const Run &run) {
        return Reference::fieldName(run.format.stringProperty(Reference::Instruction)) == u"PAGEREF";
    }));
}

void WordRegressionTests::tracksAndResolvesTextRevisions()
{
    MainWindow window;
    window.show();
    DocxFile file;
    auto *editor = window.findChild<PagedEditor *>();
    auto *track = window.findChild<QAction *>(u"reviewTrackRevisions"_s);
    auto *next = window.findChild<QAction *>(u"reviewNextRevision"_s);
    auto *accept = window.findChild<QAction *>(u"reviewAcceptRevision"_s);
    auto *reject = window.findChild<QAction *>(u"reviewRejectRevision"_s);
    QVERIFY(editor && track && next && accept && reject);
    editor->load(file);
    QTest::keyClicks(editor, "Alpha old text");
    track->trigger();
    QVERIFY(track->isChecked() && file.hasReviewChanges());
    QVERIFY(editor->findText(u"old"_s));
    QInputMethodEvent replace;
    replace.setCommitString(u"新版"_s);
    QApplication::sendEvent(editor, &replace);
    QCOMPARE(editor->document().toPlainText(), u"Alpha 新版old text"_s);
    const auto preview = editor->viewport()->grab().toImage();
    const auto hasColor = [&preview](QColor expected) {
        for (int y = 0; y < preview.height(); ++y) {
            for (int x = 0; x < preview.width(); ++x) {
                const auto pixel = preview.pixelColor(x, y);
                if (qAbs(pixel.red() - expected.red()) < 7 && qAbs(pixel.green() - expected.green()) < 7
                    && qAbs(pixel.blue() - expected.blue()) < 7)
                    return true;
            }
        }
        return false;
    };
    QVERIFY(hasColor(QColor(166, 45, 53)));
    QVERIFY(hasColor(QColor(33, 108, 151)));
    QCOMPARE(editor->documentStatistics().words, 4);
    QVERIFY(!editor->findText(u"old"_s));
    QVERIFY(editor->findText(u"新版"_s));
    editor->selectAll();
    editor->copy();
    QCOMPARE(QApplication::clipboard()->text(), u"Alpha 新版 text"_s);

    const auto paragraph = DocumentAdapter::captureParagraph(editor->document().firstBlock());
    const auto changeFor = [&paragraph](const QString &text) {
        const auto it = std::ranges::find(paragraph.runs, text, &Run::text);
        return it == paragraph.runs.cend() ? RevisionMark{} : RevisionMark::from(it->format);
    };
    QVERIFY(changeFor(u"old"_s).isDeletion());
    QVERIFY(changeFor(u"新版"_s).isValid() && !changeFor(u"新版"_s).isDeletion());
    QVERIFY(changeFor(u"old"_s).id != changeFor(u"新版"_s).id);

    QTemporaryDir folder;
    QString error;
    const auto path = folder.filePath(u"tracked.docx"_s);
    QVERIFY2(file.save(path, editor->document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    const auto xml = parts.value(u"word/document.xml"_s);
    QVERIFY(xml.contains("<w:ins") && xml.contains("<w:del") && xml.contains("old</w:delText>"));
    QVERIFY(parts.value(u"word/settings.xml"_s).contains("<w:trackRevisions"));

    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    editor->load(reopened);
    QVERIFY(editor->trackingRevisions() && editor->hasTextRevisions());
    QVERIFY(!DocumentBlock::isProtected(editor->document().firstBlock()));
    QTRY_VERIFY(next->isEnabled());
    next->trigger();
    QCOMPARE(editor->selectedText(), u"新版"_s);
    QVERIFY(reject->isEnabled());
    reject->trigger();
    QCOMPARE(editor->document().toPlainText(), u"Alpha old text"_s);
    editor->undo();
    QCOMPARE(editor->document().toPlainText(), u"Alpha 新版old text"_s);
    editor->setTrackingRevisions(false);
    editor->jumpToText(8);
    next->trigger();
    QCOMPARE(editor->selectedText(), u"old"_s);
    QVERIFY(accept->isEnabled());
    accept->trigger();
    QCOMPARE(editor->document().toPlainText(), u"Alpha 新版 text"_s);
    QVERIFY(editor->findText(u"新版"_s));
    QTRY_VERIFY(accept->isEnabled());
    accept->trigger();
    QVERIFY(!editor->hasTextRevisions());

    const auto finalPath = folder.filePath(u"resolved.docx"_s);
    QVERIFY2(reopened.save(finalPath, editor->document(), error), qPrintable(error));
    DocxFile resolved;
    QVERIFY2(resolved.open(finalPath, error), qPrintable(error));
    editor->load(resolved);
    QVERIFY(!editor->trackingRevisions() && !editor->hasTextRevisions());
    QCOMPARE(editor->document().toPlainText(), u"Alpha 新版 text"_s);
}

void WordRegressionTests::tracksTextInTablesAndShapes()
{
    DocxFile file;
    PagedEditor editor;
    editor.resize(900, 735);
    editor.load(file);
    editor.show();
    editor.setZoom(75);
    editor.insertShape(ShapePreset::Rectangle, u"标注"_s);
    drawOnPage(editor, file, {30, 48}, {220, 151});
    QTest::keyClicks(&editor, "Box");
    QVERIFY(editor.isEditingTextBox());
    editor.setTrackingRevisions(true);
    QTest::keyClicks(&editor, " note");
    QVERIFY(editor.hasTextRevisions());
    QCOMPARE(editor.documentStatistics().words, 2);
    QTest::keyClick(&editor, Qt::Key_Escape);
    editor.jumpToText(1);
    QTest::keyClick(&editor, Qt::Key_Return);
    editor.insertTable(1, 1);
    QTest::keyClicks(&editor, "cells");
    QTest::keyClick(&editor, Qt::Key_Backspace);
    QVERIFY(editor.isInTable());
    QVERIFY(editor.findText(u"cell"_s));
    editor.copy();
    editor.jumpToText(editor.Editor::cursor().selectionEnd());
    editor.paste();
    QCOMPARE(editor.Editor::cursor().block().text(), u"cellcell"_s);
    QCOMPARE(editor.documentStatistics().words, 3);

    QTemporaryDir folder;
    QString error;
    const auto path = folder.filePath(u"tracked-stories.docx"_s);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile loaded;
    QVERIFY2(loaded.open(path, error), qPrintable(error));
    editor.load(loaded);
    editor.navigateRevision(1);
    QVERIFY(editor.isEditingTextBox());
    QVERIFY(editor.canResolveRevision());
    editor.resolveRevision(false);
    QCOMPARE(editor.selectedShape()->text->plainText(), u"Box"_s);
    editor.navigateRevision(1);
    QVERIFY(editor.isInTable());
    QCOMPARE(editor.selectedText(), u"cell"_s);
    editor.resolveRevision(true);
    editor.navigateRevision(1);
    QCOMPARE(editor.selectedText(), u"cell"_s);
    editor.resolveRevision(false);
    QVERIFY(!editor.hasTextRevisions());
    QCOMPARE(editor.document().toPlainText().count(u"cell"), 1);
}

void WordRegressionTests::insertsAndEditsVectorShapes()
{
    MainWindow window;
    window.resize(1050, 730);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    DocxFile file;
    editor->load(file);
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
    const int revision = editor->document().revision();
    QTest::mouseClick(shapes, Qt::LeftButton);
    QTRY_VERIFY(shapes->menu()->isVisible());
    shapes->menu()->setActiveAction(*ellipse);
    QTest::keyClick(shapes->menu(), Qt::Key_Return);
    QTRY_VERIFY(!shapes->menu()->isVisible());
    QCOMPARE(editor->viewport()->cursor().shape(), Qt::CrossCursor);
    QCOMPARE(editor->document().revision(), revision);
    QVERIFY(editor->drawingEntries().isEmpty());
    QTest::keyClick(editor, Qt::Key_Return);
    QTest::mouseClick(editor->viewport(), Qt::LeftButton, Qt::NoModifier, bodyPoint(*editor, file, {100, 80}));
    QCOMPARE(editor->document().revision(), revision);
    QVERIFY(editor->drawingEntries().isEmpty());

    auto *viewport = editor->viewport();
    const auto from = bodyPoint(*editor, file, {18, 35});
    const auto to = bodyPoint(*editor, file, {161, 115});
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, from);
    QMouseEvent motion(QEvent::MouseMove, to, viewport->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &motion);
    QCOMPARE(editor->document().revision(), revision);
    QVERIFY(editor->drawingEntries().isEmpty());
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, to);

    QVERIFY(editor->selectedPicture() && editor->selectedPicture()->anchor);
    QVERIFY(qAbs(editor->selectedPicture()->size.width() - 143) < 2);
    QVERIFY(qAbs(editor->selectedPicture()->size.height() - 80) < 2);
    QVERIFY(editor->selectedShape());
    QCOMPARE(editor->selectedShape()->preset, ShapePreset::Ellipse);
    QCOMPARE(tabs->tabText(tabs->currentIndex()), u"形状工具"_s);

    const QColor fill(u"#e03669"_s);
    editor->setShapeColor(false, fill);
    QTest::keyClicks(editor, "Shape");
    QVERIFY(editor->isEditingTextBox());
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Shape"_s);
    QVERIFY(!editor->selectedShape()->textBox);
    QTest::keyClick(editor, Qt::Key_Escape);
    const auto rendered = editor->viewport()->grab().toImage();
    int fillPixels = 0;
    for (int y = 0; y < rendered.height(); ++y) {
        for (int x = 0; x < rendered.width(); ++x)
            fillPixels += rendered.pixelColor(x, y) == fill;
    }
    QVERIFY(fillPixels > 300);

    editor->insertShape(ShapePreset::Line, u"直线"_s);
    const int beforeLine = editor->document().revision();
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, from);
    QTest::keyClick(editor, Qt::Key_Escape);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, to);
    QCOMPARE(editor->document().revision(), beforeLine);
    QCOMPARE(editor->drawingEntries().size(), 1);

    editor->insertShape(ShapePreset::Line, u"直线"_s);
    const QPointF lineStart(220, 190);
    const QPointF lineEnd(355, 90);
    drawOnPage(*editor, file, lineStart, lineEnd);
    QCOMPARE(editor->selectedShape()->preset, ShapePreset::Line);
    const auto line = editor->selectedPicture();
    QVERIFY(line && line->anchor);
    const auto margins = file.sections().first().layoutMargins();
    const QPointF anchor(line->anchor->horizontal.offset - margins.left(), line->anchor->vertical.offset - margins.top());
    const QRectF frame(anchor, line->size);
    const auto transform = PictureGeometry::rotationAround(frame.center(), line->rotation);
    QVERIFY(QLineF(transform.map(frame.topLeft()), lineStart).length() < 2);
    QVERIFY(QLineF(transform.map(frame.bottomRight()), lineEnd).length() < 2);
    QCOMPARE(editor->document().toRawText().count(QChar::ObjectReplacementCharacter), 2);
    editor->undo();
    QCOMPARE(editor->document().toRawText().count(QChar::ObjectReplacementCharacter), 1);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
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
    const auto mediaPart = u"word/media/humpk-picture-1.png"_s;
    const auto originalImage = parts.value(mediaPart);
    QVERIFY(!originalImage.isEmpty());
    QVERIFY(parts.value(u"word/_rels/document.xml.rels"_s).contains("media/humpk-picture-1.png"));
    QVERIFY(parts.value(u"[Content_Types].xml"_s).contains("image/png"));

    QString cachePath;
    {
        DocxPackage cached;
        QVERIFY2(readZip(path, cached, error), qPrintable(error));
        const auto asset = cached.value(mediaPart);
        QVERIFY(asset.directory);
        QVERIFY(asset.bytes.isEmpty());
        QCOMPARE(asset.readAll(), originalImage);
        cachePath = asset.directory->path();
        QVERIFY(QDir(cachePath).exists());
    }
    QVERIFY(!QDir(cachePath).exists());

    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    QVERIFY(QFile::rename(path, directory.filePath(u"moved.docx"_s)));
    const auto &paragraph = std::get<Paragraph>(reopened.model().body.blocks.first());
    QCOMPARE(paragraph.runs.size(), 3);
    const auto picture = paragraph.runs.at(1).picture;
    QVERIFY(picture);
    QCOMPARE(picture->name, u"示例.png"_s);
    QCOMPARE(picture->image.pixels().pixelColor(0, 0), image.pixelColor(0, 0));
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
    QCOMPARE(editedParts.value(mediaPart), originalImage);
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

void WordRegressionTests::movesShapeFromBodyAndFrame()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.resize(1040, 780);
    editor.show();
    editor.insertShape(ShapePreset::Triangle, u"带文字的三角形"_s);
    drawOnPage(editor, file, {20, 40}, {164, 120});
    QTest::keyClicks(&editor, "Test");
    QVERIFY(editor.isEditingTextBox());
    QTest::keyClick(&editor, Qt::Key_Escape);
    QTest::keyClick(&editor, Qt::Key_Right);
    QVERIFY(!editor.selectedPicture());

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    auto *viewport = editor.viewport();
    const qreal scale = editor.logicalDpiX() / 96.0;
    const auto origin = [&] {
        const auto paper = layout.pages().first().paper.width() * scale;
        return QPointF(qMax(24.0, (viewport->width() - paper) / 2) - editor.horizontalScrollBar()->value(),
                       24 - editor.verticalScrollBar()->value());
    };
    const auto screen = [&](QPointF local) { return (origin() + local * scale).toPoint(); };
    const auto drag = [&](QPointF from, QPointF delta) {
        const auto start = screen(from);
        const auto end = screen(from + delta);
        QVERIFY(viewport->rect().contains(start) && viewport->rect().contains(end));
        QMouseEvent hover(QEvent::MouseMove, start, viewport->mapToGlobal(start), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &hover);
        QCOMPARE(viewport->cursor().shape(), Qt::SizeAllCursor);
        QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, start);
        QMouseEvent motion(QEvent::MouseMove, end, viewport->mapToGlobal(end), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(viewport, &motion);
        QCOMPARE(viewport->cursor().shape(), Qt::SizeAllCursor);
        QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, end);
    };

    QCOMPARE(layout.pages().first().pictures.size(), 1);
    const auto original = layout.pages().first().pictures.first().rect;
    drag(original.center(), {85, 63});
    QCOMPARE(layout.pages().first().pictures.size(), 1);
    const auto floating = layout.pages().first().pictures.first().rect;
    QVERIFY(QLineF(original.topLeft() + QPointF(85, 63), floating.topLeft()).length() < 2);

    QVERIFY(editor.selectedShape() && editor.selectedShape()->text);
    const auto region = ShapeGeometry::textRect(ShapePreset::Triangle, floating, *editor.selectedShape()->text);
    const auto inside = region.topLeft() + QPointF(2, 7);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, screen(inside));
    QVERIFY(editor.isEditingTextBox());
    QInputMethodQueryEvent caretQuery(Qt::ImCursorRectangle);
    QApplication::sendEvent(&editor, &caretQuery);
    const auto caret = caretQuery.value(Qt::ImCursorRectangle).toRectF();
    QVERIFY(!caret.isEmpty());
    const QPointF caretPosition = (caret.center() - viewport->pos() - origin()) / scale;
    QVERIFY(region.contains(caretPosition));

    // Drag from the selection border where the triangle itself has no fill.
    drag(floating.topLeft() + QPointF(floating.width() / 4, -1), {42, 27});
    QVERIFY(!editor.isEditingTextBox());
    const auto moved = layout.pages().first().pictures.first().rect;
    QVERIFY(QLineF(floating.topLeft() + QPointF(42, 27), moved.topLeft()).length() < 2);
    QCOMPARE(editor.selectedShape()->text->plainText(), u"Test"_s);
    editor.undo();
    QCOMPARE(layout.pages().first().pictures.first().rect, floating);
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

void WordRegressionTests::formatsAndCompressesPictureThroughRibbon()
{
    MainWindow window;
    window.resize(1150, 790);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    QVERIFY(editor);
    DocxFile file;
    editor->load(file);
    QImage image(320, 160, QImage::Format_ARGB32);
    image.fill(Qt::white);
    {
        QPainter paint(&image);
        paint.fillRect(QRect(96, 50, 128, 60), QColor(30, 104, 222));
    }
    editor->insertPicture(image, u"可编辑图片"_s, true);
    editor->setPictureSize({80, 40}, true);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    const auto beforePath = directory.filePath(u"before.docx"_s);
    QVERIFY2(file.save(beforePath, editor->document(), error), qPrintable(error));
    DocxFile original;
    QVERIFY2(original.open(beforePath, error), qPrintable(error));
    editor->load(original);
    editor->selectDrawingFromPane(0);
    const auto trigger = [&](QStringView title, QStringView option) {
        for (auto *button : window.findChildren<QToolButton *>()) {
            if (button->accessibleName() != title || !button->menu() || !button->isVisible())
                continue;
            for (auto *action : button->menu()->actions()) {
                if (action->text() == option) {
                    action->trigger();
                    return;
                }
            }
        }
        QFAIL(qPrintable(u"找不到图片工具 %1 / %2"_s.arg(title, option)));
    };
    trigger(u"更正", u"提亮");
    trigger(u"颜色", u"灰度");
    trigger(u"透明度", u"30%");
    trigger(u"边框", u"蓝色 · 2.25 磅");
    trigger(u"效果", u"柔和阴影");
    trigger(u"裁剪", u"正方形（1:1）");
    editor->setPictureDescription(u"  白底蓝色图示  "_s);
    const auto selected = editor->selectedPicture();
    QVERIFY(selected);
    QCOMPARE(selected->size, QSizeF(40, 40));
    QCOMPARE(selected->appearance.crop, QMarginsF(0.25, 0, 0.25, 0));
    QCOMPARE(selected->description, u"白底蓝色图示"_s);

    QImage canvas(90, 90, QImage::Format_RGB32);
    canvas.fill(Qt::white);
    {
        QPainter painter(&canvas);
        PictureGeometry::paint(painter, QRectF(25, 25, 40, 40), *selected);
    }
    const auto center = canvas.pixelColor(45, 45);
    QCOMPARE(center.red(), center.green());
    QCOMPARE(center.green(), center.blue());
    QVERIFY(center.red() < 200 && center.red() > 100);

    const auto stylePath = directory.filePath(u"style.docx"_s);
    QVERIFY2(original.save(stylePath, editor->document(), error), qPrintable(error));
    ZipPackage baseline, styled;
    QVERIFY2(readZip(beforePath, baseline, error), qPrintable(error));
    QVERIFY2(readZip(stylePath, styled, error), qPrintable(error));
    const auto media = u"word/media/humpk-picture-1.png"_s;
    QCOMPARE(styled.value(media), baseline.value(media));

    DocxFile format;
    QVERIFY2(format.open(stylePath, error), qPrintable(error));
    editor->load(format);
    editor->selectDrawingFromPane(0);
    const auto restored = editor->selectedPicture();
    QVERIFY(restored);
    QCOMPARE(restored->description, selected->description);
    QCOMPARE(restored->appearance.crop, selected->appearance.crop);
    QCOMPARE(restored->appearance.brightness, 0.2);
    QCOMPARE(restored->appearance.opacity, 0.7);
    QCOMPARE(restored->appearance.color, PictureColor::Grayscale);
    QCOMPARE(restored->appearance.border, selected->appearance.border);
    QVERIFY(restored->appearance.shadow);
    QVERIFY(editor->removePictureBackground());
    QCOMPARE(editor->selectedPicture()->image.pixels().pixelColor(0, 0).alpha(), 0);
    QVERIFY(editor->compressPicture());
    QCOMPARE(editor->selectedPicture()->image.size(), QSize(125, 63));
    editor->undo();
    editor->selectDrawingFromPane(0);
    QVERIFY(editor->selectedPicture());
    QCOMPARE(editor->selectedPicture()->image.size(), image.size());
    editor->redo();

    const auto compressedPath = directory.filePath(u"compressed.docx"_s);
    QVERIFY2(format.save(compressedPath, editor->document(), error), qPrintable(error));
    ZipPackage compressed;
    QVERIFY2(readZip(compressedPath, compressed, error), qPrintable(error));
    QVERIFY(!compressed.contains(media));
    QVERIFY(compressed.value(u"word/media/humpk-picture-2.png"_s).size() < styled.value(media).size());
    DocxFile reopened;
    QVERIFY2(reopened.open(compressedPath, error), qPrintable(error));
    editor->load(reopened);
    editor->selectDrawingFromPane(0);
    QCOMPARE(editor->selectedPicture()->appearance.crop, selected->appearance.crop);
    QCOMPARE(editor->selectedPicture()->size, selected->size);
    QCOMPARE(editor->selectedPicture()->image.size(), QSize(125, 63));

    QImage replacement(60, 90, QImage::Format_RGB32);
    replacement.fill(Qt::green);
    editor->replacePictureImage(replacement);
    QCOMPARE(editor->selectedPicture()->size, selected->size);
    QCOMPARE(editor->selectedPicture()->name, u"可编辑图片"_s);
    QVERIFY(qAbs(editor->selectedPicture()->appearance.crop.top() - 1.0 / 6) < 0.001);

    // A copied picture can share the original media relationship.
    const auto bodyPart = u"word/document.xml"_s;
    QDomDocument xml;
    QVERIFY(xml.setContent(styled.value(bodyPart), QDomDocument::ParseOption::PreserveSpacingOnlyNodes));
    const auto sourceRun = xml.elementsByTagName(u"w:r"_s).item(0).toElement();
    QVERIFY(!sourceRun.isNull());
    auto duplicate = sourceRun.cloneNode(true).toElement();
    auto properties = duplicate.elementsByTagName(u"wp:docPr"_s).item(0).toElement();
    QVERIFY(!properties.isNull());
    properties.setAttribute(u"id"_s, 2);
    sourceRun.parentNode().insertAfter(duplicate, sourceRun);
    styled[bodyPart] = xml.toByteArray(-1);
    const auto sharedPath = directory.filePath(u"shared.docx"_s);
    QVERIFY2(writeZip(sharedPath, styled, error), qPrintable(error));
    DocxFile shared;
    QVERIFY2(shared.open(sharedPath, error), qPrintable(error));
    editor->load(shared);
    editor->selectDrawingFromPane(0);
    editor->replacePictureImage(replacement);
    const auto replacedPath = directory.filePath(u"replaced.docx"_s);
    QVERIFY2(shared.save(replacedPath, editor->document(), error), qPrintable(error));
    DocxFile replaced;
    QVERIFY2(replaced.open(replacedPath, error), qPrintable(error));
    const auto &runs = std::get<Paragraph>(replaced.model().body.blocks.first()).runs;
    QCOMPARE(runs.size(), 2);
    QCOMPARE(runs.at(0).picture->image.size(), replacement.size());
    QCOMPARE(runs.at(1).picture->image.size(), image.size());
}

void WordRegressionTests::arrangesPicturesOnPage()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QImage image(32, 32, QImage::Format_RGB32);
    image.fill(Qt::blue);
    for (const auto &name : {u"左"_s, u"中"_s, u"右"_s})
        editor.insertPicture(image, name);
    const auto place = [&](int position, AnchorAlignment horizontal) {
        editor.selectDrawingFromPane(position);
        editor.setPictureWrapping(PictureWrap::None);
        editor.alignPicture(AnchorReference::Margin, horizontal, AnchorAlignment::Start);
    };
    place(0, AnchorAlignment::Start);
    place(1, AnchorAlignment::Start);
    place(2, AnchorAlignment::End);
    editor.moveSelectedPictureLayer(1, true);
    QCOMPARE(editor.drawingEntries().last().position, 2);
    editor.moveSelectedPictureLayer(-1, true);
    QCOMPARE(editor.drawingEntries().first().position, 2);
    editor.undo();
    QCOMPARE(editor.drawingEntries().last().position, 2);

    editor.selectDrawingFromPane(1);
    QVERIFY(editor.canDistributePictures());
    editor.distributePictures(Qt::Horizontal);
    QImage device(1, 1, QImage::Format_RGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto &page = layout.pages().first();
    QCOMPARE(page.pictures.size(), 3);
    for (const auto &picture : page.pictures) {
        const auto expected = picture.position == 0 ? page.body.left()
            : picture.position == 2 ? page.body.right() - 32 : page.body.center().x() - 16;
        QVERIFY(qAbs(picture.rect.left() - expected) < 0.1);
    }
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
    QVERIFY(pages->findChildren<QLabel *>(u"ribbonGroupLabel"_s).isEmpty());
    QCOMPARE(pages->height(), 73);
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

void WordRegressionTests::opensPrintPreviewFromRibbon()
{
    MainWindow window;
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    QVERIFY(editor);
    QInputMethodEvent input;
    input.setCommitString(u"第一页"_s);
    QCoreApplication::sendEvent(editor, &input);
    editor->insertPageBreak();
    input.setCommitString(u"第二页"_s);
    QCoreApplication::sendEvent(editor, &input);
    const auto text = editor->document().toPlainText();
    const int selectedText = int(text.indexOf(u"第一页"));
    QVERIFY(selectedText >= 0);
    editor->jumpToText(selectedText, selectedText + 2);
    editor->jumpToPage(1);
    auto *print = window.findChild<QAction *>(u"printDocument"_s);
    QVERIFY(print && print->isEnabled());
    QCOMPARE(print->shortcut(), QKeySequence(QKeySequence::Print));
    const auto buttons = window.findChildren<QToolButton *>();
    const auto button = std::ranges::find_if(buttons, [print](const auto *candidate) {
        return candidate->defaultAction() == print;
    });
    QVERIFY(button != buttons.end() && (*button)->isEnabled());

    int initialPage = 0;
    int lastPage = 0;
    bool previewChanged = false;
    bool printerListMatches = false;
    bool invalidRangeBlocked = false;
    bool validRangeAllowed = false;
    bool selectionPreviewed = false;
    QTimer::singleShot(0, &window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto *page = dialog->findChild<QSpinBox *>(u"printPreviewPageNumber"_s);
        auto *paper = dialog->findChild<QWidget *>(u"printPreviewPage"_s);
        if (page && paper) {
            initialPage = page->value();
            const auto first = paper->grab().toImage();
            lastPage = page->maximum();
            page->stepUp();
            previewChanged = paper->grab().toImage() != first;
            auto *printers = dialog->findChild<QComboBox *>(u"printPrinter"_s);
            auto *submit = dialog->findChild<QPushButton *>(u"printSubmit"_s);
            if (printers && submit) {
                QStringList names;
                for (int i = 0; i < printers->count(); ++i) {
                    if (printers->itemData(i).isValid())
                        names.append(printers->itemData(i).toString());
                }
                printerListMatches = names == QPrinterInfo::availablePrinterNames()
                    && submit->isEnabled() == !names.isEmpty();
            }
            auto *scopes = dialog->findChild<QButtonGroup *>(u"printScope"_s);
            auto *range = dialog->findChild<QLineEdit *>(u"printPageRange"_s);
            auto *pdf = dialog->findChild<QPushButton *>(u"printSavePdf"_s);
            if (scopes && range && pdf) {
                for (auto *choice : scopes->buttons()) {
                    if (choice->text() == u"自定义范围") {
                        choice->click();
                        range->setText(u"2, 3"_s);
                        invalidRangeBlocked = !pdf->isEnabled();
                        range->setText(u"２"_s);
                        validRangeAllowed = pdf->isEnabled();
                    } else if (choice->text() == u"所选内容") {
                        choice->click();
                        selectionPreviewed = choice->isChecked() && page->maximum() == 1
                            && paper->grab().toImage() != first;
                    }
                }
            }
        }
        dialog->reject();
    });
    (*button)->click();
    QCOMPARE(initialPage, 1);
    QCOMPARE(lastPage, 2);
    QVERIFY(previewChanged);
    QVERIFY(printerListMatches);
    QVERIFY(invalidRangeBlocked);
    QVERIFY(validRangeAllowed);
    QVERIFY(selectionPreviewed);
    QCOMPARE(editor->document().toPlainText(), text);
    QCOMPARE(editor->viewportPage(), 1);
}

void WordRegressionTests::printsPageRangesAndExportsMixedPaperSizes()
{
    QTextDocument source;
    QTextCursor cursor(&source);
    auto first = cursor.blockFormat();
    first.setProperty(DocumentBlock::SectionEnd, true);
    cursor.setBlockFormat(first);
    cursor.insertText(u"First page  "_s);
    cursor.insertBlock(first);
    cursor.insertText(u"Second page"_s);
    cursor.insertBlock(QTextBlockFormat());
    cursor.insertText(u"Third page"_s);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(source, device);
    PageSection portrait;
    portrait.paper = QSizeF(816, 1056);
    portrait.margins = QMarginsF(96, 96, 96, 96);
    auto landscape = portrait;
    landscape.paper.transpose();
    auto custom = portrait;
    custom.paper = QSizeF(768, 864);
    layout.setSections({portrait, landscape, custom});
    const DocumentPrinting normal(layout);
    const auto pageImage = [](const DocumentPrinting &printing) {
        QImage image(408, 528, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        printing.paintPage(painter, 1, image.rect());
        painter.end();
        return image;
    };
    const auto printed = pageImage(normal);
    layout.setShowEditingMarks(true);
    const DocumentPrinting clean(layout);
    QCOMPARE(pageImage(clean), printed);
    QCOMPARE(clean.pageCount(), 3);

    QBuffer pdf;
    QVERIFY(pdf.open(QIODevice::WriteOnly));
    QVERIFY(clean.writePdf(pdf, u"Mixed paper"_s));
    const QRegularExpression pageBox(uR"(/MediaBox\s*\[0 0 (\d+(?:\.\d+)?) (\d+(?:\.\d+)?)\])"_s);
    const auto mediaBoxes = [&](const QByteArray &data) {
        QList<QSize> sizes;
        for (const auto &match : pageBox.globalMatch(QString::fromLatin1(data)))
            sizes.append({qRound(match.captured(1).toDouble()), qRound(match.captured(2).toDouble())});
        return sizes;
    };
    QCOMPARE(mediaBoxes(pdf.data()), (QList<QSize>{{612, 792}, {792, 612}, {576, 648}}));

    const auto range = DocumentPrinting::parsePageRanges(u"３、1–1，3"_s, clean.pageCount());
    QVERIFY(range);
    QCOMPARE(range->toString(), u"1,3"_s);
    QBuffer subset;
    QVERIFY(subset.open(QIODevice::WriteOnly));
    QVERIFY(clean.writePdf(subset, u"Selected pages"_s, *range));
    QCOMPARE(mediaBoxes(subset.data()), (QList<QSize>{{612, 792}, {576, 648}}));

    for (const QString &invalid : {u""_s, u"0"_s, u"1,3-2"_s, u"4"_s, u"2,"_s, u"1,,3"_s, u"2147483648"_s})
        QVERIFY2(!DocumentPrinting::parsePageRanges(invalid, clean.pageCount()), qPrintable(invalid));

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto path = folder.filePath(u"Page range.pdf"_s);
    QPrinter printer(QPrinter::HighResolution);
    printer.setOutputFormat(QPrinter::PdfFormat);
    printer.setOutputFileName(path);
    QVERIFY(printer.setPageLayout(clean.paperLayout(2)));
    printer.setFromTo(2, 2);
    QVERIFY(clean.print(printer, 1));
    QFile selected(path);
    QVERIFY(selected.open(QIODevice::ReadOnly));
    QCOMPARE(mediaBoxes(selected.readAll()), (QList<QSize>{{792, 612}}));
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
    const auto firstTable = [&] {
        return qobject_cast<QTextTable *>(editor->document().rootFrame()->childFrames().value(0));
    };

    chooseGridCell(3, 4);
    QVERIFY(firstTable());
    QCOMPARE(firstTable()->rows(), 3);
    QCOMPARE(firstTable()->columns(), 4);
    QVERIFY(editor->isInTable());
    QTRY_COMPARE(drawnTableRules(), 4);
    editor->undo();
    QVERIFY(!firstTable());
    QCOMPARE(editor->document().toPlainText(), QString{});

    const auto chooseDialogSize = [&](int rows, int columns) {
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
            QTest::keyClicks(fields.at(0), QString::number(rows));
            fields.at(1)->setFocus();
            fields.at(1)->selectAll();
            QTest::keyClicks(fields.at(1), QString::number(columns));
            configured = true;
            buttons->button(QDialogButtonBox::Ok)->click();
        });
        insertDialog->trigger();
        QVERIFY(configured);
    };
    window.resize(900, 620);
    chooseDialogSize(2, 2);
    QVERIFY(firstTable());
    QCOMPARE(firstTable()->rows(), 2);
    QCOMPARE(firstTable()->columns(), 2);
    QTRY_COMPARE(drawnTableRules(), 3);
    QTest::keyClicks(editor, "First");
    QCOMPARE(firstTable()->cellAt(0, 0).firstCursorPosition().block().text(), u"First"_s);
    editor->undo();
    editor->undo();
    QVERIFY(!firstTable());
    QCOMPARE(editor->document().toPlainText(), QString{});
    window.resize(1320, 860);

    QTextBlockFormat paragraph;
    paragraph.setTextIndent(32);
    editor->formatParagraph(paragraph);
    QInputMethodEvent chinese;
    chinese.setCommitString(u"中文段落内容，用于验证缩进后的表格宽度。"_s.repeated(3));
    QApplication::sendEvent(editor, &chinese);
    editor->setZoom(150);
    chooseGridCell(7, 8);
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

    chooseDialogSize(12, 4);
    table = firstTable();
    QVERIFY(table);
    QCOMPARE(table->rows(), 12);
    QCOMPARE(table->columns(), 4);
    QCOMPARE(editor->currentPage(), 2);
    QTRY_VERIFY(drawnTableRules() >= 13);
}

void WordRegressionTests::dragsCellBordersAndReopens()
{
    DocxFile file;
    PagedEditor editor;
    editor.resize(1080, 780);
    editor.load(file);
    editor.show();
    editor.insertTable(3, 3);
    auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const qreal scale = editor.logicalDpiX() / 96.0;
    auto *viewport = editor.viewport();
    const auto onScreen = [&](QPointF point) {
        const auto &paper = layout.pages().first().paper;
        const QPointF origin(qMax(24.0, (viewport->width() - paper.width() * scale) / 2)
            - editor.horizontalScrollBar()->value(), 24 - editor.verticalScrollBar()->value());
        return (origin + point * scale).toPoint();
    };
    const auto cell = [&](int row, int col) {
        return layout.locateCursor(table->cellAt(row, col).firstPosition()).rect;
    };
    const auto columnEdge = [&](int rightCell) {
        const auto caret = cell(0, rightCell);
        return onScreen(QPointF(caret.left() - 5.5, caret.center().y()));
    };
    const auto drag = [&](QPoint start, QPoint delta, Qt::CursorShape shape,
                          Qt::KeyboardModifiers modifiers = Qt::NoModifier, bool cancel = false) {
        QVERIFY(viewport->rect().contains(start));
        QMouseEvent hover(QEvent::MouseMove, start, viewport->mapToGlobal(start),
                          Qt::NoButton, Qt::NoButton, modifiers);
        QApplication::sendEvent(viewport, &hover);
        QCOMPARE(viewport->cursor().shape(), shape);
        const auto end = start + (QPointF(delta) * scale).toPoint();
        QTest::mousePress(viewport, Qt::LeftButton, modifiers, start);
        const int revision = editor.document().revision();
        QMouseEvent move(QEvent::MouseMove, end, viewport->mapToGlobal(end),
                         Qt::NoButton, Qt::LeftButton, modifiers);
        QApplication::sendEvent(viewport, &move);
        QCOMPARE(viewport->cursor().shape(), shape);
        QCOMPARE(editor.document().revision(), revision);
        if (cancel)
            QTest::keyClick(&editor, Qt::Key_Escape);
        QTest::mouseRelease(viewport, Qt::LeftButton, modifiers, end);
    };
    const auto widths = [&] { return layout.tableColumnWidths(table->firstPosition()); };
    const auto compareWidths = [&](const QList<qreal> &expected) {
        const auto actual = widths();
        QCOMPARE(actual.size(), expected.size());
        for (qsizetype i = 0; i < actual.size(); ++i)
            QVERIFY2(qAbs(actual.at(i) - expected.at(i)) <= 1,
                     qPrintable(u"列 %1 为 %2，期望 %3"_s.arg(i).arg(actual.at(i)).arg(expected.at(i))));
    };
    const auto initial = widths();
    QCOMPARE(initial.size(), 3);

    using Edge = DocumentLayout::TableResizeEdge;
    const auto columnGuide = layout.tableResizeGuideAt(0, QPointF(cell(0, 1).left() - 5.5, cell(0, 1).center().y()), 3);
    QVERIFY(columnGuide);
    QCOMPARE(columnGuide->edge, Edge::Column);
    QVERIFY(columnGuide->line.y1() < cell(0, 0).center().y());
    QVERIFY(columnGuide->line.y2() > cell(2, 0).center().y());
    const auto rowGuide = layout.tableResizeGuideAt(0, QPointF(cell(1, 0).left() + 30, cell(1, 0).top() - 5.5), 3);
    QVERIFY(rowGuide);
    QCOMPARE(rowGuide->edge, Edge::Row);
    QVERIFY(rowGuide->line.x1() < cell(0, 0).left());
    QVERIFY(rowGuide->line.x2() > cell(0, 2).left() + initial.last() / 2);

    // The default table already fills the available width.
    drag(columnEdge(1), {24, 0}, Qt::SizeHorCursor);
    compareWidths({initial.at(0) + 24, initial.at(1), initial.at(2) - 24});
    editor.undo();
    QCOMPARE(widths(), initial);

    drag(columnEdge(1), {-24, 0}, Qt::SizeHorCursor, Qt::NoModifier, true);
    QCOMPARE(widths(), initial);
    drag(columnEdge(1), {-24, 0}, Qt::SizeHorCursor);
    compareWidths({initial.at(0) - 24, initial.at(1), initial.at(2)});
    editor.undo();
    QCOMPARE(widths(), initial);
    editor.redo();
    compareWidths({initial.at(0) - 24, initial.at(1), initial.at(2)});

    const auto lastCell = cell(0, 2);
    const auto rightEdge = onScreen(QPointF(lastCell.left() - 5.5 + widths().last(), lastCell.center().y()));
    drag(rightEdge, {36, 0}, Qt::SizeHorCursor);
    compareWidths({initial.at(0) - 24, initial.at(1), initial.at(2) + 24});
    editor.undo();
    editor.undo();
    QCOMPARE(widths(), initial);

    drag(columnEdge(1), {24, 0}, Qt::SizeHorCursor, Qt::ShiftModifier);
    compareWidths({initial.at(0) + 24, initial.at(1) - 24, initial.at(2)});
    editor.undo();
    drag(columnEdge(1), {20, 0}, Qt::SizeHorCursor, Qt::ControlModifier);
    compareWidths({initial.at(0) + 20, initial.at(1) - 10, initial.at(2) - 10});

    const auto beforeIndent = widths();
    drag(columnEdge(0), {12, 0}, Qt::SizeHorCursor);
    QCOMPARE(table->format().leftMargin(), 12.0);
    compareWidths({beforeIndent.at(0) - 12, beforeIndent.at(1), beforeIndent.at(2)});

    const auto beforeRow = cell(1, 0);
    drag(onScreen(QPointF(beforeRow.left() + 30, beforeRow.top() - 5.5)), {0, 28}, Qt::SizeVerCursor);
    const auto rowFormat = table->cellAt(0, 0).format();
    const auto rowHeight = rowFormat.doubleProperty(TableCellMinimumHeight);
    QVERIFY(rowHeight >= 50);
    QVERIFY(cell(1, 0).top() >= beforeRow.top() + 24);
    const auto savedWidths = widths();

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"拖动调整表格.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    const auto *model = std::get_if<std::shared_ptr<const Table>>(&reopened.model().body.blocks.first());
    QVERIFY(model);
    QCOMPARE((*model)->indent.rawValue(), 12.0);
    QCOMPARE((*model)->rows.first().heightRule, TableRowHeightRule::Minimum);
    QVERIFY(qAbs((*model)->rows.first().height - rowHeight) < 0.1);

    editor.load(reopened);
    layout.setSections(reopened.sections());
    table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    compareWidths(savedWidths);
}

void WordRegressionTests::findsResizeEdgesOnContinuedTables()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    editor.insertTable(18, 3);
    editor.toggleTableHeader();
    const auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QCOMPARE(table->format().headerRowCount(), 1);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    PageSection section;
    section.paper = QSizeF(360, 260);
    section.margins = QMarginsF(24, 24, 24, 24);
    layout.setSections({section});
    QVERIFY(layout.pages().size() > 2);

    using Edge = DocumentLayout::TableResizeEdge;
    const auto column = layout.locateCursor(table->cellAt(0, 1).firstPosition()).rect.left() - 5.5;
    const auto &second = layout.pages().at(1);
    const auto repeatedHeader = layout.tableResizeGuideAt(1, QPointF(column, second.body.top() + 12), 3);
    QVERIFY(repeatedHeader);
    QCOMPARE(repeatedHeader->edge, Edge::Column);
    QCOMPARE(repeatedHeader->index, 0);
    QVERIFY(repeatedHeader->line.y1() >= second.body.top());
    QVERIFY(repeatedHeader->line.y2() <= second.body.bottom());
    QVERIFY(repeatedHeader->line.y2() > second.body.center().y());

    const auto &first = layout.pages().first();
    QVERIFY(!first.tablePageBorders.isEmpty());
    const auto cut = first.tablePageBorders.first().line.center();
    const auto cutGuide = layout.tableResizeGuideAt(0, cut, 3);
    QVERIFY(!cutGuide || cutGuide->edge != Edge::Row);

    bool foundContinuationRow = false;
    for (int row = 1; row < table->rows() - 1; ++row) {
        const auto current = layout.locateCursor(table->cellAt(row, 0).firstPosition());
        const auto next = layout.locateCursor(table->cellAt(row + 1, 0).firstPosition());
        if (current.page != 1 || next.page != 1)
            continue;
        const auto guide = layout.tableResizeGuideAt(1, QPointF(next.rect.left() + 30, next.rect.top() - 5.5), 3);
        QVERIFY(guide);
        QCOMPARE(guide->edge, Edge::Row);
        QCOMPARE(guide->index, row);
        foundContinuationRow = true;
        break;
    }
    QVERIFY(foundContinuationRow);
}

void WordRegressionTests::keepsEditableLineAfterInsertedTable()
{
    DocxFile file;
    PagedEditor editor;
    editor.resize(1060, 760);
    editor.load(file);
    editor.show();
    editor.insertTable(2, 2);
    const auto firstTable = [&] {
        return qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    };
    const auto *table = firstTable();
    QVERIFY(table);
    const auto following = table->lastPosition() + 1;
    QCOMPARE(editor.document().lastBlock().position(), following);
    QVERIFY(editor.document().lastBlock().text().isEmpty());

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto lastCell = layout.locateCursor(table->lastPosition());
    const auto afterTable = layout.locateCursor(following);
    QCOMPARE(afterTable.page, lastCell.page);
    QVERIFY(afterTable.rect.top() >= lastCell.rect.bottom());
    QCOMPARE(layout.positionAt(afterTable.page, afterTable.rect.center(), -1), following);

    for (int i = 0; i < 3; ++i)
        QTest::keyClick(&editor, Qt::Key_Tab);
    QVERIFY(editor.isInTable());
    QTest::keyClick(&editor, Qt::Key_Right);
    QVERIFY(!editor.isInTable());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"空表后的段落.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(path, error), qPrintable(error));
    QCOMPARE(reopened.model().body.blocks.size(), 2);
    const auto *paragraph = std::get_if<Paragraph>(&reopened.model().body.blocks.last());
    QVERIFY(paragraph);
    QVERIFY(paragraph->runs.isEmpty());

    editor.load(reopened);
    layout.setSections(reopened.sections());
    table = firstTable();
    QVERIFY(table);
    const auto line = layout.locateCursor(table->lastPosition() + 1);
    QCOMPARE(line.page, 0);
    const qreal scale = editor.logicalDpiX() / 96.0;
    const qreal paperWidth = reopened.sections().first().paper.width() * scale;
    const qreal left = qMax(24.0, (editor.viewport()->width() - paperWidth) / 2);
    const auto target = (QPointF(left, 24) + line.rect.center() * scale).toPoint();
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, target);
    QVERIFY(!editor.isInTable());
    QTest::keyClicks(&editor, "Below");
    QCOMPARE(editor.document().lastBlock().text(), u"Below"_s);
}

void WordRegressionTests::editsCrossParagraphBookmarksAndPreservesLeadingPageBreaks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"封面.docx"_s);
    const auto savedPath = directory.filePath(u"封面编辑.docx"_s);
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
  <w:p><w:bookmarkStart w:id="1" w:name="_Toc1"/>
   <w:r><w:rPr><w:b/><w:sz w:val="44"/></w:rPr><w:t>Project title</w:t></w:r>
  </w:p>
  <w:p><w:bookmarkStart w:id="2" w:name="_Toc2"/>
   <w:r><w:t>Subtitle</w:t></w:r><w:bookmarkEnd w:id="1"/><w:bookmarkEnd w:id="2"/>
  </w:p>
  <w:p><w:r><w:br w:type="page"/></w:r><w:r><w:t>First chapter</w:t></w:r></w:p>
  <w:p><w:r><w:t>First chapter text</w:t></w:r></w:p>
  <w:p><w:r><w:lastRenderedPageBreak/><w:br w:type="page"/><w:t>Second chapter</w:t></w:r></w:p>
  <w:p><w:r><w:t>Second chapter text</w:t></w:r></w:p>
  <w:sectPr/>
 </w:body>
</w:document>)";
    QVERIFY2(writeZip(path, original, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    const auto &document = editor.document();
    const auto title = document.begin();
    const auto subtitle = title.next();
    const auto firstChapter = subtitle.next();
    const auto secondChapter = firstChapter.next().next();
    QCOMPARE(title.text(), u"Project title"_s);
    QCOMPARE(subtitle.text(), u"Subtitle"_s);
    QCOMPARE(firstChapter.text(), u"First chapter"_s);
    QCOMPARE(secondChapter.text(), u"Second chapter"_s);
    QCOMPARE(title.begin().fragment().charFormat().fontPointSize(), 22.0);
    QCOMPARE(title.begin().fragment().charFormat().fontWeight(), int(QFont::Bold));
    QVERIFY(!title.begin().fragment().charFormat().fontItalic());
    for (const auto &block : {title, subtitle, firstChapter, secondChapter})
        QVERIFY(!DocumentBlock::isProtected(block));
    QCOMPARE(file.bookmarkSource(u"_Toc1"_s), 0);
    QCOMPARE(file.bookmarkSource(u"_Toc2"_s), 1);
    QCOMPARE(editor.pageCount(), 3);
    editor.jumpToText(firstChapter.position());
    QCOMPARE(editor.currentPage(), 2);
    editor.jumpToText(secondChapter.position());
    QCOMPARE(editor.currentPage(), 3);

    QVERIFY2(file.save(savedPath, document, error), qPrintable(error));
    ZipPackage unchanged;
    QVERIFY2(readZip(savedPath, unchanged, error), qPrintable(error));
    QCOMPARE(unchanged, original);

    editor.jumpToText(title.position());
    QTest::keyClicks(&editor, "Edited ");
    editor.jumpToText(subtitle.position());
    QTest::keyClicks(&editor, "Edited ");
    editor.jumpToText(firstChapter.position());
    editor.alignText(Qt::AlignHCenter);
    editor.jumpToText(secondChapter.position());
    editor.alignText(Qt::AlignHCenter);
    QVERIFY2(file.save(savedPath, document, error), qPrintable(error));
    ZipPackage edited;
    QVERIFY2(readZip(savedPath, edited, error), qPrintable(error));
    const auto body = edited.value(main);
    QCOMPARE(body.count("bookmarkStart"), 2);
    QCOMPARE(body.count("bookmarkEnd"), 2);
    QCOMPARE(body.count("pageBreakBefore"), 2);
    QVERIFY(!body.contains("w:type=\"page\""));

    DocxFile reopened;
    QVERIFY2(reopened.open(savedPath, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(document.begin().text(), u"Edited Project title"_s);
    QCOMPARE(document.begin().next().text(), u"Edited Subtitle"_s);
    QCOMPARE(reopened.bookmarkSource(u"_Toc1"_s), 0);
    QCOMPARE(reopened.bookmarkSource(u"_Toc2"_s), 1);
    QCOMPARE(editor.pageCount(), 3);
    editor.jumpToText(document.find(u"First chapter"_s).selectionStart());
    QCOMPARE(editor.currentPage(), 2);
    editor.jumpToText(document.find(u"Second chapter"_s).selectionStart());
    QCOMPARE(editor.currentPage(), 3);
}

void WordRegressionTests::editsHeadingWithLeadingAndInlineBookmarkEnds()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"heading.docx"_s);
    const auto savedPath = directory.filePath(u"heading-edited.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    QVERIFY2(blank.save(path, empty, error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    const auto main = u"word/document.xml"_s;
    package[main] = R"(
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>
  <w:p><w:bookmarkStart w:id="1" w:name="Earlier"/><w:r><w:t>Lead</w:t></w:r></w:p>
  <w:p>
    <w:pPr><w:outlineLvl w:val="0"/></w:pPr>
    <w:bookmarkStart w:id="2" w:name="Point"/>
    <w:bookmarkStart w:id="3" w:name="_TocChapter"/>
    <w:bookmarkStart w:id="4" w:name="_TocAlternate"/>
    <w:bookmarkEnd w:id="1"/><w:bookmarkEnd w:id="2"/>
    <w:r><w:rPr><w:b/></w:rPr><w:t xml:space="preserve">System </w:t></w:r>
    <w:bookmarkEnd w:id="3"/>
    <w:r><w:rPr><w:b/></w:rPr><w:t>overview</w:t></w:r>
    <w:bookmarkEnd w:id="4"/>
  </w:p>
  <w:sectPr/>
</w:body></w:document>)";
    QVERIFY2(writeZip(path, package, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    const auto heading = editor.document().begin().next();
    QCOMPARE(heading.text(), u"System overview"_s);
    QVERIFY(!DocumentBlock::isProtected(heading));
    QCOMPARE(heading.begin().fragment().charFormat().fontWeight(), int(QFont::Bold));
    QCOMPARE(file.bookmarkSource(u"_TocChapter"_s), 1);
    QCOMPARE(file.bookmarkSource(u"_TocAlternate"_s), 1);

    editor.jumpToText(heading.position());
    QTest::keyClicks(&editor, "Updated ");
    editor.jumpToText(heading.position(), heading.position() + int(heading.text().size()));
    editor.clearFormatting();
    QVERIFY2(file.save(savedPath, editor.document(), error), qPrintable(error));
    ZipPackage saved;
    QVERIFY2(readZip(savedPath, saved, error), qPrintable(error));
    QDomDocument xml;
    QVERIFY(xml.setContent(saved.value(main)));
    const auto edited = xml.documentElement().firstChildElement(u"w:body"_s)
        .firstChildElement(u"w:p"_s).nextSiblingElement(u"w:p"_s);
    QStringList markers;
    QString text;
    for (auto node = edited.firstChildElement(); !node.isNull(); node = node.nextSiblingElement()) {
        if (node.tagName() == u"w:r") {
            text += node.text();
        } else if (node.tagName() == u"w:bookmarkStart" || node.tagName() == u"w:bookmarkEnd") {
            markers.append(node.tagName() + u':' + node.attribute(u"w:id"_s) + u'@' + QString::number(text.size()));
        }
    }
    QCOMPARE(text, u"Updated System overview"_s);
    QCOMPARE(markers, (QStringList{u"w:bookmarkStart:2@0"_s, u"w:bookmarkStart:3@0"_s, u"w:bookmarkStart:4@0"_s,
                                   u"w:bookmarkEnd:1@0"_s, u"w:bookmarkEnd:2@0"_s,
                                   u"w:bookmarkEnd:3@15"_s, u"w:bookmarkEnd:4@23"_s}));

    DocxFile reopened;
    QVERIFY2(reopened.open(savedPath, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(editor.document().begin().next().text(), text);
    QVERIFY(!DocumentBlock::isProtected(editor.document().begin().next()));
    QCOMPARE(reopened.bookmarkSource(u"_TocChapter"_s), 1);
}

void WordRegressionTests::editsCaptionsAndLegacyHyperlinks()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"fields.docx"_s);
    const auto savedPath = directory.filePath(u"fields-edited.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument empty;
    blank.populate(empty);
    QVERIFY2(blank.save(path, empty, error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    const auto main = u"word/document.xml"_s;
    package[main] = R"(
<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>
 <w:p>
  <w:r><w:t xml:space="preserve">Figure </w:t></w:r>
  <w:r><w:rPr><w:b/></w:rPr><w:fldChar w:fldCharType="begin"/></w:r>
  <w:r><w:rPr><w:b/></w:rPr><w:instrText xml:space="preserve"> STYLEREF 1 \s </w:instrText></w:r>
  <w:r><w:rPr><w:b/></w:rPr><w:fldChar w:fldCharType="separate"/></w:r>
  <w:r><w:rPr><w:b/></w:rPr><w:t>4</w:t></w:r>
  <w:r><w:rPr><w:b/></w:rPr><w:fldChar w:fldCharType="end"/></w:r>
  <w:r><w:noBreakHyphen/></w:r>
  <w:fldSimple w:instr=" SEQ Figure \* ARABIC "><w:r><w:t>1</w:t></w:r></w:fldSimple>
  <w:r><w:t xml:space="preserve"> Architecture</w:t></w:r>
 </w:p>
 <w:p>
  <w:r><w:t xml:space="preserve">See </w:t></w:r>
  <w:r><w:fldChar w:fldCharType="begin"/></w:r>
  <w:r><w:instrText xml:space="preserve"> HYPERLINK "https://example.com/standard" \t "_blank" </w:instrText></w:r>
  <w:r><w:fldChar w:fldCharType="separate"/></w:r>
  <w:r><w:rPr><w:i/></w:rPr><w:t>the standard</w:t></w:r>
  <w:r><w:fldChar w:fldCharType="end"/></w:r>
  <w:r><w:t>.</w:t></w:r>
 </w:p>
 <w:p>
  <w:fldSimple w:instr=' HYPERLINK \l "Section" '><w:r><w:t>Jump</w:t></w:r></w:fldSimple>
 </w:p>
 <w:p><w:bookmarkStart w:id="1" w:name="Section"/><w:r><w:t>Target</w:t></w:r><w:bookmarkEnd w:id="1"/></w:p>
 <w:sectPr/>
</w:body></w:document>)";
    QVERIFY2(writeZip(path, package, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    const auto &document = editor.document();
    const auto caption = document.begin();
    const auto citation = caption.next();
    QCOMPARE(caption.text(), u"Figure 4\u20111 Architecture"_s);
    QCOMPARE(citation.text(), u"See the standard."_s);
    QVERIFY(!DocumentBlock::isProtected(caption));
    QVERIFY(!DocumentBlock::isProtected(citation));
    const auto link = document.find(u"the standard"_s);
    QVERIFY(link.charFormat().fontItalic());
    QCOMPARE(link.charFormat().anchorHref(), u"https://example.com/standard"_s);
    QCOMPARE(document.find(u"Jump"_s).charFormat().anchorHref(), u"#Section"_s);

    editor.jumpToText(caption.position() + caption.length() - 1);
    QTest::keyClicks(&editor, " diagram");
    editor.jumpToText(citation.position());
    QTest::keyClicks(&editor, "Please ");
    QVERIFY2(file.save(savedPath, document, error), qPrintable(error));
    ZipPackage saved;
    QVERIFY2(readZip(savedPath, saved, error), qPrintable(error));
    const auto xml = saved.value(main);
    QVERIFY(xml.contains("STYLEREF 1 \\s"));
    QVERIFY(xml.contains("SEQ Figure \\* ARABIC"));
    QVERIFY(xml.contains("noBreakHyphen"));
    QVERIFY(xml.contains("\\t &quot;_blank&quot;"));

    DocxFile reopened;
    QVERIFY2(reopened.open(savedPath, error), qPrintable(error));
    editor.load(reopened);
    QCOMPARE(document.begin().text(), u"Figure 4\u20111 Architecture diagram"_s);
    QCOMPARE(document.begin().next().text(), u"Please See the standard."_s);
    const auto reopenedLink = document.find(u"the standard"_s);
    QCOMPARE(reopenedLink.charFormat().anchorHref(), u"https://example.com/standard"_s);
    editor.jumpToText(reopenedLink.selectionStart() + 1);
    editor.clearHyperlink();
    QVERIFY2(reopened.save(savedPath, document, error), qPrintable(error));
    DocxFile withoutLink;
    QVERIFY2(withoutLink.open(savedPath, error), qPrintable(error));
    editor.load(withoutLink);
    QVERIFY(!document.find(u"the standard"_s).charFormat().isAnchor());
    QCOMPARE(document.find(u"Jump"_s).charFormat().anchorHref(), u"#Section"_s);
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
        <w:tr><w:trPr><w:cantSplit/><w:trHeight w:val="440" w:hRule="atLeast"/></w:trPr><w:tc><w:tcPr><w:gridSpan w:val="2"/></w:tcPr><w:p><w:r><w:t>Merged cell</w:t></w:r></w:p></w:tc></w:tr>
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

void WordRegressionTests::laysOutCenteredFixedTableAcrossPages()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"centered-table.docx"_s);
    DocxFile blank;
    QTextDocument blankDocument;
    blank.populate(blankDocument);
    QString error;
    QVERIFY2(blank.save(path, blankDocument, error), qPrintable(error));

    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    const QByteArray lines = QByteArray("<w:br/><w:t>Continuation text</w:t>").repeated(10);
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
      <w:body><w:tbl>
        <w:tblPr><w:tblW w:w="0" w:type="auto"/><w:jc w:val="center"/><w:tblLayout w:type="fixed"/></w:tblPr>
        <w:tblGrid><w:gridCol w:w="1800"/><w:gridCol w:w="4800"/></w:tblGrid>
        <w:tr><w:trPr><w:cantSplit/><w:trHeight w:val="800" w:hRule="exact"/></w:trPr>
          <w:tc><w:p><w:r><w:t>Title in the margin</w:t></w:r></w:p></w:tc>
          <w:tc><w:p><w:r><w:t>Details</w:t></w:r></w:p></w:tc>
        </w:tr>
        <w:tr>
          <w:tc><w:tcPr><w:vAlign w:val="center"/></w:tcPr><w:p><w:r><w:t>Summary</w:t></w:r></w:p></w:tc>
          <w:tc><w:p><w:pPr><w:spacing w:line="560" w:lineRule="exact"/></w:pPr><w:r><w:t>Continuation text</w:t>)"
        + lines + R"(</w:r></w:p></w:tc></w:tr>
        <w:tr>
          <w:tc><w:p><w:pPr><w:spacing w:line="1120" w:lineRule="exact"/></w:pPr>
            <w:r><w:t>Next row</w:t></w:r></w:p></w:tc>
          <w:tc><w:p><w:pPr><w:spacing w:line="1120" w:lineRule="exact"/></w:pPr>
            <w:r><w:t>After the page break</w:t></w:r></w:p></w:tc>
        </w:tr>
      </w:tbl><w:sectPr><w:pgSz w:w="9000" w:h="5400"/>
        <w:pgMar w:top="600" w:bottom="705" w:left="1800" w:right="1800" w:footer="480"/>
      </w:sectPr></w:body></w:document>)";
    QVERIFY2(writeZip(path, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.resize(850, 550);
    editor.load(file);
    editor.show();
    auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    QVERIFY(file.tables().isEmpty());
    const auto &layout = editor.layoutForPrinting();
    const auto &page = layout.pages().first();
    QCOMPARE(page.body, QRectF(120, 40, 360, 273));
    QVERIFY(layout.pages().size() > 1);
    QVERIFY(page.splitTableBottom > 200);
    QVERIFY(page.splitTableBottom + 5 < page.body.bottom());
    const auto label = table->cellAt(1, 0);
    const auto caret = layout.locateCursor(label.firstPosition());
    QCOMPARE(caret.page, 0);
    QVERIFY(caret.rect.top() > 150 && caret.rect.top() < 210);
    QCOMPARE(layout.positionAt(0, caret.rect.center(), -1), label.firstPosition());

    QImage image(page.paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        layout.drawPage(painter, 0, QPalette());
    }
    const auto countDark = [](const QImage &painted, int y) {
        int dark = 0;
        for (int x = 0; x < painted.width(); ++x)
            dark += painted.pixelColor(x, y).lightness() < 210;
        return dark;
    };
    const int cut = qRound(page.splitTableBottom);
    int width = 0;
    for (int y = qCeil(page.body.top()); y < cut - 3; ++y)
        width = qMax(width, countDark(image, y));
    QVERIFY2(qAbs(width - 440) <= 3, qPrintable(QString::number(width)));
    QVERIFY(qMax(countDark(image, cut - 1), countDark(image, cut - 2)) > 430);
    QCOMPARE(countDark(image, cut + 3), 0);

    // The second page finishes the split row, but the next row cannot fit.
    // Its closing border must follow the finished row instead of the body margin.
    const auto rowEnd = layout.locateCursor(table->cellAt(1, 1).lastPosition());
    const auto nextRow = layout.locateCursor(table->cellAt(2, 1).firstPosition());
    QCOMPARE(rowEnd.page, 1);
    QCOMPARE(nextRow.page, 2);
    const auto &continued = layout.pages().at(1);
    const auto continuedCut = continued.splitTableBottom - continued.paper.height();
    QVERIFY(continuedCut >= rowEnd.rect.bottom());
    QVERIFY2(continuedCut + 8 < continued.body.bottom(), qPrintable(QString::number(continuedCut)));
    QImage secondPage(image.size(), image.format());
    secondPage.fill(Qt::white);
    {
        QPainter painter(&secondPage);
        layout.drawPage(painter, 1, QPalette());
    }
    const int cutOnSecondPage = qRound(continuedCut);
    QVERIFY(qMax(countDark(secondPage, cutOnSecondPage - 1), countDark(secondPage, cutOnSecondPage - 2)) > 430);
    QCOMPARE(countDark(secondPage, cutOnSecondPage + 4), 0);

    const auto title = table->cellAt(0, 0).firstCursorPosition();
    const auto titleCaret = layout.locateCursor(title.position());
    const auto titleLines = layout.linesForParagraph(title.position());
    QVERIFY(!titleLines.isEmpty());
    const QRect marginText(qFloor(titleCaret.rect.left()) - 2, qFloor(titleLines.first().box.top()),
                           qFloor(page.body.left() - titleCaret.rect.left()) + 2,
                           qCeil(titleLines.first().box.height()));
    QVERIFY(marginText.width() > 20);
    const QColor highlight(u"#c9dcfa"_s);
    const auto darkInk = [&marginText](const QImage &pageImage) {
        int pixels = 0;
        for (int y = marginText.top(); y <= marginText.bottom(); ++y)
            for (int x = marginText.left(); x <= marginText.right(); ++x)
                pixels += pageImage.pixelColor(x, y).lightness() < 120;
        return pixels;
    };
    const int originalInk = darkInk(image);
    QVERIFY(originalInk > 25);
    const auto renderSelection = [&](const QList<QTextCursor> &selections) {
        QImage selected(image.size(), image.format());
        selected.fill(Qt::white);
        QPainter painter(&selected);
        layout.drawPage(painter, 0, QPalette(), selections, highlight);
        painter.end();
        return selected;
    };
    auto textRange = title;
    textRange.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, 3);
    const auto textSelection = renderSelection({textRange});
    QVERIFY(darkInk(textSelection) >= originalInk * 0.9);
    const auto marginHasHighlight = [&marginText, &highlight](const QImage &painted) {
        for (int y = marginText.top(); y <= marginText.bottom(); ++y)
            for (int x = marginText.left(); x <= marginText.right(); ++x)
                if (painted.pixelColor(x, y) == highlight)
                    return true;
        return false;
    };
    QVERIFY(marginHasHighlight(textSelection));
    layout.showCellSelection({{table->firstPosition(), QRect(0, 0, table->columns(), table->rows())}}, highlight);
    textRange.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    const auto cellSelection = renderSelection({textRange});
    QVERIFY(darkInk(cellSelection) >= originalInk * 0.9);
    QVERIFY(marginHasHighlight(cellSelection));
    layout.showCellSelection({}, {});

    const auto point = editor.viewPage(1).paper.topLeft() + caret.rect.center() * editor.viewScale();
    QVERIFY(editor.viewport()->rect().contains(point.toPoint()));
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, point.toPoint());
    QVERIFY(editor.isInTable());
    QVERIFY(editor.canEdit());
    QInputMethodEvent input;
    input.setCommitString(u"已改"_s);
    QApplication::sendEvent(&editor, &input);
    QCOMPARE(label.firstCursorPosition().block().text(), u"已改Summary"_s);
    editor.undo();
    QCOMPARE(label.firstCursorPosition().block().text(), u"Summary"_s);
    editor.redo();
    QCOMPARE(label.firstCursorPosition().block().text(), u"已改Summary"_s);

    const auto savedPath = directory.filePath(u"edited-table.docx"_s);
    QVERIFY2(file.save(savedPath, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(savedPath, error), qPrintable(error));
    QVERIFY(reopened.tables().isEmpty());
    QTextDocument saved;
    reopened.populate(saved);
    const auto *savedTable = qobject_cast<QTextTable *>(saved.rootFrame()->childFrames().value(0));
    QVERIFY(savedTable);
    QCOMPARE(savedTable->cellAt(1, 0).firstCursorPosition().block().text(), u"已改Summary"_s);
    ZipPackage savedParts;
    QVERIFY2(readZip(savedPath, savedParts, error), qPrintable(error));
    QDomDocument xml;
    QVERIFY(xml.setContent(savedParts.value(u"word/document.xml"_s)));
    const auto row = xml.elementsByTagName(u"w:trPr"_s).item(0);
    QVERIFY(!row.namedItem(u"w:cantSplit"_s).isNull());
    QCOMPARE(row.namedItem(u"w:trHeight"_s).toElement().attribute(u"w:hRule"_s), u"exact"_s);
}

void WordRegressionTests::inheritsRowCellMargins()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"row-margins.docx"_s);
    DocxFile blank;
    QTextDocument blankDocument;
    blank.populate(blankDocument);
    QString error;
    QVERIFY2(blank.save(path, blankDocument, error), qPrintable(error));

    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
      <w:body><w:tbl>
        <w:tblPr><w:jc w:val="center"/><w:tblLayout w:type="fixed"/><w:tblCellMar>
          <w:top w:w="30" w:type="dxa"/><w:left w:w="28" w:type="dxa"/><w:right w:w="90" w:type="dxa"/>
        </w:tblCellMar></w:tblPr>
        <w:tblGrid><w:gridCol w:w="1801"/><w:gridCol w:w="1853"/></w:tblGrid>
        <w:tr><w:tc><w:p><w:r><w:t>Default</w:t></w:r></w:p></w:tc><w:tc><w:p/></w:tc></w:tr>
        <w:tr><w:tblPrEx><w:tblCellMar>
          <w:start w:w="108" w:type="dxa"/><w:bottom w:w="75" w:type="dxa"/>
        </w:tblCellMar></w:tblPrEx><w:trPr><w:cantSplit/></w:trPr>
          <w:tc><w:p><w:r><w:t>Row</w:t></w:r></w:p></w:tc>
          <w:tc><w:tcPr><w:tcMar><w:top w:w="45" w:type="dxa"/><w:end w:type="nil"/></w:tcMar></w:tcPr>
            <w:p><w:r><w:t>Cell</w:t></w:r></w:p></w:tc>
        </w:tr>
      </w:tbl><w:sectPr/></w:body></w:document>)";
    QVERIFY2(writeZip(path, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.load(file);
    const auto verify = [](QTextDocument &document) {
        const auto *table = qobject_cast<QTextTable *>(document.rootFrame()->childFrames().value(0));
        QVERIFY(table);
        const auto margins = [table](int row, int column) {
            const auto format = table->cellAt(row, column).format().toTableCellFormat();
            return QMarginsF(format.leftPadding(), format.topPadding(), format.rightPadding(), format.bottomPadding());
        };
        QCOMPARE(margins(0, 0), QMarginsF(28.0 / 15, 2, 6, 0));
        QCOMPARE(margins(1, 0), QMarginsF(7.2, 2, 6, 5));
        QCOMPARE(margins(1, 1), QMarginsF(7.2, 3, 0, 5));
    };
    verify(editor.document());
    auto *table = qobject_cast<QTextTable *>(editor.document().rootFrame()->childFrames().value(0));
    QVERIFY(table);
    const auto cell = table->cellAt(1, 1);
    const auto &layout = editor.layoutForPrinting();
    const auto widths = layout.tableColumnWidths(table->firstPosition());
    QCOMPARE(widths.size(), 2);
    QVERIFY(qAbs(widths.at(0) - 1801.0 / 15) < 0.03);
    QVERIFY(qAbs(widths.at(1) - 1853.0 / 15) < 0.03);
    const auto cursor = layout.locateCursor(cell.firstPosition());
    QCOMPARE(layout.positionAt(cursor.page, cursor.rect.center(), -1), cell.firstPosition());

    auto edit = cell.firstCursorPosition();
    edit.insertText(u"Edited "_s);
    const auto saved = directory.filePath(u"edited.docx"_s);
    QVERIFY2(file.save(saved, editor.document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(saved, error), qPrintable(error));
    QTextDocument document;
    reopened.populate(document);
    verify(document);
    QVERIFY(document.toPlainText().contains(u"Edited Cell"));
    QVERIFY2(readZip(saved, parts, error), qPrintable(error));
    QVERIFY(parts.value(u"word/document.xml"_s).contains("<w:tblPrEx"));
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
    const auto lastCell = layout.locateCursor(table->lastPosition());
    QVERIFY(lastCell.page > 0);
    const auto following = layout.locateCursor(table->lastPosition() + 1);
    QCOMPARE(following.page, layout.pages().size() - 1);
    QVERIFY(following.page == lastCell.page || following.page == lastCell.page + 1);
    QCOMPARE(layout.positionAt(following.page, following.rect.center(), -1), table->lastPosition() + 1);

    int rules = 0;
    for (int page = 0; page <= lastCell.page; ++page) {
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
    QCOMPARE(editor.drawingEntries().last().drawing->image.pixels().pixelColor(1, 1), QColor(Qt::magenta));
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
    DocxFile file;
    editor->load(file);
    editor->insertShape(ShapePreset::Ellipse, u"椭圆"_s);
    drawOnPage(*editor, file, {20, 25}, {150, 95});
    editor->insertShape(ShapePreset::Star, u"星星"_s);
    drawOnPage(*editor, file, {170, 25}, {300, 95});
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
    const auto output = folder.filePath(u"visibility.docx"_s);
    QString error;
    QVERIFY2(file.save(output, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor->load(reopened);
    QVERIFY(editor->drawingEntries().first().drawing->hidden);
}

void WordRegressionTests::formatsShapeRunsThroughEditor()
{
    MainWindow window;
    window.resize(1120, 780);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    DocxFile file;
    editor->load(file);
    QTest::keyClicks(editor, "Body");
    editor->insertShape(ShapePreset::Rectangle, u"混排形状"_s);
    drawOnPage(*editor, file, {30, 45}, {325, 170});
    QTest::keyClicks(editor, "Alpha ");
    QInputMethodEvent ime;
    ime.setCommitString(u"中文"_s);
    QApplication::sendEvent(editor, &ime);
    QVERIFY(editor->isEditingTextBox() && editor->canFormat());
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Alpha 中文"_s);

    const auto selectStart = [&](int length) {
        QTest::keyClick(editor, Qt::Key_Home);
        for (int i = 0; i < length; ++i)
            QTest::keyClick(editor, Qt::Key_Right, Qt::ShiftModifier);
        QVERIFY(editor->textBoxHasSelection());
    };
    selectStart(5);
    tabs->setCurrentIndex(0);
    auto *font = ribbonCombo(window, u"字体");
    auto *size = ribbonCombo(window, u"字号");
    QVERIFY(font && size && font->isEnabled() && size->isEnabled());
    const auto pickSize = [&](int points) {
        const int index = size->findData(double(points));
        QVERIFY(index >= 0);
        QVERIFY(QMetaObject::invokeMethod(size, "activated", Q_ARG(int, index)));
    };
    pickSize(22);
    QTextCharFormat emphasis;
    emphasis.setFontWeight(QFont::Bold);
    emphasis.setFontFamilies({u"Times New Roman"_s});
    emphasis.setProperty(DocumentBlock::LatinFont, u"Times New Roman"_s);
    emphasis.setForeground(Qt::red);
    editor->formatText(emphasis);
    QCOMPARE(editor->characterFormat().fontPointSize(), 22.0);
    const auto snapshot = editor->selectedShape()->text->paragraphs.first();
    QVERIFY(snapshot.runs.size() >= 2);
    QCOMPARE(snapshot.runs.first().text, u"Alpha"_s);
    QCOMPARE(snapshot.runs.first().format.fontWeight(), int(QFont::Bold));
    QCOMPARE(snapshot.runs.first().format.foreground().color(), QColor(Qt::red));
    QCOMPARE(snapshot.runs.last().text, u" 中文"_s);
    QVERIFY(snapshot.runs.last().format.fontPointSize() != 22.0);
    editor->undo();
    QCOMPARE(editor->selectedShape()->text->paragraphs.first().runs.first().format.fontPointSize(), 22.0);
    editor->redo();
    QCOMPARE(editor->selectedShape()->text->paragraphs.first().runs.first().format.foreground().color(), QColor(Qt::red));

    // The shape uses the same paragraph command as body text.
    editor->alignText(Qt::AlignHCenter);
    QCOMPARE(editor->selectedShape()->text->paragraphs.first().format.alignment(), Qt::Alignment(Qt::AlignHCenter));
    auto body = editor->document().toRawText();
    body.remove(QChar::ObjectReplacementCharacter);
    QCOMPARE(body, u"Body"_s);

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    QString error;
    const auto originalPath = folder.filePath(u"shape-runs.docx"_s);
    QVERIFY2(file.save(originalPath, editor->document(), error), qPrintable(error));
    DocxFile opened;
    QVERIFY2(opened.open(originalPath, error), qPrintable(error));
    editor->load(opened);
    const auto entry = editor->drawingEntries().first();
    const auto &restored = entry.drawing->shape->text->paragraphs.first();
    QCOMPARE(restored.plainText(), u"Alpha 中文"_s);
    QCOMPARE(restored.format.alignment(), Qt::Alignment(Qt::AlignHCenter));
    QCOMPARE(restored.runs.first().format.fontPointSize(), 22.0);
    QCOMPARE(restored.runs.first().format.fontWeight(), int(QFont::Bold));
    QCOMPARE(restored.runs.first().format.foreground().color(), QColor(Qt::red));
    QCOMPARE(restored.runs.first().format.fontFamilies().toStringList().first(), u"Times New Roman"_s);
    QVERIFY(restored.runs.last().format.fontPointSize() != 22.0);

    editor->selectDrawingFromPane(entry.position);
    editor->editSelectedTextBox();
    QTest::keyClick(editor, Qt::Key_End);
    QTest::keyClick(editor, Qt::Key_Left, Qt::ShiftModifier);
    QTest::keyClick(editor, Qt::Key_Left, Qt::ShiftModifier);
    QTextCharFormat chinese;
    chinese.setFontPointSize(17);
    chinese.setFontFamilies({u"Songti SC"_s});
    chinese.setProperty(DocumentBlock::EastAsianFont, u"Songti SC"_s);
    chinese.setForeground(Qt::blue);
    editor->formatText(chinese);
    editor->copy();
    QVERIFY(QApplication::clipboard()->mimeData()->hasHtml());
    QCOMPARE(QApplication::clipboard()->text(), u"中文"_s);

    const auto updatedPath = folder.filePath(u"updated-shape-runs.docx"_s);
    QVERIFY2(opened.save(updatedPath, editor->document(), error), qPrintable(error));
    DocxFile updated;
    QVERIFY2(updated.open(updatedPath, error), qPrintable(error));
    editor->load(updated);
    const auto revised = editor->drawingEntries().first().drawing->shape->text->paragraphs.first();
    QCOMPARE(revised.plainText(), u"Alpha 中文"_s);
    QCOMPARE(revised.runs.first().format.fontPointSize(), 22.0);
    QCOMPARE(revised.runs.last().text, u"中文"_s);
    QCOMPARE(revised.runs.last().format.fontPointSize(), 17.0);
    QCOMPARE(revised.runs.last().format.foreground().color(), QColor(Qt::blue));
    QCOMPARE(revised.runs.last().format.stringProperty(DocumentBlock::EastAsianFont), u"Songti SC"_s);

    editor->selectDrawingFromPane(editor->drawingEntries().first().position);
    editor->editSelectedTextBox();
    QTest::keyClick(editor, Qt::Key_Return);
    editor->paste();
    const auto pasted = editor->selectedShape()->text->paragraphs;
    QCOMPARE(pasted.size(), 2);
    QCOMPARE(pasted.last().plainText(), u"中文"_s);
    QCOMPARE(pasted.last().runs.first().format.fontPointSize(), 17.0);
    QCOMPARE(pasted.last().runs.first().format.foreground().color(), QColor(Qt::blue));
}

void WordRegressionTests::drawsAndEditsTextBoxInPage()
{
    MainWindow window;
    window.resize(1080, 760);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    QVERIFY(editor && tabs);
    DocxFile file;
    editor->load(file);
    QTest::keyClicks(editor, "Body");
    const auto button = [&](QStringView label) {
        const auto buttons = window.findChildren<QToolButton *>();
        const auto found = std::ranges::find_if(buttons, [label](const auto *tool) {
            return tool->isVisible() && tool->accessibleName() == label;
        });
        return found == buttons.end() ? nullptr : *found;
    };
    tabs->setCurrentIndex(1);
    auto *shapes = button(u"形状");
    QVERIFY(shapes && shapes->menu());
    const auto choices = shapes->menu()->actions();
    const auto horizontal = std::ranges::find_if(choices, [](const QAction *action) { return action->text() == u"绘制文本框"; });
    const auto vertical = std::ranges::find_if(choices, [](const QAction *action) { return action->text() == u"绘制竖排文本框"; });
    QVERIFY(horizontal != choices.end() && vertical != choices.end());
    auto *viewport = editor->viewport();
    (*horizontal)->trigger();
    QCOMPARE(viewport->cursor().shape(), Qt::CrossCursor);
    QTest::keyClick(editor, Qt::Key_Escape);
    QCOMPARE(editor->drawingEntries().size(), 0);

    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor->document(), device);
    layout.setSections(file.sections());
    const qreal scale = editor->logicalDpiX() / 96.0;
    const auto onScreen = [&](QPointF point) {
        const qreal paper = layout.pages().first().paper.width() * scale;
        const QPointF origin(qMax(24.0, (viewport->width() - paper) / 2) - editor->horizontalScrollBar()->value(),
                             24 - editor->verticalScrollBar()->value());
        return (origin + point * scale).toPoint();
    };
    const auto body = layout.pages().first().body;
    const auto from = onScreen(body.topLeft() + QPointF(35, 66));
    const auto to = onScreen(body.topLeft() + QPointF(242, 195));
    (*horizontal)->trigger();
    QTest::mousePress(viewport, Qt::LeftButton, Qt::NoModifier, from);
    QMouseEvent motion(QEvent::MouseMove, to, viewport->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(viewport, &motion);
    QTest::mouseRelease(viewport, Qt::LeftButton, Qt::NoModifier, to);
    QVERIFY(editor->isEditingTextBox());
    QCOMPARE(tabs->tabText(tabs->currentIndex()), u"文本框工具"_s);
    QVERIFY(!editor->findChild<QDialog *>(u"textRegionEditor"_s));
    QVERIFY(editor->selectedPicture()->anchor);
    QVERIFY(qAbs(editor->selectedPicture()->size.width() - 207) < 2);
    QVERIFY(button(u"更改形状") && button(u"形状样式") && button(u"文字方向") && button(u"对齐文本"));
    QTest::keyClicks(editor, "Hello");
    QTest::keyClick(editor, Qt::Key_Return);
    QInputMethodEvent composition(u"zhong"_s, {});
    QApplication::sendEvent(editor, &composition);
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Hello\n"_s);
    QInputMethodEvent commit;
    commit.setCommitString(u"中文输入"_s);
    QApplication::sendEvent(editor, &commit);
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Hello\n中文输入"_s);
    QCOMPARE(editor->document().toRawText().count(u"Body"), 1);
    QVERIFY(!editor->document().toRawText().contains(u"中文输入"));
    editor->undo();
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Hello\n"_s);
    editor->redo();
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Hello\n中文输入"_s);

    const auto runMenu = [&](QStringView tool, QStringView label) {
        auto *actionButton = button(tool);
        QVERIFY(actionButton && actionButton->menu());
        const auto actions = actionButton->menu()->actions();
        const auto action = std::ranges::find_if(actions, [label](const QAction *item) { return item->text() == label; });
        QVERIFY(action != actions.end());
        (*action)->trigger();
    };
    runMenu(u"对齐文本", u"居中");
    editor->setShapePreset(ShapePreset::RoundedRectangle);
    QCOMPARE(editor->selectedShape()->text->verticalAlignment, Qt::Alignment(Qt::AlignVCenter));
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(!editor->isEditingTextBox());

    (*vertical)->trigger();
    drawOnPage(*editor, file, {315, 65}, {409, 245});
    QVERIFY(editor->isEditingTextBox());
    QCOMPARE(editor->selectedShape()->text->direction, TextBoxDirection::Vertical);
    QInputMethodEvent verticalText;
    verticalText.setCommitString(u"竖排文本"_s);
    QApplication::sendEvent(editor, &verticalText);
    QCOMPARE(editor->selectedShape()->text->plainText(), u"竖排文本"_s);

    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const auto output = folder.filePath(u"textbox.docx"_s);
    QString error;
    QVERIFY2(file.save(output, editor->document(), error), qPrintable(error));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    editor->load(reopened);
    layout.setSections(reopened.sections());
    const auto entries = editor->drawingEntries();
    QCOMPARE(entries.size(), 2);
    const auto horizontalBox = std::ranges::find_if(entries, [](const auto &entry) { return entry.drawing->name == u"文本框"; });
    const auto verticalBox = std::ranges::find_if(entries, [](const auto &entry) { return entry.drawing->name == u"竖排文本框"; });
    QVERIFY(horizontalBox != entries.end() && verticalBox != entries.end());
    QVERIFY(horizontalBox->drawing->shape->textBox && verticalBox->drawing->shape->textBox);
    QCOMPARE(horizontalBox->drawing->shape->preset, ShapePreset::RoundedRectangle);
    QCOMPARE(horizontalBox->drawing->shape->text->verticalAlignment, Qt::Alignment(Qt::AlignVCenter));
    QCOMPARE(verticalBox->drawing->shape->text->direction, TextBoxDirection::Vertical);
    const auto &placed = layout.pages().first().pictures;
    const auto geometry = std::ranges::find(placed, horizontalBox->position, &PlacedPicture::position);
    QVERIFY(geometry != placed.end());
    QTest::mouseDClick(viewport, Qt::LeftButton, Qt::NoModifier, onScreen(geometry->rect.center()));
    QVERIFY(editor->isEditingTextBox());
    editor->selectAll();
    QVERIFY(editor->textBoxHasSelection());
    QVERIFY(invokeContextAction(*editor, {u"删除"_s}));
    QCOMPARE(editor->drawingEntries().size(), 2);
    QCOMPARE(editor->selectedShape()->text->plainText(), QString());
    editor->undo();
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Hello\n中文输入"_s);
    editor->selectAll();
    QTest::keyClicks(editor, "Edited");
    QCOMPARE(editor->selectedShape()->text->plainText(), u"Edited"_s);
    runMenu(u"文字方向", u"竖排");
    QVERIFY2(reopened.save(output, editor->document(), error), qPrintable(error));
    DocxFile edited;
    QVERIFY2(edited.open(output, error), qPrintable(error));
    editor->load(edited);
    const auto changed = editor->drawingEntries();
    const auto box = std::ranges::find_if(changed, [](const auto &entry) { return entry.drawing->name == u"文本框"; });
    QVERIFY(box != changed.end());
    QCOMPARE(box->drawing->shape->text->plainText(), u"Edited"_s);
    QCOMPARE(box->drawing->shape->text->direction, TextBoxDirection::Vertical);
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
    QCOMPARE(table->cellAt(0, 0).firstCursorPosition().block().begin().fragment().charFormat().objectType(),
             int(QTextFormat::NoObject));
    QTest::keyClick(&editor, Qt::Key_Tab);
    QTest::keyClicks(&editor, "English");
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().text(), u"English"_s);
    QCOMPARE(table->cellAt(0, 1).firstCursorPosition().block().begin().fragment().charFormat().objectType(),
             int(QTextFormat::NoObject));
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

void WordRegressionTests::laysOutWordParagraphDefaults()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"spacing.docx"_s);
    QString error;
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    QVERIFY(parts.value(u"word/_rels/document.xml.rels"_s).contains("Target=\"styles.xml\""));
    QVERIFY(parts.value(u"word/styles.xml"_s).contains("w:line=\"278\""));

    parts.remove(u"word/_rels/document.xml.rels"_s);
    parts.remove(u"word/styles.xml"_s);
    auto &contentTypes = parts[u"[Content_Types].xml"_s];
    QDomDocument types;
    QVERIFY(types.setContent(contentTypes));
    const auto root = types.documentElement();
    for (auto entry = root.firstChildElement(); !entry.isNull(); entry = entry.nextSiblingElement()) {
        if (entry.attribute(u"PartName"_s) == u"/word/styles.xml") {
            entry.parentNode().removeChild(entry);
            break;
        }
    }
    contentTypes = types.toByteArray();
    parts[u"word/document.xml"_s] = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:body>
    <w:p><w:r><w:rPr><w:rFonts w:ascii="Arial"/><w:sz w:val="44"/></w:rPr><w:t>&#x4e2d;&#x6587;</w:t></w:r></w:p>
    <w:p><w:r><w:rPr><w:rFonts w:ascii="Arial"/><w:sz w:val="44"/></w:rPr><w:t>&#x4e2d;&#x6587;</w:t></w:r></w:p>
    <w:p><w:pPr><w:spacing w:after="0" w:line="400" w:lineRule="exact"/></w:pPr><w:r><w:t>Fixed</w:t></w:r></w:p>
  </w:body>
</w:document>)";
    QVERIFY2(writeZip(path, parts, error), qPrintable(error));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    const auto &body = editor.document();
    const auto first = body.firstBlock().blockFormat();
    QCOMPARE(first.topMargin(), 0.0);
    QCOMPARE(first.bottomMargin(), 160.0 / 15);
    QCOMPARE(first.lineHeightType(), QTextBlockFormat::ProportionalHeight);
    QCOMPARE(first.lineHeight(), 278.0 * 100 / 240);
    QCOMPARE(body.lastBlock().blockFormat().bottomMargin(), 0.0);
    QCOMPARE(body.lastBlock().blockFormat().lineHeightType(), QTextBlockFormat::FixedHeight);

    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto firstLine = layout.linesForParagraph(0).first();
    const auto secondLine = layout.linesForParagraph(body.firstBlock().next().position()).first();
    const qreal expected = firstLine.box.height() * 278.0 / 240 * 83.0 / 64 + first.bottomMargin();
    QVERIFY(qAbs(secondLine.baseline - firstLine.baseline - expected) < 2.0);

    editor.applyGalleryStyle({u"NoSpacing", u"No Spacing", u"无间隔"});
    QVERIFY2(file.save(path, body, error), qPrintable(error));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    QCOMPARE(body.firstBlock().blockFormat().bottomMargin(), 0.0);
    QCOMPARE(body.firstBlock().blockFormat().lineHeight(), 100.0);
    QCOMPARE(body.firstBlock().next().blockFormat().lineHeight(), first.lineHeight());
}

void WordRegressionTests::calibratesMissingEastAsianFontAdvance()
{
    const auto families = QFontDatabase::families(QFontDatabase::SimplifiedChinese);
    if (families.isEmpty())
        QSKIP("No simplified Chinese fallback font is available");

    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument projected;
    QTextCursor cursor(&projected);
    QTextCharFormat source;
    source.setFontFamilies({families.first()});
    source.setProperty(DocumentBlock::EastAsianFont, u"HumpWord regression missing font"_s);
    source.setFontPointSize(14);
    source.setFontLetterSpacingType(QFont::AbsoluteSpacing);
    source.setFontLetterSpacing(0.4);
    auto font = source.font().resolve(projected.defaultFont());
    font.setLetterSpacing(QFont::AbsoluteSpacing, 0);
    const qreal em = 14 * device.logicalDpiY() / 72.0;
    const qreal advance = QFontMetricsF(font, &device).horizontalAdvance(u"田"_s);
    if (qAbs(em - advance) > em / 8)
        QSKIP("The available fallback has no full-width Han advance");

    const auto text = u"田，VLLM田"_s;
    WordFont::insertText(cursor, text, source, {CharacterSpacingControl::None, false}, &device);
    QCOMPARE(projected.toPlainText(), text);
    const auto at = [&cursor](int position) {
        cursor.setPosition(position + 1);
        return cursor.charFormat();
    };
    const qreal spacing = qAbs(em - advance) < 0.01 ? 0.4 : 0.4 + em - advance;
    QVERIFY(qAbs(at(0).fontLetterSpacing() - spacing) < 0.01);
    QCOMPARE(at(1), source);
    QCOMPARE(at(2), source);
    QVERIFY(qAbs(at(6).fontLetterSpacing() - spacing) < 0.01);
    QCOMPARE(source.fontLetterSpacing(), 0.4);

    QTextDocument legacy;
    QTextCursor legacyCursor(&legacy);
    WordFont::insertText(legacyCursor, text, source, {CharacterSpacingControl::None, true}, &device);
    QCOMPARE(legacy.begin().begin().fragment().charFormat(), source);
}

void WordRegressionTests::fitsJustifiedLineUsingPunctuationWhitespace()
{
    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QFont font;
    font.setPointSizeF(14);
    const auto fonts = QFontDatabase::families(QFontDatabase::SimplifiedChinese);
    const qreal em = font.pointSizeF() * device.logicalDpiY() / 72.0;
    bool found = false;
    for (const auto &family : fonts) {
        font.setFamily(family);
        const QFontMetricsF metrics(font, &device);
        const auto period = u"。"_s;
        if (metrics.horizontalAdvance(period) > qMax(em * .75, metrics.tightBoundingRect(period).right() + em / 16) + 2) {
            found = true;
            break;
        }
    }
    if (!found)
        QSKIP("No full-width period with adjustable whitespace is available");

    const auto prefix = u"文字排。版行"_s;
    const auto text = prefix + u"末尾内容仍按原来的字体排版"_s;
    QTextLayout measured(prefix, font, &device);
    QTextOption option;
    option.setUseDesignMetrics(true);
    measured.setTextOption(option);
    measured.beginLayout();
    auto line = measured.createLine();
    line.setLineWidth(1000);
    measured.endLayout();
    const qreal fullWidth = line.naturalTextWidth();
    const auto lineEnd = [&](qreal width, bool compact) {
        QTextDocument document;
        document.setDocumentMargin(0);
        document.setDefaultFont(font);
        document.setUseDesignMetrics(true);
        document.documentLayout()->setPaintDevice(&device);
        document.setTextWidth(width);
        QTextCursor cursor(&document);
        QTextBlockFormat format;
        format.setAlignment(Qt::AlignJustify);
        cursor.setBlockFormat(format);
        cursor.insertText(text);
        if (compact)
            WordFont::fitJustifiedPunctuation(cursor, width, device);
        document.size();
        return document.begin().layout()->lineAt(0).textLength();
    };
    QCOMPARE(lineEnd(fullWidth - 1.5, false), int(prefix.size()) - 1);
    QCOMPARE(lineEnd(fullWidth - 1.5, true), int(prefix.size()));
    QCOMPARE(lineEnd(fullWidth + 1, true), int(prefix.size()));
}

void WordRegressionTests::laysOutImportedPunctuationSpacing()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    DocxFile imported;
    const auto legacyPath = directory.filePath(u"spacing.doc"_s);
    QFile legacy(legacyPath);
    QVERIFY(legacy.open(QIODevice::WriteOnly));
    const auto fixture = legacyDocFixture(false, false, {}, LegacyDocLayout::Plain, true);
    QCOMPARE(legacy.write(fixture), fixture.size());
    legacy.close();
    QVERIFY2(imported.open(legacyPath, error), qPrintable(error));
    QCOMPARE(imported.model().settings.characterSpacingControl, CharacterSpacingControl::Punctuation);

    const auto path = directory.filePath(u"spacing.docx"_s);
    QTextDocument body;
    imported.populate(body);
    const QString text = u"甲，乙。（VLLM）丙"_s;
    QTextCursor edit(&body);
    edit.select(QTextCursor::Document);
    QTextCharFormat font;
    font.setFontPointSize(14);
    font.setFontFamilies({u"Arial"_s, u"宋体"_s});
    font.setProperty(DocumentBlock::LatinFont, u"Arial"_s);
    font.setProperty(DocumentBlock::EastAsianFont, u"宋体"_s);
    font.setProperty(DocumentBlock::FontHint, u"eastAsia"_s);
    edit.insertText(text, font);
    QVERIFY2(imported.save(path, body, error), qPrintable(error));

    ZipPackage parts;
    QVERIFY2(readZip(path, parts, error), qPrintable(error));
    QDomDocument settings;
    QVERIFY(settings.setContent(parts.value(u"word/settings.xml"_s)));
    QCOMPARE(settings.documentElement().firstChildElement(u"w:characterSpacingControl"_s).attribute(u"w:val"_s),
             u"compressPunctuation"_s);
    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    QCOMPARE(file.model().settings.characterSpacingControl, CharacterSpacingControl::Punctuation);
    file.populate(body);
    QCOMPARE(body.toPlainText(), text);
    const auto restored = body.find(u"VLLM"_s).charFormat();
    QCOMPARE(restored.stringProperty(DocumentBlock::LatinFont), u"Arial"_s);
    QCOMPARE(restored.stringProperty(DocumentBlock::EastAsianFont), u"宋体"_s);
    QCOMPARE(restored.stringProperty(DocumentBlock::FontHint), u"eastAsia"_s);

    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(body, device);
    layout.setSections(file.sections());
    const auto compressed = layout.linesForParagraph(0);
    QCOMPARE(compressed.size(), 1);
    const auto first = layout.locateCursor(2);
    QCOMPARE(layout.positionAt(first.page, first.rect.center(), -1), 2);
    const auto latinAdvance = [&layout] {
        return layout.locateCursor(9).rect.x() - layout.locateCursor(5).rect.x();
    };
    const qreal compressedLatin = latinAdvance();
    const auto markAdvance = [&layout](int offset) {
        return layout.locateCursor(offset + 1).rect.x() - layout.locateCursor(offset).rect.x();
    };
    const qreal compressedComma = markAdvance(text.indexOf(u'，'));
    const qreal compressedBracket = markAdvance(text.indexOf(u'）'));

    auto preference = settings.documentElement().firstChildElement(u"w:characterSpacingControl"_s);
    preference.setAttribute(u"w:val"_s, u"doNotCompress"_s);
    parts.insert(u"word/settings.xml"_s, settings.toByteArray(-1));
    const auto uncompressedPath = directory.filePath(u"spacing-off.docx"_s);
    QVERIFY2(writeZip(uncompressedPath, parts, error), qPrintable(error));
    QVERIFY2(file.open(uncompressedPath, error), qPrintable(error));
    QCOMPARE(file.model().settings.characterSpacingControl, CharacterSpacingControl::None);
    file.populate(body);
    layout.setSections(file.sections());
    const auto uncompressed = layout.linesForParagraph(0);
    QCOMPARE(uncompressed.size(), 1);
    QVERIFY(qAbs(compressedComma - markAdvance(text.indexOf(u'，'))) < 0.1);
    QVERIFY(qAbs(compressedBracket - markAdvance(text.indexOf(u'）'))) < 0.1);
    QVERIFY(compressed.first().textWidth <= uncompressed.first().textWidth + 0.1);
    QVERIFY(qAbs(compressedLatin - latinAdvance()) < 0.1);
    QCOMPARE(compressed.first().box.height(), uncompressed.first().box.height());
    QCOMPARE(body.toPlainText(), text);
}

void WordRegressionTests::keepsWordDefaultSpacingAcrossScripts_data()
{
    QTest::addColumn<qreal>("points");
    QTest::addColumn<qreal>("expectedAdvance");
    QTest::newRow("default-11pt") << 11.0 << 25.28;
    QTest::newRow("14pt") << 14.0 << 29.88;
    QTest::newRow("22pt") << 22.0 << 42.60;
}

void WordRegressionTests::keepsWordDefaultSpacingAcrossScripts()
{
    QFETCH(qreal, points);
    QFETCH(qreal, expectedAdvance);
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QTextCursor cursor(&editor.document());
    QTextCharFormat font;
    if (points != 11.0)
        font.setFontPointSize(points);
    cursor.insertText(u"中文"_s, font);
    for (const auto text : {u"English", u"中英文 mixed", u"中文"}) {
        cursor.insertBlock();
        cursor.insertText(QStringView(text).toString(), font);
    }

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString error;
    const auto path = directory.filePath(u"mixed-spacing.docx"_s);
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);

    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    qreal previousBaseline = 0;
    for (auto block = editor.document().firstBlock(); block.isValid(); block = block.next()) {
        QCOMPARE(block.blockFormat().lineHeightType(), QTextBlockFormat::ProportionalHeight);
        const auto lines = layout.linesForParagraph(block.position());
        QCOMPARE(lines.size(), 1);
        const auto baseline = lines.first().baseline;
        if (previousBaseline > 0) {
            const auto advanceInPoints = (baseline - previousBaseline) * 72 / 96;
            QVERIFY2(qAbs(advanceInPoints - expectedAdvance) < 0.35, qPrintable(QString::number(advanceInPoints)));
        }
        previousBaseline = baseline;
    }
}

void WordRegressionTests::keepsEmptyParagraphFontSize()
{
    DocxFile file;
    PagedEditor editor;
    editor.load(file);
    QTextCharFormat size;
    size.setFontPointSize(22);
    editor.formatText(size);
    QTest::keyClick(&editor, Qt::Key_Return);
    QCOMPARE(editor.document().blockCount(), 2);
    QCOMPARE(editor.document().firstBlock().charFormat().fontPointSize(), 22);
    QCOMPARE(editor.document().lastBlock().charFormat().fontPointSize(), 22);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"empty-paragraph-spacing.docx"_s);
    QString error;
    QVERIFY2(file.save(path, editor.document(), error), qPrintable(error));
    QVERIFY2(file.open(path, error), qPrintable(error));
    editor.load(file);
    QCOMPARE(editor.document().firstBlock().charFormat().fontPointSize(), 22);
    QCOMPARE(editor.document().lastBlock().charFormat().fontPointSize(), 22);

    QImage device(1, 1, QImage::Format_ARGB32);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    DocumentLayout layout(editor.document(), device);
    layout.setSections(file.sections());
    const auto first = layout.linesForParagraph(0);
    const auto next = layout.linesForParagraph(editor.document().lastBlock().position());
    QCOMPARE(first.size(), 1);
    QCOMPARE(next.size(), 1);
    const auto advance = (next.first().baseline - first.first().baseline) * 72 / 96;
    QVERIFY2(qAbs(advance - 42.6) < 0.35, qPrintable(QString::number(advance)));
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
    QFile package(path);
    QVERIFY(package.open(QIODevice::ReadOnly));
    // The ZIP writer emits an uncommented 22-byte end-of-central-directory record.
    QVERIFY(package.size() >= 22);
    QVERIFY(package.seek(package.size() - 22));
    QCOMPARE(package.read(4), QByteArray::fromHex("504b0506"));
    package.close();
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

void WordRegressionTests::keepsViewAndSelectionWhenClickingOutsidePaper()
{
    DocxFile file;
    QWidget window;
    QVBoxLayout layout(&window);
    PagedEditor editor;
    QLineEdit other;
    layout.addWidget(&other);
    layout.addWidget(&editor);
    editor.load(file);
    window.resize(1120, 500);
    window.show();
    editor.setFocus();
    QTRY_VERIFY(editor.hasFocus());

    QTest::keyClicks(&editor, "page one");
    editor.insertPageBreak();
    QTest::keyClicks(&editor, "page two");
    editor.insertPageBreak();
    QTest::keyClicks(&editor, "page three");
    QCOMPARE(editor.pageCount(), 3);
    editor.jumpToText(0, 4);

    auto *viewport = editor.viewport();
    auto *scroll = editor.verticalScrollBar();
    scroll->setValue(scroll->value() + qRound(editor.viewPage(2).paper.top()) - 64);
    const auto paper = editor.viewPage(2).paper;
    const int y = qRound(editor.viewPage(2).body.top()) + 10;
    const QPoint left(qFloor(paper.left()) - 8, y);
    const QPoint right(qCeil(paper.right()) + 8, y);
    QVERIFY(viewport->rect().contains(left));
    QVERIFY(viewport->rect().contains(right));
    const int before = scroll->value();

    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, left);
    QCOMPARE(scroll->value(), before);
    QCOMPARE(editor.selectedText(), u"page"_s);
    QTest::mouseDClick(viewport, Qt::LeftButton, Qt::NoModifier, right);
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::ShiftModifier, right);
    QTimer::singleShot(0, &editor, [&editor] {
        if (auto *menu = editor.findChild<QMenu *>())
            menu->close();
    });
    QContextMenuEvent context(QContextMenuEvent::Mouse, right, viewport->mapToGlobal(right));
    QApplication::sendEvent(viewport, &context);
    QCOMPARE(scroll->value(), before);
    QCOMPARE(editor.selectedText(), u"page"_s);
    QCOMPARE(editor.currentPage(), 1);

    other.setFocus();
    QVERIFY(other.hasFocus());
    editor.setFocus(Qt::MouseFocusReason);
    QCOMPARE(scroll->value(), before);

    scroll->setValue(scroll->value() + qRound(editor.viewPage(2).paper.bottom()) - 80);
    const auto second = editor.viewPage(2).paper;
    const auto third = editor.viewPage(3).paper;
    const QPoint gap(qRound(second.center().x()), qRound((second.bottom() + third.top()) / 2));
    QVERIFY(viewport->rect().contains(gap));
    const int beforeGap = scroll->value();
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, gap);
    QCOMPARE(scroll->value(), beforeGap);
    QCOMPARE(editor.selectedText(), u"page"_s);

    const auto body = editor.viewPage(3).body;
    const QPoint inside(qCeil(body.left()) + 8, qCeil(body.top()) + 10);
    QVERIFY(viewport->rect().contains(inside));
    QTest::mouseClick(viewport, Qt::LeftButton, Qt::NoModifier, inside);
    QCOMPARE(editor.currentPage(), 3);
    QVERIFY(!editor.hasSelection());
}

void WordRegressionTests::navigatesDocumentAndFitsView()
{
    MainWindow window;
    window.resize(1120, 800);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *ribbon = window.findChild<QWidget *>(u"ribbon"_s);
    auto *ribbonTabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    auto *nav = window.findChild<QWidget *>(u"navigationPane"_s);
    auto *navTabs = window.findChild<QTabWidget *>(u"navigationTabs"_s);
    auto *headings = window.findChild<QTreeWidget *>(u"navigationHeadings"_s);
    auto *pages = window.findChild<QListView *>(u"navigationPages"_s);
    auto *results = window.findChild<QListView *>(u"navigationResults"_s);
    auto *query = window.findChild<QLineEdit *>(u"navigationSearch"_s);
    auto *pageNumber = window.findChild<QSpinBox *>(u"navigationPageNumber"_s);
    auto *jump = window.findChild<QPushButton *>(u"navigationJump"_s);
    auto *exitFocus = window.findChild<QPushButton *>(u"exitFocusView"_s);
    auto *focus = window.findChild<QAction *>(u"viewFocus"_s);
    auto *outline = window.findChild<QAction *>(u"viewHeadings"_s);
    auto *actual = window.findChild<QAction *>(u"viewActualSize"_s);
    auto *fitPage = window.findChild<QAction *>(u"viewFitPage"_s);
    auto *fitWidth = window.findChild<QAction *>(u"viewFitWidth"_s);
    auto *navCheck = window.findChild<QCheckBox *>(u"viewNavigationCheckBox"_s);
    auto *rulerCheck = window.findChild<QCheckBox *>(u"viewRulerCheckBox"_s);
    QVERIFY(editor && ribbon && ribbonTabs && nav && navTabs && headings && pages && results && query);
    QVERIFY(pageNumber && jump && exitFocus && focus && outline && actual && fitPage && fitWidth && navCheck && rulerCheck);

    QTextBlockFormat first;
    first.setHeadingLevel(1);
    QTextBlockFormat second;
    second.setHeadingLevel(2);
    second.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    QTextBlockFormat third;
    third.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    QTextCursor text(&editor->document());
    text.setBlockFormat(first);
    text.insertText(u"Chapter one"_s);
    text.insertBlock(second);
    const int subsection = text.position();
    text.insertText(u"Section two"_s);
    text.insertBlock(third);
    text.insertText(u"A searchable phrase"_s);
    editor->document().setModified(false);

    ribbonTabs->setCurrentIndex(4);
    QVERIFY(navCheck->isVisible() && navCheck->isEnabled());
    outline->trigger();
    QVERIFY(nav->isVisible() && navCheck->isChecked());
    QCOMPARE(navTabs->currentIndex(), 0);
    QCOMPARE(headings->topLevelItemCount(), 1);
    auto *section = headings->topLevelItem(0)->child(0);
    QVERIFY(section);
    QCOMPARE(section->text(0), u"Section two"_s);
    QTest::mouseClick(headings->viewport(), Qt::LeftButton, Qt::NoModifier, headings->visualItemRect(section).center());
    QCOMPARE(editor->Editor::cursor().position(), subsection);
    QCOMPARE(editor->viewportPage(), 2);

    navTabs->setCurrentIndex(1);
    QCOMPARE(pages->model()->rowCount(), 3);
    QVERIFY(!qvariant_cast<QIcon>(pages->model()->index(0, 0).data(Qt::DecorationRole)).isNull());
    pageNumber->setValue(1);
    QTest::mouseClick(jump, Qt::LeftButton);
    QCOMPARE(editor->viewportPage(), 1);
    QCOMPARE(editor->Editor::cursor().position(), subsection);
    QVERIFY(QMetaObject::invokeMethod(pages, "activated", Q_ARG(QModelIndex, pages->model()->index(2, 0))));
    QCOMPARE(editor->viewportPage(), 3);

    QAction *find = nullptr;
    for (auto *action : window.findChildren<QAction *>()) {
        if (action->shortcut() == QKeySequence::Find) {
            find = action;
            break;
        }
    }
    QVERIFY(find);
    find->trigger();
    QCOMPARE(navTabs->currentIndex(), 2);
    query->setText(u"searchable"_s);
    QTRY_COMPARE(results->model()->rowCount(), 1);
    QCOMPARE(results->model()->index(0, 0).data().toString(), u"第 3 页  A searchable phrase"_s);
    QTest::keyClick(query, Qt::Key_Return);
    QCOMPARE(editor->selectedText(), u"searchable"_s);

    QTest::mouseClick(rulerCheck, Qt::LeftButton);
    auto *horizontal = window.findChild<QWidget *>(u"horizontalDocumentRuler"_s);
    auto *status = window.findChild<QWidget *>(u"documentStatusBar"_s);
    QVERIFY(horizontal && horizontal->isVisible() && status && status->isVisible());
    focus->trigger();
    QVERIFY(exitFocus->isVisible() && !nav->isVisible() && !horizontal->isVisible());
    QVERIFY(!ribbon->isVisible() && !status->isVisible());
    QTest::keyClick(editor, Qt::Key_Escape);
    QVERIFY(ribbon->isVisible() && status->isVisible() && nav->isVisible() && horizontal->isVisible());

    fitPage->trigger();
    QCOMPARE(editor->zoomMode(), PagedEditor::ZoomMode::Page);
    QVERIFY(fitPage->isChecked() && !actual->isChecked());
    QTRY_VERIFY(editor->viewPage(3).paper.height() <= editor->viewport()->height() - 47);
    fitWidth->trigger();
    QCOMPARE(editor->zoomMode(), PagedEditor::ZoomMode::Width);
    QVERIFY(fitWidth->isChecked() && !fitPage->isChecked());
    const int initialZoom = editor->zoom();
    window.resize(980, 800);
    QTRY_VERIFY(editor->zoom() < initialZoom);
    QTRY_VERIFY(editor->viewPage(3).paper.width() <= editor->viewport()->width() - 47);
    editor->setZoom(editor->zoom());
    QVERIFY(!fitWidth->isChecked());
    actual->trigger();
    QCOMPARE(editor->zoom(), 100);
    QVERIFY(actual->isChecked());
    QVERIFY(!editor->document().isModified());
}

void WordRegressionTests::dragsRulerAndTogglesViewGrid()
{
    MainWindow window;
    window.resize(1060, 790);
    window.show();
    auto *editor = window.findChild<PagedEditor *>();
    auto *tabs = window.findChild<QTabBar *>(u"ribbonTabs"_s);
    auto *rulerCheck = window.findChild<QCheckBox *>(u"viewRulerCheckBox"_s);
    auto *gridCheck = window.findChild<QCheckBox *>(u"viewGridCheckBox"_s);
    auto *pageGuides = window.findChild<QCheckBox *>(u"viewPageGuidesCheckBox"_s);
    auto *horizontal = window.findChild<QWidget *>(u"horizontalDocumentRuler"_s);
    auto *vertical = window.findChild<QWidget *>(u"verticalDocumentRuler"_s);
    QVERIFY(editor && tabs && rulerCheck && gridCheck && pageGuides && horizontal && vertical);
#ifdef Q_OS_WIN
    QVERIFY(window.menuBar()->isHidden());
    QVERIFY(tabs->isVisible());
    window.activateWindow();
    editor->setFocus();
    QTRY_VERIFY(window.isActiveWindow());
    editor->setZoom(125);
    QTest::keyClick(editor, Qt::Key_0, Qt::ControlModifier);
    QCOMPARE(editor->zoom(), 100);
#endif
    editor->setZoom(100);
    QTest::keyClicks(editor, "Paragraph");
    editor->document().setModified(false);
    tabs->setCurrentIndex(4);
    QVERIFY(pageGuides->isVisible());
    QVERIFY(pageGuides->isChecked());
    QTest::mouseClick(pageGuides, Qt::LeftButton);
    QVERIFY(!pageGuides->isChecked());
    QTest::mouseClick(pageGuides, Qt::LeftButton);
    QVERIFY(pageGuides->isChecked());
    QTest::mouseClick(rulerCheck, Qt::LeftButton);
    QVERIFY(horizontal->isVisible() && vertical->isVisible());
    const auto view = editor->viewPage(1);
    const QPoint gridPoint = (view.body.topLeft() + QPointF(24, 24) * editor->viewScale()).toPoint();
    const auto before = editor->viewport()->grab().toImage();
    QTest::mouseClick(gridCheck, Qt::LeftButton);
    QVERIFY(gridCheck->isChecked());
    const auto after = editor->viewport()->grab().toImage();
    const qreal dpi = before.devicePixelRatio();
    const auto comparison = QRect((gridPoint - QPoint(8, 8)) * dpi, QSize(16, 16) * dpi);
    QVERIFY(before.copy(comparison) != after.copy(comparison));
    QVERIFY(!editor->document().isModified());

    const QPoint from(qRound(view.body.left()), 14);
    const QPoint to = from + QPoint(qRound(38 * editor->viewScale()), 0);
    QTest::mousePress(horizontal, Qt::LeftButton, Qt::NoModifier, from);
    QMouseEvent move(QEvent::MouseMove, to, horizontal->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(horizontal, &move);
    QTest::mouseRelease(horizontal, Qt::LeftButton, Qt::NoModifier, to);
    QVERIFY(qAbs(editor->paragraphFormat().textIndent() - 96 / 2.54) < 0.2);
    QCOMPARE(editor->paragraphFormat().leftMargin(), 0.0);
    editor->undo();
    QCOMPARE(editor->paragraphFormat().textIndent(), 0.0);
    QCOMPARE(editor->document().toPlainText(), u"Paragraph"_s);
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
    drawing->shape.emplace().text.emplace().setPlainText(u"框 内"_s);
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

void WordRegressionTests::preservesFloatingCoverTableAndCharacterWidth()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto path = directory.filePath(u"cover.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument source;
    blank.populate(source);
    QVERIFY2(blank.save(path, source, error), qPrintable(error));
    ZipPackage package;
    QVERIFY2(readZip(path, package, error), qPrintable(error));
    const auto main = u"word/document.xml"_s;
    const auto xml = R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:body>
    <w:p><w:r><w:rPr><w:rFonts w:ascii="Arial"/><w:sz w:val="48"/></w:rPr><w:t>Cover title</w:t></w:r></w:p>
    <w:p><w:r><w:rPr><w:rFonts w:ascii="Arial"/><w:w w:val="80"/><w:sz w:val="48"/></w:rPr><w:t>Cover title</w:t></w:r></w:p>
    <w:p/>
    <w:tbl>
      <w:tblPr>
        <w:tblpPr w:horzAnchor="page" w:vertAnchor="page" w:tblpX="2401" w:tblpY="4801"/>
        <w:tblBorders><w:left w:val="single" w:sz="4" w:color="C00000"/></w:tblBorders>
      </w:tblPr>
      <w:tblGrid><w:gridCol w:w="1800"/></w:tblGrid>
      <w:tr><w:trPr><w:cantSplit/></w:trPr>
        <w:tc><w:tcPr><w:shd w:fill="F4D281"/></w:tcPr>
          <w:p><w:r><w:t>Status</w:t></w:r></w:p><w:p><w:r><w:t>Draft</w:t></w:r></w:p>
        </w:tc>
      </w:tr>
    </w:tbl>
    <w:p><w:r><w:t>Below the anchor</w:t></w:r></w:p>
    <w:tbl>
      <w:tblPr><w:jc w:val="center"/></w:tblPr>
      <w:tblGrid><w:gridCol w:w="1000"/><w:gridCol w:w="2000"/></w:tblGrid>
      <w:tr><w:trPr><w:cantSplit/></w:trPr>
        <w:tc><w:tcPr><w:vMerge w:val="restart"/></w:tcPr><w:p><w:r><w:t>Owner</w:t></w:r></w:p></w:tc>
        <w:tc><w:p><w:r><w:t>Prepared</w:t></w:r></w:p></w:tc>
      </w:tr>
      <w:tr><w:trPr><w:cantSplit/></w:trPr>
        <w:tc><w:tcPr><w:vMerge/></w:tcPr><w:p/></w:tc>
        <w:tc><w:p><w:r><w:t>Approved</w:t></w:r></w:p></w:tc>
      </w:tr>
    </w:tbl>
    <w:sectPr><w:pgSz w:w="10000" w:h="14000"/><w:pgMar w:top="1000" w:bottom="1000" w:left="1000" w:right="1000"/></w:sectPr>
  </w:body>
</w:document>)";
    package.insert(main, xml);
    QVERIFY2(writeZip(path, package, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(path, error), qPrintable(error));
    PagedEditor editor;
    editor.resize(940, 850);
    editor.load(file);
    editor.show();
    QApplication::processEvents();
    auto &body = editor.document();
    const auto first = body.firstBlock();
    const auto scaled = first.next();
    QCOMPARE(scaled.begin().fragment().charFormat().intProperty(QTextFormat::FontStretch), 80);
    const auto draft = body.find(u"Draft"_s);
    const auto approved = body.find(u"Approved"_s);
    QVERIFY(draft.currentTable());
    QVERIFY(approved.currentTable());
    QCOMPARE(approved.currentTable()->cellAt(1, 0).rowSpan(), 2);
    auto &layout = editor.layoutForPrinting();
    const auto normalWidth = layout.linesForParagraph(first.position()).first().textWidth;
    const auto scaledWidth = layout.linesForParagraph(scaled.position()).first().textWidth;
    QVERIFY(qAbs(scaledWidth / normalWidth - 0.8) < 0.04);
    QCOMPARE(layout.pages().first().floatingTables.size(), 1);
    const auto table = layout.pages().first().floatingTables.first();
    const auto page = layout.pages().first();
    const auto approvalHandle = std::ranges::find(page.tableHandles, approved.currentTable()->firstPosition(),
                                                  &DocumentLayout::TableHandle::position);
    QVERIFY(approvalHandle != page.tableHandles.cend());
    QVERIFY(qAbs(approvalHandle->rect.right() - (page.body.center().x() - 100)) < 14);
    QVERIFY(qAbs(table.rect.left() - (120 - 5.4) * 96 / 72) < 1);
    QVERIFY(qAbs(table.rect.top() - 320) < 1);
    const auto draftCaret = layout.locateCursor(draft.selectionStart());
    QCOMPARE(draftCaret.page, 0);
    QCOMPARE(layout.positionAt(draftCaret.page, draftCaret.rect.center(), -1), draft.selectionStart());
    const auto below = body.find(u"Below the anchor"_s);
    QVERIFY(layout.locateCursor(below.selectionStart()).rect.top() < table.rect.top());
    QImage preview(layout.pages().first().paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    preview.fill(Qt::white);
    QPainter painter(&preview);
    layout.drawPrintedPage(painter, 0);
    painter.end();
    const auto swatch = QPoint(qRound(table.rect.center().x()), qRound(table.rect.top()) + 2);
    QCOMPARE(preview.pixelColor(swatch), QColor(u"#F4D281"_s));
    int redBorderRows = 0;
    for (int y = qCeil(table.rect.top()) + 2; y < qFloor(table.rect.bottom()) - 2; ++y) {
        for (int x = qFloor(table.rect.left()) - 2; x <= qCeil(table.rect.left()) + 2; ++x) {
            const auto pixel = preview.pixelColor(x, y);
            if (pixel.red() - pixel.green() > 75 && qAbs(pixel.green() - pixel.blue()) < 20) {
                ++redBorderRows;
                break;
            }
        }
    }
    QVERIFY(redBorderRows > table.rect.height() / 2);

    const auto clickAt = [&](const DocumentLayout::CursorLocation &caret) {
        const qreal pageWidth = layout.pages().first().paper.width();
        const QPointF origin(qMax(24.0, (editor.viewport()->width() - pageWidth) / 2), 24);
        QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, (origin + caret.rect.center()).toPoint());
        QVERIFY(editor.isInTable());
        QVERIFY(editor.canEdit());
    };
    clickAt(draftCaret);
    QInputMethodEvent input;
    input.setCommitString(u"已改"_s);
    QApplication::sendEvent(&editor, &input);
    QVERIFY(body.find(u"已改Draft"_s).currentTable());
    clickAt(layout.locateCursor(body.find(u"Approved"_s).selectionStart()));
    QTest::keyClicks(&editor, "OK ");
    QVERIFY(body.find(u"OK Approved"_s).currentTable());

    // Force the writer to rebuild the edited run and preserve the positioning markup.
    QTextCursor edit(scaled);
    edit.movePosition(QTextCursor::EndOfBlock);
    edit.insertText(u" edited"_s, scaled.begin().fragment().charFormat());
    const auto saved = directory.filePath(u"edited-cover.docx"_s);
    QVERIFY2(file.save(saved, editor.document(), error), qPrintable(error));
    ZipPackage result;
    QVERIFY2(readZip(saved, result, error), qPrintable(error));
    QVERIFY(result.value(main).contains("w:w w:val=\"80\""));
    QVERIFY(result.value(main).contains("w:tblpX=\"2401\""));
    QCOMPARE(result.value(main).count("<w:cantSplit"), 3);
    DocxFile reopened;
    QVERIFY2(reopened.open(saved, error), qPrintable(error));
    editor.load(reopened);
    QVERIFY(editor.document().find(u"已改Draft"_s).currentTable());
    QVERIFY(editor.document().find(u"OK Approved"_s).currentTable());
}

void WordRegressionTests::rasterizesEmfPlusWithQt()
{
    // An EMF+ header followed by a translation, a solid rectangle and a gradient rectangle.
    const auto bytes = QByteArray::fromHex(
        "01000000580000000a000000140000006e000000460000000000000000000000000a0000"
        "0005000020454d46000001004c0100000300000004000000000000000000000000000000"
        "6400000032000000190000000d00000046000000e0000000d4000000454d462b01400000"
        "1c000000100000000210c0db0000000060000000600000002a4000002400000018000000"
        "0000803f00000000000000000000803f000020410000a0410a4000802400000018000000"
        "49702aff010000000000a0400000c0400000f0410000a041084003013c00000030000000"
        "0210c0db040000000000000004000000000034420000c040000020420000a0410000ffff"
        "ff0000ff00000000000000000a4000002400000018000000030000000100000000003442"
        "0000c040000020420000a041024000000c000000000000000e0000001400000000000000"
        "0000000014000000");
    const auto raster = Docx::rasterizeEmfPlus(bytes);
    QCOMPARE(raster.size(), QSize(200, 100));
    QCOMPARE(raster.pixelColor(5, 5).alpha(), 0);
    QCOMPARE(raster.pixelColor(20, 20), QColor(u"#2a7049"_s));
    const auto left = raster.pixelColor(100, 20);
    const auto right = raster.pixelColor(155, 20);
    QVERIFY(left.red() > left.blue());
    QVERIFY(right.blue() > right.red());
    QVERIFY(Docx::rasterizeEmfPlus(bytes.chopped(1)).isNull());
    auto invalid = bytes;
    invalid[92] = 1; // The outer comment cannot have a one-byte record length.
    QVERIFY(Docx::rasterizeEmfPlus(invalid).isNull());
}

void WordRegressionTests::rendersEmbeddedObjectPreview()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const auto input = directory.filePath(u"embedded.docx"_s);
    const auto output = directory.filePath(u"saved.docx"_s);
    QString error;
    DocxFile blank;
    QTextDocument text;
    blank.populate(text);
    QVERIFY2(blank.save(input, text, error), qPrintable(error));
    ZipPackage parts;
    QVERIFY2(readZip(input, parts, error), qPrintable(error));
    const auto documentPart = u"word/document.xml"_s;
    const auto previewPart = u"word/media/preview.png"_s;
    const auto objectPart = u"word/embeddings/diagram.vsd"_s;
    parts.insert(documentPart, R"(<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"
      xmlns:v="urn:schemas-microsoft-com:vml" xmlns:o="urn:schemas-microsoft-com:office:office"
      xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships">
      <w:body><w:p><w:r><w:t>Before</w:t></w:r></w:p>
        <w:p><w:pPr><w:spacing w:line="360" w:lineRule="auto"/></w:pPr><w:r><w:object w:dxaOrig="4000" w:dyaOrig="4000">
          <v:shape id="_x0000_i1" style="width:90pt;height:60pt"><v:imagedata r:id="rId9"/></v:shape>
          <o:OLEObject Type="Embed" ProgID="Visio.Drawing.11" ShapeID="_x0000_i1" r:id="rId10"/>
        </w:object></w:r></w:p>
        <w:p><w:r><w:t>Caption</w:t></w:r></w:p><w:sectPr/>
      </w:body></w:document>)");
    parts.insert(u"word/_rels/document.xml.rels"_s, R"(<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
      <Relationship Id="rId9" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" Target="media/preview.png"/>
      <Relationship Id="rId10" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/oleObject" Target="embeddings/diagram.vsd"/>
    </Relationships>)");
    QImage image(12, 8, QImage::Format_ARGB32);
    image.fill(QColor(u"#3187be"_s));
    QByteArray png;
    QBuffer buffer(&png);
    QVERIFY(buffer.open(QIODevice::WriteOnly));
    QVERIFY(image.save(&buffer, "PNG"));
    parts.insert(previewPart, png);
    parts.insert(objectPart, QByteArray("original embedded drawing"));
    QVERIFY2(writeZip(input, parts, error), qPrintable(error));

    DocxFile file;
    QVERIFY2(file.open(input, error), qPrintable(error));
    file.populate(text);
    const auto block = text.firstBlock().next();
    QVERIFY(!DocumentBlock::isProtected(block));
    const auto preview = PictureObject::fromFormat(block.begin().fragment().charFormat());
    QVERIFY(preview);
    QCOMPARE(preview->size, QSizeF(120, 80));
    QCOMPARE(preview->image.pixels().pixelColor(3, 3), image.pixelColor(3, 3));
    QImage metrics(1, 1, QImage::Format_ARGB32_Premultiplied);
    DocumentLayout layout(text, metrics);
    layout.setSections(file.sections());
    const auto line = layout.linesForParagraph(block.position()).first();
    const auto caption = layout.locateCursor(block.next().position());
    QVERIFY(caption.rect.top() - line.box.bottom() < 25);
    QTextCursor edit(&text);
    edit.insertText(u"Edited "_s);
    QVERIFY2(file.save(output, text, error), qPrintable(error));
    ZipPackage saved;
    QVERIFY2(readZip(output, saved, error), qPrintable(error));
    QCOMPARE(saved.value(objectPart), parts.value(objectPart));
    QCOMPARE(saved.value(previewPart), png);
    QVERIFY(saved.value(documentPart).contains("OLEObject"));
    DocxFile reopened;
    QVERIFY2(reopened.open(output, error), qPrintable(error));
    reopened.populate(text);
    QVERIFY(PictureObject::fromFormat(text.firstBlock().next().begin().fragment().charFormat()));

    PagedEditor editor;
    editor.resize(960, 760);
    editor.load(reopened);
    editor.show();
    const int position = editor.document().firstBlock().next().position();
    const auto &geometry = editor.layoutForPrinting();
    const auto onScreen = [&](QPointF point) {
        return (editor.viewPage(1).paper.topLeft() + point * editor.viewScale()).toPoint();
    };
    const auto center = [&] { return geometry.locateInlinePicture(position).rect.center(); };
    QTest::mouseClick(editor.viewport(), Qt::LeftButton, Qt::NoModifier, onScreen(center()));
    QVERIFY(editor.canCut());
    editor.setPictureSize(QSizeF(150, 100), true);
    QCOMPARE(editor.selectedPicture()->size, QSizeF(150, 100));

    const auto start = center();
    const auto destination = start + QPointF(70, 45);
    QTest::mousePress(editor.viewport(), Qt::LeftButton, Qt::NoModifier, onScreen(start));
    QTest::mouseMove(editor.viewport(), onScreen(destination));
    QTest::mouseRelease(editor.viewport(), Qt::LeftButton, Qt::NoModifier, onScreen(destination));
    QVERIFY(editor.selectedPicture() && editor.selectedPicture()->anchor.has_value());
    QVERIFY(QLineF(geometry.pages().first().pictures.first().rect.center(), destination).length() < 4);
    editor.transformPicture(PictureTransform::RotateRight);
    QCOMPARE(editor.selectedPicture()->rotation, 90.0);
    const auto transformed = directory.filePath(u"transformed.docx"_s);
    QVERIFY2(reopened.save(transformed, editor.document(), error), qPrintable(error));

    QVERIFY2(readZip(transformed, saved, error), qPrintable(error));
    QCOMPARE(saved.value(objectPart), parts.value(objectPart));
    QCOMPARE(saved.value(previewPart), png);
    const auto transformedXml = saved.value(documentPart);
    QVERIFY(transformedXml.contains("mc:Choice") && transformedXml.contains("mc:Fallback"));
    QVERIFY(transformedXml.contains("wp:anchor") && transformedXml.contains("OLEObject"));
    QDomDocument xml;
    QVERIFY(bool(xml.setContent(transformedXml, QDomDocument::ParseOption::UseNamespaceProcessing)));

    DocxFile moved;
    QVERIFY2(moved.open(transformed, error), qPrintable(error));
    editor.load(moved);
    const auto entries = editor.drawingEntries();
    QCOMPARE(entries.size(), 1);
    QVERIFY(entries.first().editable && entries.first().drawing->anchor.has_value());
    QCOMPARE(entries.first().drawing->size, QSizeF(150, 100));
    QCOMPARE(entries.first().drawing->rotation, 90.0);
    editor.selectDrawingFromPane(entries.first().position);
    editor.setPictureWrapping(std::nullopt);
    const auto inlineAgain = directory.filePath(u"inline-again.docx"_s);
    QVERIFY2(moved.save(inlineAgain, editor.document(), error), qPrintable(error));
    QVERIFY2(readZip(inlineAgain, saved, error), qPrintable(error));
    QCOMPARE(saved.value(objectPart), parts.value(objectPart));
    const auto inlineXml = saved.value(documentPart);
    QCOMPARE(inlineXml.count("<mc:AlternateContent"), 1);
    QVERIFY(inlineXml.contains("wp:inline") && inlineXml.contains("OLEObject"));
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
        } else if (name == u"toc-demo.docx") {
            DocxFile editable;
            QVERIFY2(editable.open(input, error), qPrintable(error));
            PagedEditor editor;
            editor.load(editable);
            QVERIFY(editor.hasReferenceGroup(Reference::Group::Contents));
            QCOMPARE(editor.referenceTargets().size(), 7);
            QVERIFY(editor.insertContents());
            QCOMPARE(editor.document().firstBlock().next().text(), u"第一章 总则\t2"_s);
        } else if (name == u"review-demo.docx" || name == u"review-track-demo.docx" || name == u"review-notes-demo.docx") {
            PagedEditor editor;
            editor.load(file);
            QVERIFY(editor.hasTextRevisions());
            editor.navigateRevision(1);
            QVERIFY(editor.canResolveRevision() && !editor.selectedText().isEmpty());
            if (name != u"review-track-demo.docx")
                QVERIFY(!editor.reviewComments().isEmpty());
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
                            textBoxes.append(box->plainText());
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
