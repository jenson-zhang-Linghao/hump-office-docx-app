#include "editor/PagedEditor.h"
#include "editor/qt/PictureObject.h"
#include "io/docx/DocxFile.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QMessageBox>
#include <QTextEdit>
#include <QVBoxLayout>
#include <functional>

using namespace Qt::StringLiterals;

namespace {

bool editRegion(QWidget *parent, const QString &title, QTextDocument &document, bool editable,
                const std::function<bool()> &commit = {})
{
    QDialog dialog(parent);
    dialog.setObjectName(u"textRegionEditor"_s);
    dialog.setWindowTitle(title);
    dialog.resize(580, 290);
    auto *layout = new QVBoxLayout(&dialog);
    auto *text = new QTextEdit;
    text->setAccessibleName(title);
    text->setDocument(&document);
    text->setAcceptRichText(false);
    text->setReadOnly(!editable);
    layout->addWidget(text);
    auto *buttons = new QDialogButtonBox(editable ? QDialogButtonBox::Ok | QDialogButtonBox::Cancel : QDialogButtonBox::Close);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (!document.isModified() || !commit || commit())
            dialog.accept();
        else
            QMessageBox::warning(&dialog, title, u"请保留标出的域，再保存此区域的更改。"_s);
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    text->setFocus();
    return dialog.exec() == QDialog::Accepted && document.isModified();
}

}

bool PagedEditor::openTextRegion(QPointF point)
{
    if (const int position = pictureAt(point, true); position >= 0) {
        const auto cursor = drawingCursor(position);
        const auto drawing = PictureObject::fromFormat(cursor.charFormat());
        if (drawing && drawing->shape && drawing->shape->preset != ShapePreset::Line) {
            startShapeTextEditing(position, point);
            return true;
        }
    }
    if (!m_file || m_layout.pages().isEmpty())
        return false;
    const int page = pageAtViewportY(point.y());
    auto band = m_layout.bandTextAt(page, (point - pageOrigin(page)) / scale());
    if (!band)
        return false;
    return editExistingBand(std::move(*band));
}

bool PagedEditor::editExistingBand(DocumentLayout::BandText band)
{
    QTextDocument editable;
    const bool canEditBand = m_file->populateEditableBand(band.part, editable);
    const auto name = band.header ? u"页眉"_s : u"页脚"_s;
    if (editRegion(this, name, canEditBand ? editable : *band.document, canEditBand,
                   [&] { return m_file->updateBand(band.part, editable); })) {
        m_layout.setSections(m_file->sections());
        cursorChanged(false);
    }
    return true;
}

static HeaderFooterType bandType(const PageSection &section, int page)
{
    if (section.differentFirst && page == 1)
        return HeaderFooterType::First;
    if (section.differentEven && page % 2 == 0)
        return HeaderFooterType::Even;
    return HeaderFooterType::Default;
}

void PagedEditor::editPageBand(bool header)
{
    finishComposition();
    const int index = viewportPage() - 1;
    const auto &pages = m_layout.pages();
    if (!m_file || index < 0 || index >= pages.size() || !pages.at(index).hasBody())
        return;
    if (auto existing = m_layout.bandText(index, header)) {
        editExistingBand(std::move(*existing));
        return;
    }
    const auto &page = pages.at(index);
    const int section = page.section;
    const auto type = bandType(m_file->sections().at(section), page.pageInSection);
    QTextDocument content;
    content.setDefaultFont(m_document.defaultFont());
    content.setModified(false);
    const auto title = header ? u"页眉"_s : u"页脚"_s;
    if (editRegion(this, title, content, true, [&] {
        const auto part = m_file->ensurePageBand(section, type, header);
        return !part.isEmpty() && m_file->updateBand(part, content);
    })) {
        m_layout.setSections(m_file->sections());
        cursorChanged(false);
    }
}

void PagedEditor::insertPageNumber(bool header)
{
    finishComposition();
    const int index = viewportPage() - 1;
    const auto &pages = m_layout.pages();
    if (!m_file || index < 0 || index >= pages.size() || !pages.at(index).hasBody())
        return;
    const auto &page = pages.at(index);
    const auto type = bandType(m_file->sections().at(page.section), page.pageInSection);
    if (m_file->insertPageNumber(page.section, type, header)) {
        m_layout.setSections(m_file->sections());
        cursorChanged(false);
    } else {
        emit editBlocked();
    }
}
