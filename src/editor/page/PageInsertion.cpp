#include "editor/PagedEditor.h"
#include "editor/qt/DocumentBlock.h"
#include "editor/qt/DocumentAdapter.h"
#include "editor/qt/PictureObject.h"
#include "model/document/CoverPage.h"
#include "io/docx/DocxFile.h"

using namespace Qt::StringLiterals;

namespace {

QTextBlock afterCover(const QTextDocument &document)
{
    auto block = document.firstBlock();
    while (block.isValid() && block.blockFormat().hasProperty(DocumentBlock::CoverPage)
           && !DocumentBlock::isProtected(block))
        block = block.next();
    return block;
}

}

QString PagedEditor::coverTemplate() const
{
    return m_document.firstBlock().blockFormat().stringProperty(DocumentBlock::CoverPage).section(u'_', 0, 0);
}

bool PagedEditor::canInsertCover() const
{
    const auto body = afterCover(m_document);
    return m_file && body.isValid() && !DocumentBlock::isProtected(body);
}

void PagedEditor::insertCover(QStringView id)
{
    finishComposition();
    if (!canInsertCover() || coverTemplate() == id)
        return;
    const auto *preset = CoverPage::find(id);
    if (!preset && !id.isEmpty())
        return;
    const auto after = afterCover(m_document);
    auto bodyFormat = after.blockFormat();
    const auto bodyText = after.charFormat();
    const auto flag = QTextFormat::PageBreak_AlwaysBefore;
    const bool removedBreak = m_document.firstBlock().blockFormat().stringProperty(DocumentBlock::CoverPage).endsWith(u"_added");
    if (removedBreak)
        bodyFormat.setPageBreakPolicy(bodyFormat.pageBreakPolicy() & ~QTextFormat::PageBreakFlags(flag));

    auto edit = QTextCursor(&m_document);
    const int firstBody = after.position();
    const QStringList placeholders{preset ? preset->label.toString() : QString(), u"文档标题"_s,
                                   u"文档副标题"_s, u"作者姓名"_s, u"日期"_s};
    QList<Paragraph> previous;
    for (auto block = m_document.firstBlock(); block != after; block = block.next())
        previous.append(DocumentAdapter::captureParagraph(block));
    endShapeTextEditing();
    m_selection.clearFlow();
    edit.beginEditBlock();
    if (firstBody) {
        edit.setPosition(firstBody, QTextCursor::KeepAnchor);
        edit.removeSelectedText();
    }
    int title = 0;
    int titleLength = 0;
    if (preset) {
        const auto &section = m_file->sections().first();
        const auto margins = section.layoutMargins();
        const qreal height = section.paper.height() - margins.top() - margins.bottom();
        const auto spacingScale = qBound(0.0, (height - 165) / 540, 1.0);
        const bool addBreak = !bodyFormat.pageBreakPolicy().testFlag(flag);
        for (qsizetype i = 0; i < qMax(qsizetype(preset->lines.size()), previous.size()); ++i) {
            const auto &line = preset->lines.at(qMin(std::size_t(i), preset->lines.size() - 1));
            QTextBlockFormat block;
            block.setProperty(DocumentBlock::CoverPage, id.toString() + (i == 0 && addBreak ? u"_added"_s : u"_part"_s));
            block.setTopMargin(line.before * spacingScale);
            block.setLeftMargin(line.inset);
            block.setAlignment(line.alignment);
            block.setProperty(DocumentBlock::KeepLines, true);
            if (line.fill)
                block.setBackground(QColor::fromRgba(line.fill));
            QTextCharFormat font;
            font.setFontFamilies({preset->serif ? u"Georgia"_s : u"Arial"_s});
            font.setFontPointSize(line.points);
            font.setFontWeight(line.bold ? QFont::Bold : QFont::Normal);
            font.setForeground(QColor::fromRgba(line.color));
            if (i) {
                edit.insertBlock(block, font);
            } else {
                edit.setBlockFormat(block);
                edit.setBlockCharFormat(font);
            }
            const int start = edit.position();
            if (i < previous.size()) {
                for (const auto &run : previous.at(i).runs) {
                    auto styled = run.format;
                    styled.merge(font);
                    if (run.picture)
                        PictureObject::insert(edit, run.picture, styled);
                    else
                        edit.insertText(run.text, styled);
                }
            } else {
                edit.insertText(placeholders.value(i), font);
            }
            if (i == 1) {
                title = start;
                titleLength = edit.position() - start;
            }
        }
        // Split at the cover end before restoring the original body paragraph format.
        bodyFormat.setPageBreakPolicy(bodyFormat.pageBreakPolicy() | flag);
        edit.insertBlock(bodyFormat, bodyText);
    } else {
        edit.setBlockFormat(bodyFormat);
        edit.setBlockCharFormat(bodyText);
    }
    edit.endEditBlock();
    m_cursor = edit;
    if (preset) {
        m_cursor.setPosition(title);
        m_cursor.setPosition(title + titleLength, QTextCursor::KeepAnchor);
    }
    cursorChanged();
}
