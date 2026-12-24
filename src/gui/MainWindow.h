// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#pragma once

#include "Config.h"
#include "DocumentView.h"
#include "Finder.h"
#include "Icons.h"

#include <QMainWindow>

class Bar;
class BitwiseBar;
class ConversionTable;
class ExportDialog;
class FindReplaceBar;
class GotoOffsetBar;
class QLineEdit;
class QTabWidget;
class QVBoxLayout;
class SelectRangeBar;
class StatusBar;

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;

    /// Open what the user has asked for on the command line or else, depending
    /// on the preferences, the files of the previous session.
    void start(const QStringList &paths);
    void openFiles(const QStringList &paths);

    DocumentView *currentDocument() const;
    QList<DocumentView *> documents() const;

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;

private:
    enum class Wait { No, Yes };

    // Setting up
    void createWidgets();
    void createActions();
    void createMenus();
    QAction *addAction(const QString &text, const QKeySequence &shortcut, void (MainWindow::*slot)());
    QAction *addIconAction(Icons::Id icon, const QString &text, const QKeySequence &shortcut,
                           void (MainWindow::*slot)());
    QAction *addPreferenceAction(const QString &text, const char *key);

    // Keeping everything up to date
    void currentDocumentChanged();
    void updateActions();
    void updateTitles();
    void updatePosition();
    void updateRecentFiles();
    void applyPreference(const QString &key);
    void applyBufferPreferences(ByteBuffer *buffer) const;

    // Files
    void newFile();
    void open();
    void save();
    void saveAs();
    void revert();
    void exportBytes();
    void closeCurrent();
    std::unique_ptr<ByteBuffer> openBuffer(const QString &path, QString *error);
    DocumentView *addDocument(std::unique_ptr<ByteBuffer> buffer);
    bool saveDocument(DocumentView *document, bool chooseName, Wait wait);
    void saveFinished(SaveOperation *operation);
    void closeDocument(DocumentView *document);
    void removeDocument(DocumentView *document);
    bool confirmClosing(DocumentView *document);
    bool confirmQuitting();
    bool loadSession();
    void saveSession() const;

    // Editing
    template<typename LineFunction>
    void edit(void (HexView::*viewFunction)(), LineFunction lineFunction);
    void undo();
    void redo();
    void cut();
    void copy();
    void paste();
    void remove();
    void selectAll();
    void copyOffset();
    void openSelectRange();
    void selectRange();
    void openPreferences();
    void openLayouts();
    void toggleOverwriting();
    void showContextMenu(const QPoint &position);

    // Searching and tools
    void openFind();
    void openReplace();
    void openFindReplace(bool replace);
    void findNext() { find(FindOperation::Next); }
    void findPrevious() { find(FindOperation::Previous); }
    void find(FindOperation::Direction direction);
    void replace();
    void replaceAll();
    bool getPatterns(QByteArray *pattern, QByteArray *replacement = nullptr);
    void openGotoOffset();
    void gotoOffset(const QString &text);
    void openBitwise();
    void performBitwise();

    void openHelp();
    void openAbout();

    void openBar(Bar *bar);
    void closeBar(Bar *bar);
    void focusDocument();
    /// Show progress and keep the buffer busy until the operation ends.
    void runOnBuffer(AsyncOperation *operation, ByteBuffer *buffer);

    Preferences m_preferences;
    History m_history;

    QTabWidget *m_tabs;
    QVBoxLayout *m_progressBox;
    ConversionTable *m_conversionTable;
    StatusBar *m_statusBar;
    FindReplaceBar *m_findBar;
    GotoOffsetBar *m_gotoBar;
    SelectRangeBar *m_rangeBar;
    BitwiseBar *m_bitwiseBar;
    ExportDialog *m_exportDialog = nullptr;
    QToolBar *m_toolBar;
    DocumentView *m_document = nullptr; ///< the current one
    int m_operations = 0;
    bool m_blocked = false; ///< waiting for a file to be saved before closing it

    QAction *m_newAction, *m_openAction, *m_saveAction, *m_saveAsAction, *m_revertAction;
    QAction *m_exportAction, *m_closeAction, *m_quitAction;
    QAction *m_undoAction, *m_redoAction, *m_cutAction, *m_copyAction, *m_pasteAction;
    QAction *m_deleteAction, *m_copyOffsetAction, *m_selectAllAction, *m_selectRangeAction;
    QAction *m_preferencesAction, *m_toolBarAction, *m_layoutsAction;
    QAction *m_statusBarAction, *m_statusOffsetAction, *m_statusSelectionAction, *m_statusModeAction;
    QAction *m_findAction, *m_findNextAction, *m_findPreviousAction, *m_replaceAction, *m_gotoAction;
    QAction *m_conversionTableAction, *m_bitwiseAction, *m_performBitwiseAction;
    QAction *m_helpAction, *m_aboutAction;
    QList<QAction *> m_recentActions;
};
