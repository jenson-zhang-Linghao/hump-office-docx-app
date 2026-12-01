#include "layout/DocumentLayout.h"
#include "layout/drawing/ShapeGeometry.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/PictureObject.h"
#include "model/table/CellBorders.h"
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QTest>

using namespace Qt::StringLiterals;

namespace {
QImage drawPage(const DocumentLayout &layout, int index, const QList<QTextCursor> &selections = {});
}

class DocumentLayoutTests : public QObject
{
    Q_OBJECT

private slots:
    void repaginatesAndDrawsWithoutEditor();
    void repeatsTableHeadersOnLaterPages();
    void respectsTableRowHeight();
    void keepsTableRowOnNextPage();
    void drawsTableBordersWithinBodyAtPageBreak_data();
    void drawsTableBordersWithinBodyAtPageBreak();
    void spacesMixedTextWithoutChangingCursorPositions();
    void respectsAdjacentParagraphSpacingAndCharacterIndent();
    void wrapsChinesePunctuationWithItsText();
    void exposesParagraphLinesAcrossPages();
    void incrementalProjectionMatchesFreshLayout();
    void paragraphBreakUpdatesNumberingAndPictureFlow();
    void remeasuresOnlyEditedFixedHeightCell();
    void editsWithinAvailableTableRowHeight();
    void editsVerticallyAlignedCellsInAutoHeightRows_data();
    void editsVerticallyAlignedCellsInAutoHeightRows();
    void pageParagraphKeepsPaintingAndHitTestingInSync();
    void pagedLinesMatchProjectedText();
    void wordStreamLinksAcrossFormats();
    void fitsTextWithinShapeContours();
    void paintsStyledShapeRunsInBothDirections();
};

void DocumentLayoutTests::incrementalProjectionMatchesFreshLayout()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.documentLayout();
    body.setLayoutEnabled(false);
    QTextCursor cursor(&body);
    cursor.insertText(u"中文ABC"_s);
    cursor.insertBlock();
    auto *table = cursor.insertTable(2, 2);
    table->cellAt(0, 0).firstCursorPosition().insertText(u"第一格Test"_s);
    table->cellAt(1, 1).firstCursorPosition().insertText(u"末格"_s);
    cursor.setPosition(table->lastPosition() + 1);
    cursor.insertText(u"后续段落ABC，分页后应保留原来的位置映射。"_s.repeated(16));

    PageSection section;
    section.paper = QSizeF(280, 180);
    section.margins = QMarginsF(24, 24, 36, 24);
    section.mirrorMargins = true;
    QList<PageSection> sections{section};
    DocumentLayout cached(body, device);
    cached.setSections(sections);
    const auto compare = [&](bool verifyPainting = false) {
        DocumentLayout fresh(body, device);
        fresh.setSections(sections);
        const auto &actual = cached.pages();
        const auto &expected = fresh.pages();
        QCOMPARE(actual.size(), expected.size());
        for (int page = 0; page < actual.size(); ++page) {
            QCOMPARE(actual.at(page).body, expected.at(page).body);
            QCOMPARE(actual.at(page).section, expected.at(page).section);
            QCOMPARE(actual.at(page).number, expected.at(page).number);
            const auto &left = actual.at(page).tableHandles;
            const auto &right = expected.at(page).tableHandles;
            QCOMPARE(left.size(), right.size());
            for (int i = 0; i < left.size(); ++i) {
                QCOMPARE(left.at(i).position, right.at(i).position);
                QCOMPARE(left.at(i).rect, right.at(i).rect);
            }
            if (verifyPainting)
                QCOMPARE(drawPage(cached, page), drawPage(fresh, page));
        }
        for (auto block = body.begin(); block.isValid(); block = block.next()) {
            for (int offset : {0, block.length() / 2, block.length() - 1}) {
                const auto actualCaret = cached.locateCursor(block.position() + offset);
                const auto expectedCaret = fresh.locateCursor(block.position() + offset);
                QCOMPARE(actualCaret.page, expectedCaret.page);
                QCOMPARE(actualCaret.rect, expectedCaret.rect);
            }
        }
    };
    compare();
    cursor.setPosition(2);
    cursor.insertText(u"Word混排"_s);
    compare();
    cursor.setPosition(table->cellAt(0, 0).firstPosition() + 1);
    cursor.insertText(u"123中文"_s.repeated(8));
    compare();
    cursor.setPosition(1);
    cursor.insertText(u"会让后续单元格重新分页的较长文字"_s.repeated(22));
    compare();
    body.undo();
    compare();
    cursor.setPosition(3);
    cursor.insertBlock();
    compare(true);
    cursor.deletePreviousChar();
    compare(true);

    auto cell = table->cellAt(0, 0).firstCursorPosition();
    cell.movePosition(QTextCursor::NextCharacter);
    cell.insertBlock();
    compare(true);
    cell.deletePreviousChar();
    compare(true);

    cursor.setPosition(3);
    cursor.insertBlock();
    compare(true);

    cursor.setPosition(body.firstBlock().next().position());
    QTextBlockFormat boundary;
    boundary.setProperty(DocumentBlock::SectionEnd, true);
    cursor.mergeBlockFormat(boundary);
    section.start = SectionStart::OddPage;
    sections.append(section);
    cached.setSections(sections);
    compare();
    cursor.setPosition(1);
    cursor.insertText(u"A"_s);
    compare();
    cursor.insertBlock();
    compare(true);
}

void DocumentLayoutTests::paragraphBreakUpdatesNumberingAndPictureFlow()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    body.documentLayout();
    body.setLayoutEnabled(false);

    QTextCursor cursor(&body);
    cursor.insertText(u"正文开头 Paragraph"_s);
    QTextBlockFormat list;
    list.setProperty(DocumentBlock::NumberingId, 1);
    cursor.insertBlock(list);
    cursor.insertText(u"第一项 Numbered paragraph"_s);
    QTextBlockFormat plain;
    cursor.insertBlock(plain);
    auto imageParagraph = cursor.block();
    QImage image(72, 60, QImage::Format_RGB32);
    image.fill(Qt::darkBlue);
    PictureAnchor anchor;
    anchor.wrap = PictureWrap::Square;
    anchor.simplePosition = QPointF(38, 48);
    PictureObject::insert(cursor, std::make_shared<Picture>(Picture{image, QSizeF(image.size()), {}, {}, anchor}), {});
    cursor.insertText(u"图片环绕 Paragraph mixed text。"_s.repeated(7));
    cursor.insertBlock(list);
    cursor.insertText(u"第二项 Numbered after the picture"_s);
    cursor.insertBlock(plain);
    cursor.insertText(u"后续页正文 Remainder of the first section。"_s.repeated(24));
    cursor.insertBlock(plain);
    const auto textAfterPicture = cursor.block();
    cursor.insertText(u"远离图片的短段落 Short text"_s);
    QTextBlockFormat boundary;
    boundary.setProperty(DocumentBlock::SectionEnd, true);
    cursor.insertBlock(boundary);
    cursor.insertBlock(list);
    cursor.insertText(u"下一节仍使用同一个编号序列"_s);
    cursor.insertBlock(plain);
    cursor.insertText(u"下一节的正文及分页内容 Text to move。"_s.repeated(13));

    Numbering numbering;
    numbering.lists[1][0].start = 8;
    numbering.lists[1][0].label = u"%1."_s;
    PageSection first;
    first.paper = QSizeF(390, 255);
    first.margins = QMarginsF(32, 32, 28, 32);
    auto second = first;
    second.start = SectionStart::OddPage;
    second.mirrorMargins = true;
    const QList<PageSection> sections{first, second};
    DocumentLayout cached(body, device);
    cached.setSections(sections);
    cached.setNumbering(numbering);

    const auto compare = [&] {
        DocumentLayout fresh(body, device);
        fresh.setSections(sections);
        fresh.setNumbering(numbering);
        const auto &actual = cached.pages();
        const auto &expected = fresh.pages();
        QCOMPARE(actual.size(), expected.size());
        for (int page = 0; page < actual.size(); ++page) {
            QCOMPARE(actual.at(page).number, expected.at(page).number);
            QCOMPARE(actual.at(page).pictures.size(), expected.at(page).pictures.size());
            for (int picture = 0; picture < actual.at(page).pictures.size(); ++picture) {
                QCOMPARE(actual.at(page).pictures.at(picture).rect, expected.at(page).pictures.at(picture).rect);
                QCOMPARE(actual.at(page).pictures.at(picture).position, expected.at(page).pictures.at(picture).position);
            }
            QCOMPARE(drawPage(cached, page), drawPage(fresh, page));
        }
        for (auto block = body.begin(); block.isValid(); block = block.next()) {
            for (int offset : {0, block.length() / 2, block.length() - 1}) {
                const auto actualCaret = cached.locateCursor(block.position() + offset);
                const auto expectedCaret = fresh.locateCursor(block.position() + offset);
                QCOMPARE(actualCaret.page, expectedCaret.page);
                QCOMPARE(actualCaret.rect, expectedCaret.rect);
            }
        }
    };
    compare();
    cursor.setPosition(5);
    cursor.insertBlock();
    compare();
    cursor.deletePreviousChar();
    compare();

    cursor.setPosition(body.firstBlock().next().position() + 5);
    cursor.insertBlock(list);
    compare();
    cursor.deletePreviousChar();
    compare();

    cursor.setPosition(imageParagraph.position() + 13);
    cursor.insertBlock();
    compare();
    cursor.deletePreviousChar();
    compare();
    cursor.insertText(u"编辑环绕图片所在段落"_s.repeated(5));
    compare();

    cursor.setPosition(textAfterPicture.position() + 4);
    const int page = cached.locateCursor(cursor.position()).page;
    QVERIFY(page > 0);
    cursor.insertText(u"新"_s);
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), page);
    compare();
}

void DocumentLayoutTests::remeasuresOnlyEditedFixedHeightCell()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    body.documentLayout();
    body.setLayoutEnabled(false);
    QTextCursor cursor(&body);
    QTextTableFormat tableFormat;
    tableFormat.setBorderCollapse(true);
    tableFormat.setHeaderRowCount(1);
    auto *table = cursor.insertTable(22, 2, tableFormat);
    for (int row = 0; row < table->rows(); ++row) {
        auto cell = table->cellAt(row, 0);
        auto format = cell.format().toTableCellFormat();
        format.setProperty(TableCellMinimumHeight, 62.0);
        format.setTopPadding(4);
        format.setBottomPadding(6);
        format.setVerticalAlignment(QTextCharFormat::AlignMiddle);
        cell.setFormat(format);
        cell.firstCursorPosition().insertText(u"中英文 text"_s);
        table->cellAt(row, 1).firstCursorPosition().insertText(u"同行"_s);
    }
    PageSection section;
    section.paper = QSizeF(360, 240);
    section.margins = QMarginsF(24, 24, 30, 24);
    DocumentLayout cached(body, device);
    cached.setSections({section});
    QVERIFY(cached.pages().size() > 4);

    cursor = table->cellAt(18, 0).firstCursorPosition();
    auto indent = cursor.blockFormat();
    indent.setLeftMargin(18);
    indent.setTextIndent(25);
    cursor.setBlockFormat(indent);
    cached.pages();
    cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor, 3);
    const auto compare = [&] {
        DocumentLayout fresh(body, device);
        fresh.setSections({section});
        QCOMPARE(cached.pages().size(), fresh.pages().size());
        const auto expected = fresh.locateCursor(cursor.position());
        const auto actual = cached.locateCursor(cursor.position());
        QCOMPARE(actual.page, expected.page);
        QCOMPARE(actual.rect, expected.rect);
        for (int page = 0; page < cached.pages().size(); ++page)
            QCOMPARE(drawPage(cached, page), drawPage(fresh, page));
    };

    cursor.insertText(u"长度变化会超过单元格的原行高"_s.repeated(8));
    compare();
    cursor.insertBlock(indent);
    compare();
    cursor.deletePreviousChar();
    compare();
    body.undo();
    compare();
}

void DocumentLayoutTests::editsWithinAvailableTableRowHeight()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    body.documentLayout();
    body.setLayoutEnabled(false);
    QTextCursor cursor(&body);
    QTextTableFormat tableFormat;
    tableFormat.setBorderCollapse(true);
    tableFormat.setHeaderRowCount(1);
    auto *table = cursor.insertTable(28, 2, tableFormat);
    for (int row = 0; row < table->rows(); ++row) {
        for (int column = 0; column < table->columns(); ++column) {
            auto cell = table->cellAt(row, column);
            auto format = cell.format();
            format.setProperty(TableCellMinimumHeight, 116.0);
            cell.setFormat(format);
            cell.firstCursorPosition().insertText(u"一行正文 text"_s);
        }
    }

    cursor.setPosition(table->lastPosition() + 1);
    QTextBlockFormat numbered;
    numbered.setProperty(DocumentBlock::NumberingId, 1);
    cursor.insertBlock(numbered);
    cursor.insertText(u"续表后的编号"_s);
    Numbering numbering;
    numbering.lists[1][0].label = u"%1."_s;

    PageSection section;
    section.paper = QSizeF(390, 510);
    section.margins = QMarginsF(32, 32, 30, 36);
    DocumentLayout cached(body, device);
    cached.setSections({section});
    cached.setNumbering(numbering);
    const qsizetype originalPages = cached.pages().size();
    cursor = table->cellAt(20, 1).firstCursorPosition();
    const int originalPage = cached.locateCursor(cursor.position()).page;
    QVERIFY(originalPage > 2);
    cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor, 3);
    const auto compare = [&] {
        DocumentLayout fresh(body, device);
        fresh.setSections({section});
        fresh.setNumbering(numbering);
        QCOMPARE(cached.pages().size(), fresh.pages().size());
        const auto expected = fresh.locateCursor(cursor.position());
        const auto actual = cached.locateCursor(cursor.position());
        QCOMPARE(actual.page, expected.page);
        QCOMPARE(actual.rect, expected.rect);
        QCOMPARE(cached.positionAt(actual.page, actual.rect.center(), 0),
                 fresh.positionAt(expected.page, expected.rect.center(), 0));
        QCOMPARE(drawPage(cached, actual.page), drawPage(fresh, expected.page));
        const auto last = int(fresh.pages().size() - 1);
        QCOMPARE(drawPage(cached, last), drawPage(fresh, last));
    };

    cursor.insertText(u"甲"_s);
    cached.pages();
    cursor.insertBlock();
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), originalPage);
    compare();
    cursor.insertText(u"第二行"_s);
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), originalPage);
    compare();
    const auto beforePreedit = cached.locateCursor(cursor.position());
    cached.setPreedit(DocumentLayout::Preedit{cursor.block(), cursor.positionInBlock(), u"中"_s, {}});
    const auto composing = cached.locateCursor(cursor.position(), 1);
    QCOMPARE(composing.page, beforePreedit.page);
    QCOMPARE(composing.rect.top(), beforePreedit.rect.top());
    QVERIFY(composing.rect.left() > beforePreedit.rect.left());
    cached.setPreedit(std::nullopt);
    cursor.insertBlock();
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), originalPage);
    compare();

    body.undo();
    cached.pages();
    compare();
    body.redo();
    cached.pages();
    compare();
    QCOMPARE(cached.pages().size(), originalPages);
    cached.pages(true);
    compare();

    cursor.insertBlock();
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), originalPage);
    compare();
    cursor.insertText(u"单元格内容长到无法沿用之前的行高。"_s.repeated(37));
    compare();
    QVERIFY(cached.pages().size() > originalPages);
}

void DocumentLayoutTests::editsVerticallyAlignedCellsInAutoHeightRows_data()
{
    QTest::addColumn<int>("alignment");
    QTest::newRow("top") << int(QTextCharFormat::AlignTop);
    QTest::newRow("middle") << int(QTextCharFormat::AlignMiddle);
    QTest::newRow("bottom") << int(QTextCharFormat::AlignBottom);
}

void DocumentLayoutTests::editsVerticallyAlignedCellsInAutoHeightRows()
{
    QFETCH(int, alignment);
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    body.documentLayout();
    body.setLayoutEnabled(false);
    QTextCursor cursor(&body);
    QTextTableFormat tableFormat;
    tableFormat.setBorderCollapse(true);
    tableFormat.setCellPadding(3);
    auto *table = cursor.insertTable(8, 2, tableFormat);
    auto cell = table->cellAt(4, 1);
    auto format = cell.format().toTableCellFormat();
    format.setVerticalAlignment(QTextCharFormat::VerticalAlignment(alignment));
    cell.setFormat(format);
    auto taller = table->cellAt(4, 0).firstCursorPosition();
    taller.insertText(u"one"_s, {});
    taller.insertBlock();
    taller.insertText(u"two"_s, {});
    taller.insertBlock();
    taller.insertText(u"three"_s, {});
    table->cellAt(5, 0).firstCursorPosition().insertText(u"following row"_s, {});

    PageSection section;
    section.paper = QSizeF(420, 450);
    section.margins = QMarginsF(25, 25, 25, 25);
    DocumentLayout cached(body, device);
    cached.setSections({section});
    cursor = cell.firstCursorPosition();
    const auto initial = cached.locateCursor(cursor.position());
    const auto following = [&] { return table->cellAt(5, 0).firstPosition(); };
    const auto originalFollowing = cached.locateCursor(following());
    const auto compare = [&] {
        DocumentLayout fresh(body, device);
        fresh.setSections({section});
        QCOMPARE(cached.pages().size(), fresh.pages().size());
        const auto expected = fresh.locateCursor(cursor.position());
        const auto actual = cached.locateCursor(cursor.position());
        QCOMPARE(actual.page, expected.page);
        QCOMPARE(actual.rect, expected.rect);
        QCOMPARE(cached.positionAt(actual.page, actual.rect.center(), 0),
                 fresh.positionAt(expected.page, expected.rect.center(), 0));
        QCOMPARE(cached.locateCursor(following()).rect, fresh.locateCursor(following()).rect);
        QCOMPARE(drawPage(cached, actual.page), drawPage(fresh, expected.page));
    };

    cursor.insertText(u"中"_s, {});
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), initial.page);
    compare();
    cursor.insertBlock();
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), initial.page);
    cursor.insertText(u"second"_s, {});
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), initial.page);
    QCOMPARE(cached.locateCursor(following()).rect, originalFollowing.rect);
    compare();
    cached.pages(true);
    compare();
    cursor.insertText(QString(2, QChar::LineSeparator) + u"fourth"_s, {});
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), -1);
    QVERIFY(cached.locateCursor(following()).rect.top() > originalFollowing.rect.top());
    compare();
}

void DocumentLayoutTests::pageParagraphKeepsPaintingAndHitTestingInSync()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    body.documentLayout();
    body.setLayoutEnabled(false);
    QTextCursor cursor(&body);
    cursor.insertText(u"第一段ABC与后面的内容"_s);
    cursor.insertBlock();
    auto *table = cursor.insertTable(2, 2);
    auto cell = table->cellAt(0, 1).firstCursorPosition();
    QTextCharFormat color;
    color.setForeground(Qt::darkBlue);
    cell.insertText(u"XY书签"_s, color);
    cursor.setPosition(table->lastPosition() + 1);
    for (int i = 0; i < 60; ++i) {
        QTextBlockFormat format;
        format.setAlignment(Qt::AlignHCenter);
        cursor.insertBlock(format);
        cursor.insertText(u"后续段落Test，确认其他页面保持原样。"_s.repeated(2));
    }
    PageSection section;
    section.paper = QSizeF(480, 320);
    section.margins = QMarginsF(24, 24, 32, 24);
    section.mirrorMargins = true;
    DocumentLayout cached(body, device);
    cached.setSections({section});
    const int lastPage = int(cached.pages().size()) - 1;
    QVERIFY(lastPage > 1);
    const auto unchanged = drawPage(cached, lastPage);

    const auto compare = [&](const std::optional<DocumentLayout::Preedit> &preedit = {}, int offset = 0, int preeditCaret = 0) {
        DocumentLayout fresh(body, device);
        fresh.setSections({section});
        fresh.setPreedit(preedit);
        QCOMPARE(cached.pages().size(), fresh.pages().size());
        const auto expected = fresh.locateCursor(offset, preeditCaret);
        const auto actual = cached.locateCursor(offset, preeditCaret);
        QCOMPARE(actual.page, expected.page);
        QCOMPARE(actual.rect, expected.rect);
        QCOMPARE(drawPage(cached, expected.page), drawPage(fresh, expected.page));
        if (!preedit) {
            const auto point = expected.rect.center();
            QCOMPARE(cached.positionAt(expected.page, point, 0), fresh.positionAt(expected.page, point, 0));
        }
        QCOMPARE(drawPage(cached, lastPage), unchanged);
    };

    cursor.setPosition(4);
    cursor.deleteChar();
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), 0);
    compare({}, cursor.position());
    cursor.insertText(u"新Word"_s);
    compare({}, cursor.position());

    auto underline = cursor.charFormat();
    underline.setFontUnderline(true);
    const DocumentLayout::Preedit preedit{cursor.block(), cursor.positionInBlock(), u"中文"_s, {{0, 2, underline}}};
    cached.setPreedit(preedit);
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), 0);
    compare(preedit, cursor.position(), 1);
    const auto alternatePage = drawPage(cached, 0);
    const DocumentLayout::Preedit longer{cursor.block(), cursor.positionInBlock(), preedit.text.repeated(80), {}};
    cached.setPreedit(longer);
    compare(longer, cursor.position(), int(longer.text.size()));
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), 0);
    QVERIFY(drawPage(cached, 0) != alternatePage);
    cached.setPreedit(std::nullopt);
    cursor.insertText(u"中文"_s);
    compare({}, cursor.position());

    // Establish the selected cell as the next edited paragraph, then shorten
    // the colored run to verify the previous glyphs are no longer painted.
    cell.insertText(u"Ab"_s, color);
    compare({}, cell.position());
    cell.deletePreviousChar();
    QCOMPARE(cached.pageForEditedParagraph(cell.position()), 0);
    compare({}, cell.position());

    cached.pages(true);
    auto later = body.findBlock(table->lastPosition() + 1);
    for (; later.isValid(); later = later.next()) {
        const auto lines = cached.linesForParagraph(later.position());
        if (lines.size() > 1 && lines.first().pageIndex == 1 && lines.last().pageIndex == 1)
            break;
    }
    QVERIFY(later.isValid());
    cursor.setPosition(later.position() + later.length() - 1);
    cursor.deletePreviousChar();
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), 1);
    compare({}, cursor.position());
    DocumentLayout fresh(body, device);
    fresh.setSections({section});
    const auto caret = cached.locateCursor(cursor.position());
    const qreal column = caret.rect.left() - cached.pages().at(caret.page).body.left();
    QCOMPARE(cached.verticalPosition(cursor.position(), -1, column), fresh.verticalPosition(cursor.position(), -1, column));
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), 1);

    cursor.movePosition(QTextCursor::End);
    QImage image(30, 24, QImage::Format_RGB32);
    image.fill(Qt::blue);
    PictureAnchor anchor;
    anchor.wrap = PictureWrap::None;
    anchor.behind = true;
    anchor.simplePosition = QPointF(32, 140);
    PictureObject::insert(cursor, std::make_shared<Picture>(Picture{image, QSizeF(image.size()), {}, {}, anchor}), {});
    const auto picturePage = cached.pages().size() - 1;
    QCOMPARE(cached.pages().at(picturePage).pictures.size(), 1);
    const auto priorPicture = cached.pages().at(picturePage).pictures.first();
    const auto priorPage = drawPage(cached, picturePage);
    cursor.setPosition(4);
    cursor.insertText(u"A"_s);
    QCOMPARE(cached.pageForEditedParagraph(cursor.position()), 0);
    const auto &picture = cached.pages().at(picturePage).pictures.first();
    QCOMPARE(picture.position, priorPicture.position + 1);
    QCOMPARE(picture.rect, priorPicture.rect);
    QCOMPARE(drawPage(cached, picturePage), priorPage);
}

void DocumentLayoutTests::pagedLinesMatchProjectedText()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    body.documentLayout();
    body.setLayoutEnabled(false);
    QTextCursor cursor(&body);
    for (const auto alignment : {Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignJustify, Qt::AlignRight}) {
        QTextBlockFormat paragraph;
        paragraph.setAlignment(alignment);
        paragraph.setTextIndent(12);
        paragraph.setTopMargin(4);
        paragraph.setBottomMargin(6);
        cursor.insertBlock(paragraph);
        QTextCharFormat style;
        style.setForeground(Qt::darkBlue);
        style.setFontUnderline(true);
        cursor.insertText(u"中英文ABC  اَلْعَرَبِيَّةُ  𠮷😀a\u0301\t"_s.repeated(14), style);
    }
    PageSection section;
    section.paper = QSizeF(300, 230);
    section.margins = QMarginsF(24, 25, 36, 20);
    section.mirrorMargins = true;
    DocumentLayout cached(body, device);
    cached.setSections({section});
    QVERIFY(cached.pages().size() > 2);
    const auto compare = [&] {
        DocumentLayout original(body, device);
        original.setSections({section});
        QCOMPARE(cached.pages().size(), original.pages().size());
        for (int page = 0; page < cached.pages().size(); ++page)
            QCOMPARE(drawPage(cached, page), drawPage(original, page, {QTextCursor(&body)}));
    };
    compare();
    auto first = body.begin().next();
    cursor.setPosition(first.position() + 1);
    cursor.insertText(u"字"_s);
    compare();
    cursor.insertBlock();
    compare();
    cursor.deletePreviousChar();
    compare();
    cursor.movePosition(QTextCursor::End);
    cursor.insertBlock();
    compare();
    cursor.deletePreviousChar();
    compare();
}

void DocumentLayoutTests::wordStreamLinksAcrossFormats()
{
    WordStream words;
    words.append(u"中𠮷"_s, {}, 0);
    QTextCharFormat style;
    style.setFontItalic(true);
    words.append(u"a\u0301"_s, style, 3);

    const auto &first = words.spans().first();
    const auto &second = words.spans().last();
    QCOMPARE(words.word(first.firstWord).previous, -1);
    const int supplementary = words.word(first.firstWord).next;
    QCOMPARE(words.word(supplementary).character, U'𠮷');
    QCOMPARE(words.word(supplementary).offset, 1);
    QCOMPARE(words.word(supplementary).next, second.firstWord);
    QCOMPARE(words.word(second.firstWord).previous, supplementary);
    const int mark = words.word(second.firstWord).next;
    QCOMPARE(words.word(mark).character, U'\u0301');
    QCOMPARE(words.word(mark).next, -1);
}

void DocumentLayoutTests::exposesParagraphLinesAcrossPages()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 12));
    QTextCursor cursor(&body);
    cursor.insertText(u"中英文Word混排，验证段落自动折行和分页。"_s.repeated(10));
    const int end = cursor.position();
    cursor.insertBlock();
    cursor.insertText(u"下一段"_s);
    body.setModified(false);

    PageSection section;
    section.paper = QSizeF(236, 136);
    section.margins = QMarginsF(24, 24, 32, 24);
    section.mirrorMargins = true;
    DocumentLayout layout(body, device);
    layout.setSections({section});
    const auto lines = layout.linesForParagraph(0);
    QVERIFY(lines.size() > 4);
    QCOMPARE(lines.first().startPosition, 0);
    QCOMPARE(lines.last().endPosition, end);
    QVERIFY(lines.last().lastInParagraph);
    QVERIFY(lines.last().pageIndex > lines.first().pageIndex);
    for (int index = 0; index < lines.size(); ++index) {
        const auto &line = lines.at(index);
        QCOMPARE(line.indexInParagraph, index);
        QCOMPARE(line.paragraphPosition, 0);
        if (index)
            QCOMPARE(line.startPosition, lines.at(index - 1).endPosition);
        QVERIFY(line.box.height() > 0);
        QVERIFY(line.baseline >= line.box.top() && line.baseline <= line.box.bottom());
        QVERIFY(line.textWidth > 0);
        const auto &page = layout.pages().at(line.pageIndex);
        QVERIFY(qAbs(line.box.left() - page.body.left()) < 1);
        const auto caret = layout.locateCursor(line.startPosition);
        QCOMPARE(caret.page, line.pageIndex);
        QCOMPARE(caret.rect.top(), line.box.top());
    }
    const auto next = layout.linesForParagraph(end + 1);
    QVERIFY(!next.isEmpty());
    QCOMPARE(next.first().paragraphPosition, end + 1);
    QVERIFY(!body.isModified());
}

void DocumentLayoutTests::spacesMixedTextWithoutChangingCursorPositions()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 12));
    QTextCursor cursor(&body);
    cursor.insertText(u"中文"_s);
    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    cursor.insertText(u"ABC"_s, bold);
    cursor.insertText(u"与100元，XYZ"_s, {});
    const auto text = body.toRawText();
    body.setModified(false);

    PageSection section;
    section.paper = QSizeF(560, 200);
    section.margins = QMarginsF(24, 24, 24, 24);
    DocumentLayout layout(body, device);
    layout.setSections({section});
    QList<qreal> spaced;
    for (int position = 0; position < body.characterCount(); ++position) {
        const auto caret = layout.locateCursor(position);
        spaced.append(caret.rect.left());
        QCOMPARE(layout.positionAt(caret.page, caret.rect.topLeft() + QPointF(0, 2), -1), position);
    }
    QCOMPARE(body.toRawText(), text);
    QVERIFY(!body.isModified());
    QCOMPARE(layout.positionAt(0, QPointF(spaced[2] - 2, layout.locateCursor(2).rect.top() + 2), -1), 2);

    QTextBlockFormat flags;
    flags.setProperty(DocumentBlock::AutoSpaceLetters, false);
    cursor.mergeBlockFormat(flags);
    const auto x = [&](int position) { return layout.locateCursor(position).rect.left(); };
    QVERIFY(spaced[2] - x(2) > 1);
    QVERIFY(spaced[5] - x(5) > spaced[2] - x(2) + 1);
    QCOMPARE(spaced[10] - spaced[9], x(10) - x(9));
    const qreal numeric = x(6);
    flags.setProperty(DocumentBlock::AutoSpaceNumbers, false);
    cursor.mergeBlockFormat(flags);
    QVERIFY(numeric - x(6) > 1);
    QCOMPARE(body.toRawText(), text);

    body.undo();
    body.undo();
    layout.setPreedit(DocumentLayout::Preedit{body.begin(), 10, u"test"_s, {}});
    QVERIFY(layout.locateCursor(10, 4).rect.left() > spaced[10] + 10);
    const auto composedLines = layout.linesForParagraph(10);
    QVERIFY(!composedLines.isEmpty());
    QCOMPARE(composedLines.last().endPosition, body.characterCount() - 1);
    QCOMPARE(body.toRawText(), text);
}

void DocumentLayoutTests::respectsAdjacentParagraphSpacingAndCharacterIndent()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 12));
    QTextCursor cursor(&body);
    QTextBlockFormat paragraph;
    paragraph.setProperty(DocumentBlock::ParagraphStyle, u"Normal"_s);
    paragraph.setTopMargin(18);
    paragraph.setBottomMargin(24);
    cursor.setBlockFormat(paragraph);
    cursor.insertText(u"第一段"_s);
    cursor.insertBlock(paragraph);
    const int second = cursor.position();
    cursor.insertText(u"第二段"_s);
    paragraph.setProperty(DocumentBlock::ParagraphStyle, u"Other"_s);
    cursor.insertBlock(paragraph);
    const int third = cursor.position();
    cursor.insertText(u"第三段"_s);

    PageSection section;
    section.paper = QSizeF(350, 300);
    section.margins = QMarginsF(24, 24, 24, 24);
    DocumentLayout layout(body, device);
    layout.setSections({section});
    const auto y = [&](int position) { return layout.locateCursor(position).rect.top(); };
    const qreal firstGap = y(second) - y(0);
    const qreal secondGap = y(third) - y(second);
    const qreal left = layout.locateCursor(second).rect.left();
    QVERIFY(qAbs(firstGap - secondGap) < 0.1);

    QTextBlockFormat contextual;
    contextual.setProperty(DocumentBlock::ContextualSpacing, true);
    cursor.setPosition(0);
    cursor.mergeBlockFormat(contextual);
    contextual.setProperty(DocumentBlock::FirstLineChars, 200);
    cursor.setPosition(second);
    cursor.mergeBlockFormat(contextual);
    QVERIFY(qAbs(firstGap - (y(second) - y(0)) - 24) < 0.1);
    QCOMPARE(y(third) - y(second), secondGap);
    QCOMPARE(layout.locateCursor(second).rect.left() - left, 32);
}

void DocumentLayoutTests::wrapsChinesePunctuationWithItsText()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 12));
    const auto text = u"开头文字（括号）后续文字，接下来的文字。Word 示例"_s;
    body.setPlainText(text);
    DocumentLayout layout(body, device);
    PageSection section;
    section.margins = QMarginsF(12, 12, 12, 12);
    for (int width = 105; width <= 155; width += 5) {
        section.paper = QSizeF(width, 400);
        layout.setSections({section});
        const auto line = [&](int position) { return layout.locateCursor(position).rect.top(); };
        QVERIFY(line(0) < line(int(text.size()) - 1));
        const int opening = text.indexOf(u'（');
        QCOMPARE(line(opening), line(opening + 1));
        for (const auto punctuation : {u'）', u'，', u'。'}) {
            const int closing = text.indexOf(punctuation);
            QCOMPARE(line(closing - 1), line(closing));
        }
        const int latin = text.indexOf(u"Word");
        QCOMPARE(line(latin), line(latin + 3));
    }
}

void DocumentLayoutTests::repaginatesAndDrawsWithoutEditor()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    QTextCursor cursor(&body);
    cursor.insertText(u"First page"_s);
    body.setModified(false);

    PageSection section;
    section.paper = QSizeF(320, 420);
    section.margins = QMarginsF(32, 32, 32, 40);
    section.footerDistance = 16;
    section.firstPageNumber = 7;
    Paragraph footer;
    footer.format.setAlignment(Qt::AlignHCenter);
    footer.runs = {{u"Page count "_s, {}, PageField::None, {}}, {{}, {}, PageField::PageCount, {}}};
    section.footers[0] = std::make_shared<Story>(Story{StoryKind::Footer, {}, {footer}});

    DocumentLayout layout(body, device);
    layout.setSections({section});
    QCOMPARE(layout.pages().size(), 1);
    QCOMPARE(layout.pages().first().number, 7);
    QCOMPARE(layout.widestPage(), 320);
    QVERIFY(!body.isModified());

    const auto renderFirstFooter = [&layout] {
        QImage paper(320, 420, QImage::Format_ARGB32_Premultiplied);
        paper.fill(Qt::white);
        QPainter painter(&paper);
        QPalette palette;
        palette.setColor(QPalette::Text, Qt::black);
        layout.drawPage(painter, 0, palette);
        painter.end();
        return paper.copy(0, 380, 320, 40);
    };
    const auto onePageFooter = renderFirstFooter();
    QTextBlockFormat pageBreak;
    pageBreak.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
    cursor.beginEditBlock();
    cursor.insertBlock(pageBreak);
    const int secondPosition = cursor.position();
    cursor.insertText(u"Second page"_s);
    cursor.endEditBlock();

    QCOMPARE(layout.pages().size(), 2);
    QCOMPARE(layout.pages().last().number, 8);
    QCOMPARE(layout.pages().last().top, 420);
    const auto caret = layout.locateCursor(secondPosition);
    QCOMPARE(caret.page, 1);
    QVERIFY(caret.rect.y() >= section.margins.top() && caret.rect.y() < section.paper.height());
    QCOMPARE(layout.positionAt(caret.page, caret.rect.topLeft() + QPointF(0, 2), 0), secondPosition);
    QVERIFY(renderFirstFooter() != onePageFooter);

    body.undo();
    QCOMPARE(layout.pages().size(), 1);
    QCOMPARE(renderFirstFooter(), onePageFooter);
    QVERIFY(!body.isModified());
}

void DocumentLayoutTests::repeatsTableHeadersOnLaterPages()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    QTextCursor cursor(&body);
    cursor.insertText(u"Before"_s);
    QTextBlockFormat tableBlock;
    tableBlock.setProperty(DocumentBlock::TableIndex, 0);
    cursor.insertBlock(tableBlock);
    const int tablePosition = cursor.position();
    cursor.insertText(u"Table"_s);
    cursor.insertBlock(QTextBlockFormat());
    const int afterTable = cursor.position();
    cursor.insertText(u"After"_s);

    PageSection section;
    section.paper = QSizeF(320, 300);
    section.margins = QMarginsF(24, 24, 24, 24);
    Table table;
    table.rows.resize(38);
    table.headerRows = 1;
    table.format.setHeaderRowCount(table.headerRows);
    table.format.setAlignment(Qt::AlignRight);
    table.columns = {{170}, {80}};
    const QColor headerColor(u"#A3CBED"_s);
    for (int row = 0; row < table.rows.size(); ++row) {
        for (int column = 0; column < table.columns.size(); ++column) {
            TableCell cell;
            cell.column = column;
            cell.format.setPadding(3);
            if (row == 0)
                cell.format.setBackground(headerColor);
            Paragraph paragraph;
            paragraph.runs.append({u"Row %1"_s.arg(row), {}, PageField::None, {}});
            cell.content.blocks.append(paragraph);
            table.rows[row].cells.append(cell);
        }
    }

    DocumentLayout layout(body, device);
    layout.setSections({section});
    layout.setTables({table});
    QVERIFY(layout.pages().size() > 2);
    const auto after = layout.locateCursor(afterTable);
    QVERIFY(after.page > 1);
    QImage secondPage(section.paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    secondPage.fill(Qt::white);
    QPainter painter(&secondPage);
    layout.drawPage(painter, 1, QPalette());
    painter.end();
    // The header tint appears only in the first row of the source table.
    QPoint header = {-1, -1};
    for (int y = 24; y < 85 && header.x() < 0; ++y) {
        if (secondPage.pixelColor(65, y) == headerColor)
            header = {65, y};
    }
    QVERIFY(header.x() >= 0);
    QCOMPARE(secondPage.pixelColor(270, header.y()), headerColor);
    QCOMPARE(secondPage.pixelColor(305, header.y()), QColor(Qt::white));
    QCOMPARE(layout.positionAt(1, header, afterTable), tablePosition);
    QCOMPARE(layout.positionAt(after.page, after.rect.topLeft() + QPointF(0, 2), tablePosition), afterTable);
}

namespace {
QImage drawPage(const DocumentLayout &layout, int index, const QList<QTextCursor> &selections)
{
    QImage image(layout.pages().at(index).paper.toSize(), QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::white);
    QPainter painter(&image);
    layout.drawPage(painter, index, QPalette(), selections);
    painter.end();
    return image;
}

int coloredPixelsInColumn(const QImage &image, int x, QColor color)
{
    int count = 0;
    for (int y = 0; y < image.height(); ++y)
        count += image.pixelColor(x, y) == color;
    return count;
}

TableCell testCell(int column, int lines, const QColor &fill)
{
    TableCell cell;
    cell.column = column;
    cell.format.setPadding(3);
    cell.format.setBackground(fill);
    for (int line = 0; line < lines; ++line) {
        Paragraph paragraph;
        paragraph.runs.append({u"Test line %1"_s.arg(line + 1), {}, PageField::None, {}});
        cell.content.blocks.append(paragraph);
    }
    return cell;
}
}

void DocumentLayoutTests::respectsTableRowHeight()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    QTextCursor cursor(&body);
    QTextBlockFormat placeholder;
    placeholder.setProperty(DocumentBlock::TableIndex, 0);
    cursor.setBlockFormat(placeholder);
    cursor.insertText(u"Table"_s);

    PageSection section;
    section.paper = QSizeF(320, 420);
    section.margins = QMarginsF(24, 24, 24, 24);
    const QColor exactColor(u"#F4D281"_s);
    const QColor minimumColor(u"#A3CBED"_s);
    const QColor naturalColor(u"#ACDDB0"_s);
    Table table;
    table.columns = {{250}};
    table.rows = {{{testCell(0, 5, exactColor)}, TableRowHeightRule::Exact, 27},
                  {{testCell(0, 1, minimumColor)}, TableRowHeightRule::Minimum, 54},
                  {{testCell(0, 4, naturalColor)}, TableRowHeightRule::Minimum, 22}};
    std::get<Paragraph>(table.rows[0].cells[0].content.blocks.last()).runs.first().format.setForeground(Qt::red);

    DocumentLayout layout(body, device);
    layout.setSections({section});
    layout.setTables({table});
    QCOMPARE(layout.pages().size(), 1);
    const auto image = drawPage(layout, 0);
    QVERIFY(qAbs(coloredPixelsInColumn(image, 160, exactColor) - 27) <= 1);
    QVERIFY(qAbs(coloredPixelsInColumn(image, 160, minimumColor) - 54) <= 1);
    QVERIFY(coloredPixelsInColumn(image, 160, naturalColor) > 54);
    bool overflowVisible = false;
    for (int y = 0; y < image.height() && !overflowVisible; ++y) {
        for (int x = 0; x < image.width() && !overflowVisible; ++x)
            overflowVisible = image.pixelColor(x, y) == Qt::red;
    }
    QVERIFY(!overflowVisible);
}

void DocumentLayoutTests::keepsTableRowOnNextPage()
{
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    QTextCursor cursor(&body);
    QTextBlockFormat lead;
    lead.setLineHeight(136, QTextBlockFormat::FixedHeight);
    cursor.setBlockFormat(lead);
    cursor.insertText(u"Before the table"_s);
    QTextBlockFormat placeholder;
    placeholder.setProperty(DocumentBlock::TableIndex, 0);
    cursor.insertBlock(placeholder);
    cursor.insertText(u"Table"_s);

    PageSection section;
    section.paper = QSizeF(320, 250);
    section.margins = QMarginsF(24, 24, 24, 24);
    const QColor rowColor(u"#A3CBED"_s);
    Table table;
    table.columns = {{120}, {130}};
    table.rows = {{{testCell(0, 1, Qt::white), testCell(1, 1, Qt::white)}},
                  {{testCell(0, 5, rowColor), testCell(1, 1, rowColor)}}};

    DocumentLayout layout(body, device);
    layout.setSections({section});
    layout.setTables({table});
    QCOMPARE(layout.pages().size(), 2);
    QVERIFY(coloredPixelsInColumn(drawPage(layout, 0), 100, rowColor) > 0);

    table.rows[1].keepOnPage = true;
    layout.setTables({table});
    QCOMPARE(layout.pages().size(), 2);
    QCOMPARE(coloredPixelsInColumn(drawPage(layout, 0), 100, rowColor), 0);
    const auto next = drawPage(layout, 1);
    QVERIFY(coloredPixelsInColumn(next, 100, rowColor) > 60);
    QCOMPARE(coloredPixelsInColumn(next, 100, rowColor), coloredPixelsInColumn(next, 230, rowColor));
}

void DocumentLayoutTests::drawsTableBordersWithinBodyAtPageBreak_data()
{
    QTest::addColumn<int>("rows");
    QTest::addColumn<int>("cutPage");
    QTest::newRow("short table") << 15 << 0;
    QTest::newRow("long table") << 300 << 20;
}

void DocumentLayoutTests::drawsTableBordersWithinBodyAtPageBreak()
{
    QFETCH(int, rows);
    QFETCH(int, cutPage);
    QImage device(1, 1, QImage::Format_ARGB32_Premultiplied);
    device.setDotsPerMeterX(3780);
    device.setDotsPerMeterY(3780);
    QTextDocument body;
    body.setDefaultFont(QFont(u"Arial"_s, 11));
    QTextCursor cursor(&body);
    QTextTableFormat format;
    format.setBorderCollapse(true);
    format.setBorder(0);
    format.setCellPadding(5);
    format.setColumnWidthConstraints({QTextLength(QTextLength::FixedLength, 110),
                                      QTextLength(QTextLength::FixedLength, 110)});
    auto *table = cursor.insertTable(rows, 2, format);
    for (int row = 0; row < table->rows(); ++row) {
        for (int col = 0; col < table->columns(); ++col) {
            auto cell = table->cellAt(row, col);
            QTextTableCellFormat cellFormat;
            cellFormat.setBorder(1);
            cellFormat.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
            cellFormat.setBorderBrush(Qt::black);
            CellBorders::set(cellFormat, 2, col == 0 ? QPen(Qt::red, 1) : QPen(Qt::NoPen));
            CellBorders::set(cellFormat, 0, CellBorders::pen(cellFormat, 2));
            cell.setFormat(cellFormat);
            cell.firstCursorPosition().insertText(u"Row"_s);
        }
    }

    PageSection section;
    section.paper = QSizeF(320, 248.4);
    section.margins = QMarginsF(24, 24.4, 24, 24);
    DocumentLayout layout(body, device);
    layout.setSections({section});
    QVERIFY(layout.pages().size() > cutPage + 1);
    const auto firstPage = drawPage(layout, cutPage);
    const int bottom = qFloor(layout.pages().at(cutPage).body.bottom());
    const auto hasRed = [](const QImage &page, int x, int y) {
        const auto pixel = page.pixelColor(x, y);
        return pixel.red() > 220 && pixel.green() < 120 && pixel.blue() < 120;
    };
    QVERIFY(hasRed(firstPage, 74, bottom - 1));
    QVERIFY(!hasRed(firstPage, 190, bottom - 1));
    QCOMPARE(firstPage.pixelColor(74, bottom), QColor(Qt::white));

    const auto continuation = drawPage(layout, cutPage + 1);
    const int top = qCeil(layout.pages().at(cutPage + 1).body.top());
    for (int y = top - 4; y < top; ++y)
        QCOMPARE(continuation.pixelColor(74, y), QColor(Qt::white));
    QVERIFY(hasRed(continuation, 74, top));
    QCOMPARE(continuation.pixelColor(190, top), QColor(Qt::white));
}

void DocumentLayoutTests::fitsTextWithinShapeContours()
{
    const QRectF frame(10, 10, 240, 160);
    ShapeText text;
    text.insets = {};
    text.setPlainText(u"123"_s);
    for (const auto direction : {TextBoxDirection::Horizontal, TextBoxDirection::Vertical}) {
        text.direction = direction;
        for (std::size_t i = 0; i < ShapePresetNames.size(); ++i) {
            const auto preset = ShapePreset(i);
            const auto region = ShapeGeometry::textRect(preset, frame, text);
            if (preset == ShapePreset::Line) {
                QVERIFY(region.isEmpty());
                continue;
            }
            QVERIFY(!region.isEmpty());
            const auto contour = ShapeGeometry::path(preset, frame);
            QVERIFY2(contour.contains(region.adjusted(0.1, 0.1, -0.1, -0.1)),
                     qPrintable(QString(ShapePresetNames.at(i))));
            const ShapeTextLayout layout(preset, text, frame, ShapeTextLayout::font());
            const auto caret = layout.caretRect(0);
            QVERIFY(region.contains(caret));
            QCOMPARE(layout.positionAt(caret.center()), 0);
        }
    }

    QCOMPARE(ShapeGeometry::textRect(ShapePreset::Rectangle, frame, text), frame);
    QVERIFY(ShapeGeometry::textRect(ShapePreset::Triangle, frame, text).top() >= frame.center().y());
    QVERIFY(ShapeGeometry::textRect(ShapePreset::RightArrow, frame, text).right() < frame.right());
    QVERIFY(ShapeGeometry::textRect(ShapePreset::LeftArrow, frame, text).left() > frame.left());
    QVERIFY(ShapeGeometry::textRect(ShapePreset::Callout, frame, text).bottom() < frame.bottom());

    text.direction = TextBoxDirection::Horizontal;
    text.insets = {7, 4, 8, 5};
    GraphicShape shape;
    shape.preset = ShapePreset::Diamond;
    shape.fill = {};
    shape.outline = {};
    shape.text = text;
    QImage image(260, 180, QImage::Format_RGB32);
    image.fill(Qt::white);
    {
        QPainter painter(&image);
        ShapeGeometry::paint(painter, frame, shape);
    }
    const auto region = ShapeGeometry::textRect(ShapePreset::Diamond, frame, text);
    int textPixels = 0;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            if (image.pixelColor(x, y) == Qt::white)
                continue;
            QVERIFY(region.contains(QPointF(x + 0.5, y + 0.5)));
            ++textPixels;
        }
    }
    QVERIFY(textPixels > 30);
}

void DocumentLayoutTests::paintsStyledShapeRunsInBothDirections()
{
    GraphicShape shape;
    shape.fill = {};
    shape.outline = {};
    auto &text = shape.text.emplace();
    auto &paragraph = text.paragraphs.first();
    QTextCharFormat red, blue;
    red.setFontPointSize(24);
    red.setForeground(Qt::red);
    blue.setFontPointSize(12);
    blue.setForeground(Qt::blue);
    paragraph.runs = {{u"AA"_s, red}, {u"BB"_s, blue}};
    for (const auto direction : {TextBoxDirection::Horizontal, TextBoxDirection::Vertical}) {
        text.direction = direction;
        QImage image(245, 195, QImage::Format_RGB32);
        image.fill(Qt::white);
        {
            QPainter painter(&image);
            ShapeGeometry::paint(painter, QRectF(10, 10, 225, 175), shape);
        }
        int reds = 0, blues = 0;
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const auto pixel = image.pixel(x, y);
                reds += qRed(pixel) > 200 && qGreen(pixel) < 80 && qBlue(pixel) < 80;
                blues += qBlue(pixel) > 200 && qGreen(pixel) < 80 && qRed(pixel) < 80;
            }
        }
        QVERIFY(blues > 20);
        QVERIFY(reds > 2 * blues);
    }
}

QTEST_MAIN(DocumentLayoutTests)
#include "DocumentLayoutTests.moc"
