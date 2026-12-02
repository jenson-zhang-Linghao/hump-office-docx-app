#pragma once

#include <QMainWindow>
#include <memory>

class DocxFile;
class DocumentStatusBar;
class FindBar;
class NavigationPane;
class PagedEditor;
class Ribbon;
class QComboBox;
class QMenu;

class MainWindow final : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow();
    ~MainWindow() override;

    void openPath(const QString &path);

protected:
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    PagedEditor *m_editor = nullptr;
    FindBar *m_findBar = nullptr;
    NavigationPane *m_navigation = nullptr;
    QAction *m_focusView = nullptr;
    Ribbon *m_ribbon = nullptr;
    std::unique_ptr<DocxFile> m_file;
    QString m_path;
    bool m_importNeedsSaveAs = false;
    quint64 m_openRequest = 0;
    QAction *m_undo = nullptr;
    QAction *m_redo = nullptr;
    QAction *m_copy = nullptr;
    QAction *m_cut = nullptr;
    QAction *m_paste = nullptr;
    QAction *m_bold = nullptr;
    QAction *m_italic = nullptr;
    QAction *m_underline = nullptr;
    QAction *m_strike = nullptr;
    QAction *m_superscript = nullptr;
    QAction *m_subscript = nullptr;
    QAction *m_fontColor = nullptr;
    QAction *m_paragraphSettings = nullptr;
    QMenu *m_cover = nullptr;
    QAction *m_blankPage = nullptr;
    QAction *m_pageBreak = nullptr;
    QMenu *m_link = nullptr;
    QAction *m_removeLink = nullptr;
    QAction *m_openLink = nullptr;
    QMenu *m_insertTable = nullptr;
    QAction *m_insertTableDialog = nullptr;
    QAction *m_insertPicture = nullptr;
    QMenu *m_insertTextBox = nullptr;
    QMenu *m_insertShape = nullptr;
    QList<QAction *> m_alignments;
    QList<QAction *> m_ribbonFormatting;
    QComboBox *m_fonts = nullptr;
    QComboBox *m_size = nullptr;
    DocumentStatusBar *m_documentStatus = nullptr;

    void beginFind(bool replace);
    void newDocument();
    void chooseDocument();
    bool saveDocument(bool choosePath = false);
    bool confirmCloseDocument();
    void changeFontSize(bool increase);
    void showInsertTableDialog();
    void showInsertPictureDialog();
    void showParagraphSettings();
    void updateState();
};
