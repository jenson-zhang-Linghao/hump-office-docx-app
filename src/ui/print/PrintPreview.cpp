#include "ui/print/PrintPreview.h"
#include "editor/PagedEditor.h"
#include "ui/print/DocumentPrinting.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPrintDialog>
#include <QPrinterInfo>
#include <QPushButton>
#include <QRadioButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace {

using namespace Qt::StringLiterals;

enum Scope { AllPages, CurrentPage, Selection, FromTo, CustomRange };

class PreviewPage final : public QWidget
{
public:
    PreviewPage(const DocumentPrinting &document, int page)
        : m_document(&document), m_page(page)
    {
        setObjectName(u"printPreviewPage"_s);
        setAccessibleName(u"打印页面预览"_s);
        setMinimumSize(260, 230);
    }

    const DocumentPrinting &document() const { return *m_document; }

    void showPage(const DocumentPrinting &document, int page)
    {
        if (m_document == &document && m_page == page)
            return;
        m_document = &document;
        m_page = page;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.fillRect(rect(), QColor(u"#e6ebf2"_s));
        const QSizeF available = rect().adjusted(16, 16, -16, -16).size();
        const QSizeF paper = m_document->pageSize(m_page).scaled(available, Qt::KeepAspectRatio);
        QRectF page(QPointF(), paper);
        page.moveCenter(QRectF(rect()).center());
        painter.fillRect(page.translated(1, 3), QColor(29, 45, 73, 24));
        painter.fillRect(page, Qt::white);
        m_document->paintPage(painter, m_page, page);
        painter.setPen(QColor(u"#ccd5e1"_s));
        painter.drawRect(page);
    }

private:
    const DocumentPrinting *m_document;
    int m_page;
};

void refreshPrinters(QComboBox &printers)
{
    const auto previous = printers.currentData().toString();
    const QSignalBlocker blocker(&printers);
    printers.clear();
    for (const auto &name : QPrinterInfo::availablePrinterNames())
        printers.addItem(name, name);
    printers.setEnabled(printers.count() > 0);
    if (printers.count() == 0) {
        printers.addItem(u"未检测到打印机"_s);
        return;
    }
    int index = printers.findData(previous);
    if (index < 0)
        index = printers.findData(QPrinterInfo::defaultPrinterName());
    printers.setCurrentIndex(qMax(0, index));
}

void savePdf(const DocumentPrinting &document, const QString &title, const QPageRanges &range,
             PagedEditor &editor, QDialog &preview)
{
    QFileDialog dialog(&preview, u"保存为 PDF"_s, title + u".pdf"_s, u"PDF 文件 (*.pdf)"_s);
    dialog.setAcceptMode(QFileDialog::AcceptSave);
    dialog.setDefaultSuffix(u"pdf"_s);
    QObject::connect(&editor, &PagedEditor::documentLoaded, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QSaveFile file(dialog.selectedFiles().first());
    if (!file.open(QIODevice::WriteOnly) || !document.writePdf(file, title, range) || !file.commit())
        QMessageBox::warning(&preview, u"无法保存 PDF"_s, u"请检查目标文件是否可写或换一个保存位置。"_s);
}

}

void showPrintPreview(PagedEditor &editor, const QString &title, QWidget *parent)
{
    const DocumentPrinting document(editor.layoutForPrinting());
    const int pageCount = document.pageCount();
    if (pageCount == 0)
        return;
    QTextDocument selection;
    std::unique_ptr<DocumentLayout> selectionLayout;
    std::optional<DocumentPrinting> selectedDocument;

    QDialog dialog(parent);
    dialog.setObjectName(u"printPreviewDialog"_s);
    dialog.setWindowTitle(u"打印预览 · %1"_s.arg(title));
    dialog.resize(950, 720);
    QObject::connect(&editor, &PagedEditor::documentLoaded, &dialog, &QDialog::reject);
    auto *layout = new QVBoxLayout(&dialog);
    auto *columns = new QHBoxLayout;
    layout->addLayout(columns, 1);

    auto *settings = new QFormLayout;
    columns->addLayout(settings);
    auto *printers = new QComboBox;
    printers->setObjectName(u"printPrinter"_s);
    printers->setAccessibleName(u"打印机"_s);
    printers->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    printers->setMinimumContentsLength(15);
    refreshPrinters(*printers);
    auto *printerRow = new QHBoxLayout;
    auto *refresh = new QPushButton(u"刷新"_s);
    printerRow->addWidget(printers, 1);
    printerRow->addWidget(refresh);
    settings->addRow(u"打印机"_s, printerRow);

    auto *copies = new QSpinBox;
    copies->setObjectName(u"printCopies"_s);
    copies->setAccessibleName(u"份数"_s);
    copies->setRange(1, 999);
    settings->addRow(u"份数"_s, copies);
    auto *collate = new QCheckBox(u"逐份打印"_s);
    collate->setChecked(true);
    settings->addRow(QString(), collate);

    auto *scopes = new QButtonGroup(&dialog);
    scopes->setObjectName(u"printScope"_s);
    const auto addScope = [&](Scope scope, const QString &text, const QString &label = {}) {
        auto *button = new QRadioButton(text);
        scopes->addButton(button, scope);
        settings->addRow(label, button);
        return button;
    };
    addScope(AllPages, u"全部页面"_s, u"打印范围"_s)->setChecked(true);
    addScope(CurrentPage, u"当前预览页"_s);
    auto *selectionScope = addScope(Selection, u"所选内容"_s);
    selectionScope->setEnabled(editor.isEditingTextBox() ? editor.textBoxHasSelection() : editor.hasSelection());
    addScope(FromTo, u"连续页码"_s);
    auto *from = new QSpinBox;
    from->setObjectName(u"printFromPage"_s);
    from->setRange(1, pageCount);
    auto *to = new QSpinBox;
    to->setObjectName(u"printToPage"_s);
    to->setRange(1, pageCount);
    to->setValue(pageCount);
    settings->addRow(u"起始页"_s, from);
    settings->addRow(u"结束页"_s, to);
    addScope(CustomRange, u"自定义范围"_s);
    auto *range = new QLineEdit;
    range->setObjectName(u"printPageRange"_s);
    range->setAccessibleName(u"自定义页码范围"_s);
    range->setPlaceholderText(u"例如 2, 5-8"_s);
    settings->addRow(QString(), range);
    auto *rangeError = new QLabel;
    rangeError->setObjectName(u"printRangeError"_s);
    rangeError->setStyleSheet(u"color: #a12424;"_s);
    rangeError->setWordWrap(true);
    settings->addRow(rangeError);

    auto *previewLayout = new QVBoxLayout;
    columns->addLayout(previewLayout, 1);
    int fullPage = qBound(1, editor.viewportPage(), pageCount);
    auto *preview = new PreviewPage(document, fullPage);
    previewLayout->addWidget(preview, 1);

    auto *navigation = new QHBoxLayout;
    auto *previous = new QPushButton(u"上一页"_s);
    auto *next = new QPushButton(u"下一页"_s);
    auto *page = new QSpinBox;
    page->setObjectName(u"printPreviewPageNumber"_s);
    page->setAccessibleName(u"预览页码"_s);
    page->setRange(1, pageCount);
    page->setValue(fullPage);
    page->setKeyboardTracking(false);
    auto *total = new QLabel;
    navigation->addStretch();
    navigation->addWidget(previous);
    navigation->addWidget(page);
    navigation->addWidget(total);
    navigation->addWidget(next);
    navigation->addStretch();
    previewLayout->addLayout(navigation);

    auto *buttons = new QDialogButtonBox;
    auto *print = buttons->addButton(u"打印"_s, QDialogButtonBox::AcceptRole);
    print->setObjectName(u"printSubmit"_s);
    auto *system = buttons->addButton(u"系统打印…"_s, QDialogButtonBox::ActionRole);
    system->setToolTip(u"使用系统对话框选择纸张和打印机选项。已指定的页码范围以此处设置为准。"_s);
    auto *pdf = buttons->addButton(u"保存为 PDF…"_s, QDialogButtonBox::ActionRole);
    pdf->setObjectName(u"printSavePdf"_s);
    buttons->addButton(u"关闭"_s, QDialogButtonBox::RejectRole);
    layout->addWidget(buttons);

    const auto chosenRange = [&]() -> std::optional<QPageRanges> {
        QPageRanges pages;
        switch (scopes->checkedId()) {
        case CurrentPage:
            pages.addPage(page->value());
            break;
        case FromTo:
            if (from->value() > to->value())
                return std::nullopt;
            pages.addRange(from->value(), to->value());
            break;
        case CustomRange:
            return DocumentPrinting::parsePageRanges(range->text(), pageCount);
        default:
            break;
        }
        return pages;
    };
    const auto sync = [&] {
        auto scope = scopes->checkedId();
        if (scope == Selection && !selectedDocument) {
            selectionLayout = editor.selectionLayoutForPrinting(selection);
            if (selectionLayout) {
                selectedDocument.emplace(*selectionLayout);
            } else {
                scopes->button(AllPages)->setChecked(true);
                selectionScope->setEnabled(false);
                scope = AllPages;
            }
        }
        const auto &active = scope == Selection ? *selectedDocument : document;
        if (&preview->document() != &active) {
            const QSignalBlocker blocker(page);
            if (scope == Selection)
                fullPage = page->value();
            page->setMaximum(active.pageCount());
            page->setValue(scope == Selection ? 1 : fullPage);
        }
        preview->showPage(active, page->value());
        total->setText(u"/ %1 页"_s.arg(page->maximum()));
        previous->setEnabled(page->value() > 1);
        next->setEnabled(page->value() < page->maximum());
        collate->setEnabled(copies->value() > 1);
        from->setEnabled(scope == FromTo);
        to->setEnabled(scope == FromTo);
        range->setEnabled(scope == CustomRange);
        const bool valid = chosenRange().has_value();
        rangeError->setText(valid ? QString() : scope == FromTo ? u"起始页不能大于结束页。"_s
            : u"请输入 1 到 %1 之间的页码或范围。"_s.arg(pageCount));
        rangeError->setVisible(!valid);
        print->setEnabled(valid && printers->currentData().isValid());
        system->setEnabled(valid);
        pdf->setEnabled(valid);
    };
    sync();
    QObject::connect(previous, &QPushButton::clicked, page, &QSpinBox::stepDown);
    QObject::connect(next, &QPushButton::clicked, page, &QSpinBox::stepUp);
    QObject::connect(page, &QSpinBox::valueChanged, &dialog, sync);
    QObject::connect(copies, &QSpinBox::valueChanged, &dialog, sync);
    QObject::connect(from, &QSpinBox::valueChanged, &dialog, sync);
    QObject::connect(to, &QSpinBox::valueChanged, &dialog, sync);
    QObject::connect(range, &QLineEdit::textChanged, &dialog, sync);
    QObject::connect(scopes, &QButtonGroup::idClicked, &dialog, sync);
    QObject::connect(printers, &QComboBox::currentIndexChanged, &dialog, sync);
    QObject::connect(refresh, &QPushButton::clicked, &dialog, [&] {
        refreshPrinters(*printers);
        sync();
    });

    const auto output = [&](bool systemDialog) {
        const auto scope = chosenRange();
        if (!scope)
            return;
        const auto &active = preview->document();
        const auto name = printers->currentData().toString();
        const auto info = name.isEmpty() ? QPrinterInfo::defaultPrinter() : QPrinterInfo::printerInfo(name);
        QPrinter printer(info, QPrinter::HighResolution);
        if (!systemDialog && (info.isNull() || !printer.isValid() || printer.printerName() != name)) {
            refreshPrinters(*printers);
            sync();
            QMessageBox::warning(&dialog, u"打印机不可用"_s, u"请重新选择打印机。"_s);
            return;
        }
        if (printer.isValid())
            printer.setPageLayout(active.paperLayout(scope->isEmpty() ? page->value() : scope->firstPage()));
        printer.setDocName(title);
        printer.setCopyCount(copies->value());
        printer.setCollateCopies(collate->isChecked());
        if (systemDialog) {
            QPrintDialog native(&printer, &dialog);
            native.setMinMax(1, active.pageCount());
            native.setOption(QAbstractPrintDialog::PrintSelection, false);
            native.setOption(QAbstractPrintDialog::PrintPageRange, scope->isEmpty() && active.pageCount() > 1);
            if (scope->toRangeList().size() == 1)
                native.setFromTo(scope->firstPage(), scope->lastPage());
            QObject::connect(&editor, &PagedEditor::documentLoaded, &native, &QDialog::reject);
            if (native.exec() != QDialog::Accepted)
                return;
        }
        if (!scope->isEmpty()) {
            printer.setPrintRange(QPrinter::PageRange);
            printer.setPageRanges(*scope);
        }
        if (active.print(printer, page->value()))
            dialog.accept();
        else
            QMessageBox::warning(&dialog, u"打印失败"_s, u"无法完成打印，请检查打印机或输出文件。"_s);
    };
    QObject::connect(print, &QPushButton::clicked, &dialog, [&] { output(false); });
    QObject::connect(system, &QPushButton::clicked, &dialog, [&] { output(true); });
    QObject::connect(pdf, &QPushButton::clicked, &dialog, [&] {
        if (const auto pages = chosenRange())
            savePdf(preview->document(), title, *pages, editor, dialog);
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.exec();
}
