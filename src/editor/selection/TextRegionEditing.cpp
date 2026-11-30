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
        if (drawing && drawing->shape && drawing->shape->text) {
            selectPicture(position);
            cursorChanged(false);
            editSelectedTextBox();
            return true;
        }
    }
    if (!m_file || m_layout.pages().isEmpty())
        return false;
    const int page = pageAtViewportY(point.y());
    auto band = m_layout.bandTextAt(page, (point - pageOrigin(page)) / scale());
    if (!band)
        return false;
    QTextDocument editable;
    const bool canEditBand = m_file->populateEditableBand(band->part, editable);
    const auto name = band->header ? u"页眉"_s : u"页脚"_s;
    if (editRegion(this, name, canEditBand ? editable : *band->document, canEditBand,
                   [&] { return m_file->updateBand(band->part, editable); })) {
        m_layout.setSections(m_file->sections());
        cursorChanged(false);
    }
    return true;
}

void PagedEditor::editSelectedTextBox()
{
    const auto drawing = selectedPicture();
    if (!drawing || !drawing->shape || !drawing->shape->text)
        return;
    QTextDocument text;
    text.setPlainText(drawing->shape->text->text);
    text.setModified(false);
    if (!editRegion(this, u"文本框"_s, text, canCut() && drawing->shape->text->editable))
        return;
    const auto contents = text.toPlainText();
    if (contents != drawing->shape->text->text) {
        auto changed = std::make_shared<Drawing>(*drawing);
        changed->shape->text->text = contents;
        replaceSelectedPicture(changed);
    }
}

void PagedEditor::insertTextBox()
{
    finishComposition();
    if (!canPaste()) {
        emit editBlocked();
        return;
    }
    QTextDocument text;
    if (!editRegion(this, u"插入文本框"_s, text, true))
        return;
    if (hasSelection()) {
        m_cursor.setPosition(m_selection.end());
        m_selection.clearFlow();
    }
    Drawing drawing;
    drawing.name = u"文本框"_s;
    drawing.lockAspect = false;
    drawing.size = QSizeF(240, 88);
    drawing.shape.emplace();
    drawing.shape->fill = Qt::white;
    drawing.shape->text.emplace();
    drawing.shape->text->text = text.toPlainText();
    insertDrawing(std::move(drawing), true);
}
