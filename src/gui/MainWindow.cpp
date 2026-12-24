// SPDX-License-Identifier: GPL-2.0-or-later
// Bless hex editor, C++/Qt port.
// Based on Bless, Copyright (c) 2004-2020 Alexandros Frantzis and contributors.

#include "MainWindow.h"

#include "Bars.h"
#include "Bitwise.h"
#include "ConversionTable.h"
#include "Error.h"
#include "ExportDialog.h"
#include "LayoutDialog.h"
#include "MessageBoxes.h"
#include "NumberFormat.h"
#include "PreferencesDialog.h"
#include "ProgressRow.h"
#include "SaveOperation.h"
#include "StatusBar.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QShortcut>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBrowser>
#include <QToolBar>
#include <QUrl>
#include <QVBoxLayout>

static QString pref(const char *key)
{
    return QLatin1String(key);
}

MainWindow::MainWindow()
    : m_preferences(QStringLiteral(":/default-preferences.xml"),
                    Config::userPath(QStringLiteral("preferences.xml"))),
      m_history(Config::userPath(QStringLiteral("history.xml")))
{
    setAcceptDrops(true);
    createWidgets();
    createActions();
    createMenus();

    connect(&m_preferences, &Preferences::changed, this, &MainWindow::applyPreference);
    connect(&m_history, &History::changed, this, &MainWindow::updateRecentFiles);
    for (const char *key : {"View.Toolbar.Show", "View.Statusbar.Show", "View.Statusbar.Offset",
                            "View.Statusbar.Selection", "View.Statusbar.Overwrite",
                            "Tools.ConversionTable.Show", "Tools.ConversionTable.LEDecoding",
                            "Tools.ConversionTable.UnsignedAsHex"})
        applyPreference(pref(key));
    updateRecentFiles();
    currentDocumentChanged();
    resize(780, 600);
}

MainWindow::~MainWindow()
{
    // Nobody should be told about what is being destroyed.
    disconnect(m_tabs, nullptr, this, nullptr);
    const QList<DocumentView *> all = documents();
    for (DocumentView *document : all) {
        disconnect(document->buffer(), nullptr, this, nullptr);
        disconnect(document->hexView(), nullptr, this, nullptr);
    }
}

//
// Setting up
//

void MainWindow::createWidgets()
{
    m_tabs = new QTabWidget(this);
    m_tabs->setDocumentMode(true);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setElideMode(Qt::ElideMiddle);
    m_tabs->tabBar()->setFocusPolicy(Qt::NoFocus);
    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::currentDocumentChanged);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this,
            [this](int index) { closeDocument(static_cast<DocumentView *>(m_tabs->widget(index))); });

    m_findBar = new FindReplaceBar(this);
    m_gotoBar = new GotoOffsetBar(this);
    m_rangeBar = new SelectRangeBar(this);
    m_bitwiseBar = new BitwiseBar(this);
    m_conversionTable = new ConversionTable(this);
    m_statusBar = new StatusBar(this);
    setStatusBar(m_statusBar);

    auto *central = new QWidget(this);
    auto *box = new QVBoxLayout(central);
    box->setContentsMargins(0, 0, 0, 0);
    box->setSpacing(0);
    box->addWidget(m_tabs, 1);
    for (Bar *bar : {static_cast<Bar *>(m_findBar), static_cast<Bar *>(m_gotoBar),
                     static_cast<Bar *>(m_rangeBar), static_cast<Bar *>(m_bitwiseBar)}) {
        bar->hide();
        box->addWidget(bar);
        connect(bar, &Bar::closeRequested, this, [=] { closeBar(bar); });
    }
    box->addWidget(m_conversionTable);
    m_progressBox = new QVBoxLayout;
    box->addLayout(m_progressBox);
    setCentralWidget(central);

    connect(m_findBar, &FindReplaceBar::findNextRequested, this, &MainWindow::findNext);
    connect(m_findBar, &FindReplaceBar::findPreviousRequested, this, &MainWindow::findPrevious);
    connect(m_findBar, &FindReplaceBar::replaceRequested, this, &MainWindow::replace);
    connect(m_findBar, &FindReplaceBar::replaceAllRequested, this, &MainWindow::replaceAll);
    connect(m_gotoBar, &GotoOffsetBar::requested, this, &MainWindow::gotoOffset);
    connect(m_rangeBar, &SelectRangeBar::requested, this, &MainWindow::selectRange);
    connect(m_bitwiseBar, &BitwiseBar::requested, this, &MainWindow::performBitwise);
    connect(m_bitwiseBar, &BitwiseBar::readyChanged, this, &MainWindow::updateActions);
    connect(m_statusBar, &StatusBar::baseChanged, this, &MainWindow::updatePosition);
    connect(m_statusBar->modeLabel(), &ClickableLabel::clicked, this, &MainWindow::toggleOverwriting);

    connect(m_conversionTable, &ConversionTable::closeRequested, this, [this] {
        m_preferences.set(pref("Tools.ConversionTable.Show"), false);
        focusDocument();
    });
    connect(m_conversionTable->littleEndianCheck(), &QCheckBox::toggled, this,
            [this](bool on) { m_preferences.set(pref("Tools.ConversionTable.LEDecoding"), on); });
    connect(m_conversionTable->unsignedAsHexCheck(), &QCheckBox::toggled, this,
            [this](bool on) { m_preferences.set(pref("Tools.ConversionTable.UnsignedAsHex"), on); });
}

QAction *MainWindow::addAction(const QString &text, const QKeySequence &shortcut, void (MainWindow::*slot)())
{
    auto *action = new QAction(text, this);
    action->setShortcut(shortcut);
    connect(action, &QAction::triggered, this, slot);
    QWidget::addAction(action); // so that the shortcut works even if it is in no visible menu
    return action;
}

QAction *MainWindow::addIconAction(Icons::Id icon, const QString &text, const QKeySequence &shortcut,
                                   void (MainWindow::*slot)())
{
    QAction *action = addAction(text, shortcut, slot);
    action->setIcon(Icons::get(icon));
    return action;
}

/// An action that turns a preference on or off.
QAction *MainWindow::addPreferenceAction(const QString &text, const char *key)
{
    auto *action = new QAction(text, this);
    const QString name = pref(key);
    action->setCheckable(true);
    action->setChecked(m_preferences.isTrue(name));
    connect(action, &QAction::toggled, this, [=](bool on) { m_preferences.set(name, on); });
    connect(&m_preferences, &Preferences::changed, action, [=](const QString &changed) {
        if (changed == name)
            action->setChecked(m_preferences.isTrue(name));
    });
    return action;
}

void MainWindow::createActions()
{
    const auto keys = [](int combination) { return QKeySequence(combination); };
    const int ctrl = Qt::CTRL;
    const int ctrlShift = int(Qt::CTRL) | int(Qt::SHIFT);

    m_newAction = addIconAction(Icons::New, tr("&New"), keys(ctrl | Qt::Key_N), &MainWindow::newFile);
    m_openAction = addIconAction(Icons::Open, tr("&Open..."), keys(ctrl | Qt::Key_O), &MainWindow::open);
    m_saveAction = addIconAction(Icons::Save, tr("&Save"), keys(ctrl | Qt::Key_S), &MainWindow::save);
    m_saveAsAction = addAction(tr("Save &As..."), keys(ctrlShift | Qt::Key_S), &MainWindow::saveAs);
    m_revertAction = addAction(tr("&Revert"), QKeySequence(), &MainWindow::revert);
    m_exportAction = addAction(tr("&Export..."), QKeySequence(), &MainWindow::exportBytes);
    m_closeAction = addAction(tr("&Close"), keys(ctrl | Qt::Key_W), &MainWindow::closeCurrent);
    m_quitAction = new QAction(tr("&Quit"), this);
    m_quitAction->setShortcut(keys(ctrl | Qt::Key_Q));
    connect(m_quitAction, &QAction::triggered, this, &QWidget::close);

    m_undoAction = addIconAction(Icons::Undo, tr("&Undo"), keys(ctrl | Qt::Key_Z), &MainWindow::undo);
    m_redoAction = addIconAction(Icons::Redo, tr("&Redo"), keys(ctrlShift | Qt::Key_Z), &MainWindow::redo);
    m_redoAction->setShortcuts({keys(ctrlShift | Qt::Key_Z), keys(ctrl | Qt::Key_Y)});
    m_cutAction = addIconAction(Icons::Cut, tr("Cu&t"), keys(ctrl | Qt::Key_X), &MainWindow::cut);
    m_copyAction = addIconAction(Icons::Copy, tr("&Copy"), keys(ctrl | Qt::Key_C), &MainWindow::copy);
    m_pasteAction = addIconAction(Icons::Paste, tr("&Paste"), keys(ctrl | Qt::Key_V), &MainWindow::paste);
    m_deleteAction = addAction(tr("&Delete"), keys(Qt::Key_Delete), &MainWindow::remove);
    m_copyOffsetAction = addAction(tr("Copy &Offset(s)"), keys(ctrlShift | Qt::Key_C), &MainWindow::copyOffset);
    m_selectAllAction = addAction(tr("Select &All"), keys(ctrl | Qt::Key_A), &MainWindow::selectAll);
    m_selectRangeAction = addAction(tr("&Select Range"), keys(ctrlShift | Qt::Key_R), &MainWindow::openSelectRange);
    m_preferencesAction = addAction(tr("Pr&eferences"), QKeySequence(), &MainWindow::openPreferences);

    m_toolBarAction = addPreferenceAction(tr("&Toolbar"), "View.Toolbar.Show");
    m_statusBarAction = addPreferenceAction(tr("&Show"), "View.Statusbar.Show");
    m_statusOffsetAction = addPreferenceAction(tr("&Offset"), "View.Statusbar.Offset");
    m_statusSelectionAction = addPreferenceAction(tr("Se&lection"), "View.Statusbar.Selection");
    m_statusModeAction = addPreferenceAction(tr("O&verwrite"), "View.Statusbar.Overwrite");
    m_layoutsAction = addAction(tr("&Layouts..."), keys(ctrlShift | Qt::Key_L), &MainWindow::openLayouts);

    m_findAction = addIconAction(Icons::Find, tr("&Find"), keys(ctrl | Qt::Key_F), &MainWindow::openFind);
    m_findNextAction = addAction(tr("Find &Next"), keys(Qt::Key_F3), &MainWindow::findNext);
    m_findPreviousAction = addAction(tr("Find &Previous"), keys(int(Qt::SHIFT) | Qt::Key_F3), &MainWindow::findPrevious);
    m_replaceAction = addIconAction(Icons::Replace, tr("&Replace"), keys(ctrl | Qt::Key_R), &MainWindow::openReplace);
    m_gotoAction = addAction(tr("&Goto Offset"), keys(ctrl | Qt::Key_G), &MainWindow::openGotoOffset);

    m_conversionTableAction = addPreferenceAction(tr("&Conversion Table"), "Tools.ConversionTable.Show");
    m_bitwiseAction = addAction(tr("&Bitwise Operations"), keys(ctrl | Qt::Key_B), &MainWindow::openBitwise);
    m_performBitwiseAction = addAction(tr("Perform Operation"), keys(ctrlShift | Qt::Key_B), &MainWindow::performBitwise);

    m_helpAction = addAction(tr("&Contents"), keys(Qt::Key_F1), &MainWindow::openHelp);
    m_aboutAction = addAction(tr("&About"), QKeySequence(), &MainWindow::openAbout);
    m_aboutAction->setMenuRole(QAction::AboutRole);

    for (int i = 0; i < History::MaxSize; ++i) {
        auto *action = new QAction(this);
        connect(action, &QAction::triggered, this, [=] { openFiles({action->data().toString()}); });
        m_recentActions.append(action);
    }

    // Switching between tabs
    for (int i = 1; i <= 9; ++i) {
        auto *shortcut = new QShortcut(keys(int(Qt::ALT) | (Qt::Key_0 + i)), this);
        connect(shortcut, &QShortcut::activated, this, [=] { m_tabs->setCurrentIndex(i - 1); });
    }
    const auto addTabShortcut = [&](int combination, int step) {
        auto *shortcut = new QShortcut(keys(combination), this);
        connect(shortcut, &QShortcut::activated, this, [=] {
            if (m_tabs->count() > 0)
                m_tabs->setCurrentIndex((m_tabs->currentIndex() + step + m_tabs->count()) % m_tabs->count());
        });
    };
    addTabShortcut(int(Qt::ALT) | Qt::Key_Left, -1);
    addTabShortcut(int(Qt::ALT) | Qt::Key_Right, 1);
    addTabShortcut(ctrl | Qt::Key_PageUp, -1);
    addTabShortcut(ctrl | Qt::Key_PageDown, 1);
}

void MainWindow::createMenus()
{
    QMenu *file = menuBar()->addMenu(tr("&File"));
    file->addAction(m_newAction);
    file->addAction(m_openAction);
    file->addSeparator();
    file->addAction(m_saveAction);
    file->addAction(m_saveAsAction);
    file->addAction(m_revertAction);
    file->addSeparator();
    file->addAction(m_exportAction);
    file->addSeparator();
    file->addActions(m_recentActions);
    file->addSeparator();
    file->addAction(m_closeAction);
    file->addAction(m_quitAction);

    QMenu *edit = menuBar()->addMenu(tr("&Edit"));
    edit->addAction(m_undoAction);
    edit->addAction(m_redoAction);
    edit->addSeparator();
    edit->addAction(m_cutAction);
    edit->addAction(m_copyAction);
    edit->addAction(m_pasteAction);
    edit->addAction(m_deleteAction);
    edit->addAction(m_copyOffsetAction);
    edit->addSeparator();
    edit->addAction(m_selectAllAction);
    edit->addAction(m_selectRangeAction);
    edit->addSeparator();
    edit->addAction(m_preferencesAction);

    QMenu *view = menuBar()->addMenu(tr("&View"));
    view->addAction(m_toolBarAction);
    QMenu *status = view->addMenu(tr("&Statusbar"));
    status->addAction(m_statusBarAction);
    status->addSeparator();
    status->addAction(m_statusOffsetAction);
    status->addAction(m_statusSelectionAction);
    status->addAction(m_statusModeAction);
    view->addSeparator();
    view->addAction(m_layoutsAction);

    QMenu *search = menuBar()->addMenu(tr("&Search"));
    search->addAction(m_findAction);
    search->addAction(m_findNextAction);
    search->addAction(m_findPreviousAction);
    search->addSeparator();
    search->addAction(m_replaceAction);
    search->addSeparator();
    search->addAction(m_gotoAction);

    QMenu *tools = menuBar()->addMenu(tr("&Tools"));
    tools->addAction(m_conversionTableAction);
    tools->addAction(m_bitwiseAction);

    QMenu *help = menuBar()->addMenu(tr("&Help"));
    help->addAction(m_helpAction);
    help->addAction(m_aboutAction);

    m_toolBar = new QToolBar(tr("Toolbar"), this);
    m_toolBar->setObjectName(QStringLiteral("toolBar"));
    m_toolBar->setMovable(false);
    m_toolBar->toggleViewAction()->setEnabled(false); // the View menu is for that
    m_toolBar->setContextMenuPolicy(Qt::PreventContextMenu);
    m_toolBar->addActions({m_newAction, m_openAction, m_saveAction});
    m_toolBar->addSeparator();
    m_toolBar->addActions({m_undoAction, m_redoAction});
    m_toolBar->addSeparator();
    m_toolBar->addActions({m_cutAction, m_copyAction, m_pasteAction});
    m_toolBar->addSeparator();
    m_toolBar->addActions({m_findAction, m_replaceAction});
    addToolBar(m_toolBar);
}

void MainWindow::start(const QStringList &paths)
{
    if (!paths.isEmpty()) {
        openFiles(paths);
    } else if (m_preferences.isTrue(pref("Session.LoadPrevious"))
               && QFile::exists(Config::userPath(QStringLiteral("last.session")))) {
        if (!m_preferences.isTrue(pref("Session.AskBeforeLoading"))
            || QMessageBox::question(this, QStringLiteral("Bless"),
                                     tr("Do you want to load your previous session?")) == QMessageBox::Yes)
            loadSession();
    }
    if (m_tabs->count() == 0)
        newFile();
    focusDocument();
}

//
// Keeping everything up to date
//

DocumentView *MainWindow::currentDocument() const
{
    return static_cast<DocumentView *>(m_tabs->currentWidget());
}

QList<DocumentView *> MainWindow::documents() const
{
    QList<DocumentView *> list;
    for (int i = 0; i < m_tabs->count(); ++i)
        list.append(static_cast<DocumentView *>(m_tabs->widget(i)));
    return list;
}

void MainWindow::focusDocument()
{
    if (m_document)
        m_document->hexView()->setFocus();
}

void MainWindow::currentDocumentChanged()
{
    m_document = currentDocument();
    updateTitles();
    updateActions();
    updatePosition();
    focusDocument();
}

void MainWindow::updateActions()
{
    const HexView *view = m_document ? m_document->hexView() : nullptr;
    const ByteBuffer *buffer = m_document ? m_document->buffer() : nullptr;
    const bool idle = buffer && !buffer->isBusy() && !m_blocked;
    const bool selected = view && !view->selection().isEmpty();

    m_newAction->setEnabled(!m_blocked);
    m_openAction->setEnabled(!m_blocked);
    for (QAction *action : m_recentActions)
        action->setEnabled(!m_blocked);
    m_saveAction->setEnabled(idle && !buffer->hasDiskConflict());
    m_saveAsAction->setEnabled(idle && !buffer->hasDiskConflict());
    m_revertAction->setEnabled(idle && buffer->hasFile() && (buffer->hasChanged() || buffer->hasDiskConflict()));
    m_exportAction->setEnabled(buffer && !m_blocked);
    m_closeAction->setEnabled(idle);

    m_undoAction->setEnabled(idle && buffer->canUndo());
    m_redoAction->setEnabled(idle && buffer->canRedo());
    m_cutAction->setEnabled(idle && view->canCut());
    m_copyAction->setEnabled(selected);
    m_pasteAction->setEnabled(idle);
    m_deleteAction->setEnabled(idle && buffer->isResizable());
    for (QAction *action : {m_copyOffsetAction, m_selectAllAction, m_selectRangeAction, m_layoutsAction,
                            m_findAction, m_gotoAction, m_bitwiseAction, m_replaceAction})
        action->setEnabled(view != nullptr);
    m_findNextAction->setEnabled(idle);
    m_findPreviousAction->setEnabled(idle);
    m_performBitwiseAction->setEnabled(idle && m_bitwiseBar->isReady());
}

void MainWindow::updateTitles()
{
    for (int i = 0; i < m_tabs->count(); ++i) {
        const auto *document = static_cast<DocumentView *>(m_tabs->widget(i));
        const ByteBuffer *buffer = document->buffer();
        QString name = document->name();
        name.replace(QLatin1Char('&'), QLatin1String("&&"));
        m_tabs->setTabText(i, buffer->hasChanged() ? name + QLatin1Char('*') : name);
        m_tabs->setTabToolTip(i, buffer->fileName());
        m_tabs->tabBar()->setTabTextColor(i, buffer->hasDiskConflict() ? QColor(Qt::blue) : QColor());
    }

    if (m_document) {
        const ByteBuffer *buffer = m_document->buffer();
        setWindowTitle(buffer->fileName() + QLatin1String(buffer->hasChanged() ? " * - Bless" : " - Bless"));
    } else {
        setWindowTitle(QStringLiteral("Bless"));
    }
}

/// Update whatever depends on the cursor, the selection or the bytes there.
void MainWindow::updatePosition()
{
    const HexView *view = m_document ? m_document->hexView() : nullptr;
    m_statusBar->showView(view);
    if (view)
        m_bitwiseBar->setSource(view->selection(), view->cursorOffset());
    if (m_conversionTable->isVisibleTo(this))
        m_conversionTable->showBytes(view ? view->buffer() : nullptr, view ? view->cursorOffset() : 0);
}

void MainWindow::updateRecentFiles()
{
    const QStringList files = m_history.files();
    for (int i = 0; i < m_recentActions.size(); ++i) {
        QAction *action = m_recentActions[i];
        action->setVisible(i < files.size());
        if (i >= files.size())
            continue;
        QString name = QFileInfo(files[i]).fileName();
        name.replace(QLatin1Char('&'), QLatin1String("&&"));
        action->setText(QStringLiteral("&%1. %2").arg(i + 1).arg(name));
        action->setStatusTip(files[i]);
        action->setData(files[i]);
    }
}

void MainWindow::applyBufferPreferences(ByteBuffer *buffer) const
{
    buffer->setMaxUndoActions(m_preferences.isTrue(pref("Undo.Limited"))
                                  ? m_preferences.toInt(pref("Undo.Actions"), 100) : -1);
    const QString keep = m_preferences.value(pref("Undo.KeepAfterSave"));
    buffer->setKeepUndo(keep == QLatin1String("Always")  ? KeepUndo::Always
                        : keep == QLatin1String("Never") ? KeepUndo::Never
                                                         : KeepUndo::IfFitsInMemory);
    buffer->setTempDir(m_preferences.value(pref("ByteBuffer.TempDir")));
}

void MainWindow::applyPreference(const QString &key)
{
    const bool on = m_preferences.isTrue(key);
    if (key == pref("View.Toolbar.Show")) {
        m_toolBar->setVisible(on);
    } else if (key == pref("View.Statusbar.Show")) {
        m_statusBar->setVisible(on);
    } else if (key == pref("View.Statusbar.Offset")) {
        m_statusBar->offsetLabel()->setVisible(on);
    } else if (key == pref("View.Statusbar.Selection")) {
        m_statusBar->selectionLabel()->setVisible(on);
    } else if (key == pref("View.Statusbar.Overwrite")) {
        m_statusBar->modeLabel()->setVisible(on);
    } else if (key == pref("Tools.ConversionTable.Show")) {
        m_conversionTable->setVisible(on);
        updatePosition();
    } else if (key == pref("Tools.ConversionTable.LEDecoding")) {
        m_conversionTable->littleEndianCheck()->setChecked(on);
    } else if (key == pref("Tools.ConversionTable.UnsignedAsHex")) {
        m_conversionTable->unsignedAsHexCheck()->setChecked(on);
    } else {
        const QList<DocumentView *> all = documents();
        for (DocumentView *document : all) {
            applyBufferPreferences(document->buffer());
            document->hexView()->setHighlightMatches(m_preferences.isTrue(pref("Highlight.PatternMatch")));
        }
    }
}

//
// Files
//

DocumentView *MainWindow::addDocument(std::unique_ptr<ByteBuffer> newBuffer)
{
    auto *document = new DocumentView(std::move(newBuffer), m_tabs);
    ByteBuffer *buffer = document->buffer();
    HexView *view = document->hexView();
    applyBufferPreferences(buffer);
    view->setHighlightMatches(m_preferences.isTrue(pref("Highlight.PatternMatch")));
    view->setOverwriting(m_preferences.value(pref("Default.EditMode")) == QLatin1String("Overwrite"));

    if (m_preferences.isTrue(pref("Default.Layout.UseCurrent")) && m_document) {
        view->setHexLayout(m_document->hexView()->hexLayout());
    } else {
        const QString path = HexLayout::findFile(m_preferences.value(pref("Default.Layout.File")));
        try {
            view->setHexLayout(HexLayout::load(path));
        } catch (const Error &e) {
            showError(this, tr("Error loading layout '%1'. Loading default layout instead.").arg(path), e.message());
        }
    }

    connect(buffer, &ByteBuffer::changed, this, [=] {
        updateTitles();
        if (document == m_document) {
            updateActions();
            updatePosition();
        }
    });
    connect(buffer, &ByteBuffer::availabilityChanged, this, [=] {
        updateTitles();
        updateActions();
    });
    for (const auto signal : {&HexView::cursorMoved, &HexView::selectionChanged, &HexView::overwritingChanged}) {
        connect(view, signal, this, [=] {
            if (document == m_document) {
                updateActions();
                updatePosition();
            }
        });
    }
    connect(view, &HexView::menuRequested, this, &MainWindow::showContextMenu);
    connect(view, &HexView::failed, this,
            [this](const QString &title, const QString &message) { showError(this, title, message); });

    m_tabs->setCurrentIndex(m_tabs->addTab(document, document->name()));
    updateTitles();
    return document;
}

void MainWindow::removeDocument(DocumentView *document)
{
    disconnect(document->buffer(), nullptr, this, nullptr);
    disconnect(document->hexView(), nullptr, this, nullptr);
    m_tabs->removeTab(m_tabs->indexOf(document));
    document->deleteLater();
}

void MainWindow::newFile()
{
    addDocument(std::make_unique<ByteBuffer>());
}

void MainWindow::open()
{
    const QString dir = m_document && m_document->buffer()->hasFile()
        ? QFileInfo(m_document->buffer()->fileName()).absolutePath() : QString();
    openFiles(QFileDialog::getOpenFileNames(this, tr("Open File(s)"), dir));
}

std::unique_ptr<ByteBuffer> MainWindow::openBuffer(const QString &path, QString *error)
{
    try {
        return std::make_unique<ByteBuffer>(path);
    } catch (const Error &e) {
        *error = e.message();
        return nullptr;
    }
}

void MainWindow::openFiles(const QStringList &paths)
{
    if (m_blocked)
        return;
    QStringList problems;
    for (const QString &path : paths) {
        // Editing the same file twice at once would only cause trouble.
        DocumentView *present = nullptr;
        const QString canonical = QFileInfo(path).canonicalFilePath();
        const QList<DocumentView *> all = documents();
        for (DocumentView *document : all)
            if (!canonical.isEmpty() && document->buffer()->hasFile()
                && QFileInfo(document->buffer()->fileName()).canonicalFilePath() == canonical)
                present = document;
        if (present) {
            m_tabs->setCurrentWidget(present);
            continue;
        }

        QString error;
        std::unique_ptr<ByteBuffer> buffer = openBuffer(path, &error);
        if (!buffer) {
            problems.append(tr("Error opening file '%1': %2").arg(path, error));
            continue;
        }
        const QString name = buffer->fileName();
        DocumentView *previous = m_document && m_document->isPristine() ? m_document : nullptr;
        addDocument(std::move(buffer));
        if (previous) {
            m_tabs->tabBar()->moveTab(m_tabs->count() - 1, m_tabs->indexOf(previous));
            removeDocument(previous);
        }
        m_history.add(name);
        m_statusBar->showInfo(tr("Loaded file '%1'").arg(name));
    }
    if (!problems.isEmpty())
        showError(this, problems.size() == 1 ? tr("The file could not be opened.")
                                             : tr("Some files could not be opened."),
                  problems.join(QLatin1Char('\n')));
    focusDocument();
}

void MainWindow::save()
{
    if (m_document)
        saveDocument(m_document, false, Wait::No);
}

void MainWindow::saveAs()
{
    if (m_document)
        saveDocument(m_document, true, Wait::No);
}

/// Start saving a document. Returns false if that wasn't possible or, when
/// asked to wait, if saving has not been successful.
bool MainWindow::saveDocument(DocumentView *document, bool chooseName, Wait wait)
{
    ByteBuffer *buffer = document->buffer();
    QString path;
    if (chooseName || !buffer->hasFile()) {
        path = QFileDialog::getSaveFileName(this, tr("Save File As"), buffer->hasFile() ? buffer->fileName() : QString());
        if (path.isEmpty())
            return false;
    }

    const QString oldName = buffer->fileName();
    SaveOperation *operation = buffer->save(path);
    if (!operation) {
        m_statusBar->showInfo(tr("The file '%1' has NOT been saved").arg(oldName));
        return false;
    }
    runOnBuffer(operation, buffer);
    connect(operation, &AsyncOperation::finished, this, [=] { saveFinished(operation); });
    m_statusBar->showInfo(path.isEmpty() ? tr("Saving file '%1'...").arg(oldName)
                                         : tr("Saving file '%1' as '%2'...").arg(oldName, path));
    if (wait == Wait::No)
        return true;

    m_blocked = true;
    updateActions();
    const auto result = operation->waitForFinished();
    m_blocked = false;
    updateActions();
    return result == AsyncOperation::Result::Finished;
}

void MainWindow::saveFinished(SaveOperation *operation)
{
    const QString path = operation->targetPath();
    if (operation->result() == AsyncOperation::Result::Finished) {
        m_statusBar->showInfo(tr("The file '%1' has been saved").arg(path));
        m_history.add(QFileInfo(path).absoluteFilePath());
        return;
    }
    m_statusBar->showInfo(tr("The file '%1' has NOT been saved").arg(path));
    if (operation->result() == AsyncOperation::Result::Failed)
        showError(this, tr("Error saving file '%1'").arg(path), operation->errorString());
}

void MainWindow::revert()
{
    if (!m_document)
        return;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Bless"),
                    tr("Revert file '%1' to its last saved state?").arg(m_document->buffer()->fileName()),
                    QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(tr("If you revert, all changes made since the last save will be lost."));
    QPushButton *revert = box.addButton(tr("Revert"), QMessageBox::AcceptRole);
    box.exec();
    if (box.clickedButton() == revert && m_document)
        m_document->reload();
}

void MainWindow::exportBytes()
{
    if (!m_exportDialog) {
        m_exportDialog = new ExportDialog([this] { return m_document; }, this);
        connect(m_exportDialog, &ExportDialog::exported, this,
                [this](const QString &path) { m_statusBar->showInfo(tr("Exported data to '%1'").arg(path)); });
    }
    m_exportDialog->show();
    m_exportDialog->raise();
    m_exportDialog->activateWindow();
}

void MainWindow::closeCurrent()
{
    if (m_document)
        closeDocument(m_document);
}

void MainWindow::closeDocument(DocumentView *document)
{
    if (m_blocked)
        return;
    if (document->buffer()->isBusy()) {
        m_statusBar->showInfo(tr("'%1' is still in use. Wait until the operation finishes or cancel it.")
                                  .arg(document->name()));
        return;
    }
    if (confirmClosing(document))
        removeDocument(document);
}

/// Offer to save a document that has changed. Returns false if it should not be closed.
bool MainWindow::confirmClosing(DocumentView *document)
{
    if (!document->buffer()->hasChanged())
        return true;
    m_tabs->setCurrentWidget(document);

    QMessageBox box(QMessageBox::Warning, QStringLiteral("Bless"),
                    tr("Save changes to file '%1' before closing?").arg(document->buffer()->fileName()),
                    QMessageBox::Save | QMessageBox::Cancel, this);
    box.setTextFormat(Qt::PlainText);
    box.setInformativeText(tr("If you don't save, all changes made since the last save will be lost."));
    QPushButton *discard = box.addButton(tr("Close without Saving"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Save);
    box.setEscapeButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == discard)
        return true;
    return box.clickedButton() == box.button(QMessageBox::Save) && saveDocument(document, false, Wait::Yes);
}

bool MainWindow::confirmQuitting()
{
    QList<DocumentView *> changed;
    const QList<DocumentView *> all = documents();
    for (DocumentView *document : all)
        if (document->buffer()->hasChanged())
            changed.append(document);
    if (changed.isEmpty())
        return true;
    if (changed.size() == 1)
        return confirmClosing(changed.first());

    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Bless"));
    auto *label = new QLabel(tr("<b>%1 files have unsaved changes. Save changes before closing?</b><p>"
                                "If you don't save, all changes made since the last save will be lost.</p>"
                                "<p>Select the files you want to save:</p>").arg(changed.size()), &dialog);
    label->setWordWrap(true);
    auto *list = new QListWidget(&dialog);
    for (DocumentView *document : changed) {
        auto *item = new QListWidgetItem(document->buffer()->fileName(), list);
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        item->setCheckState(Qt::Checked);
    }
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    QPushButton *discard = buttons->addButton(tr("Close without Saving"), QDialogButtonBox::DestructiveRole);
    auto *box = new QVBoxLayout(&dialog);
    box->addWidget(label);
    box->addWidget(list);
    box->addWidget(buttons);
    bool save = true;
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(discard, &QPushButton::clicked, &dialog, [&] {
        save = false;
        dialog.accept();
    });
    if (dialog.exec() != QDialog::Accepted)
        return false;

    bool allSaved = true;
    for (int i = 0; save && i < changed.size(); ++i) {
        if (list->item(i)->checkState() == Qt::Checked) {
            m_tabs->setCurrentWidget(changed[i]);
            allSaved &= saveDocument(changed[i], false, Wait::Yes);
        }
    }
    return allSaved;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    event->ignore();
    if (m_blocked)
        return;
    if (m_operations > 0 || (m_exportDialog && m_exportDialog->isRunning())) {
        showInformation(this, tr("Some operations have not finished yet."),
                        tr("Wait until they finish or cancel them before you quit."));
        return;
    }
    if (!confirmQuitting())
        return;
    saveSession();
    m_history.save();
    event->accept();
}

bool MainWindow::loadSession()
{
    Session session;
    if (!session.load(Config::userPath(QStringLiteral("last.session"))))
        return false;
    if (m_preferences.isTrue(pref("Session.RememberWindowGeometry"))
        && session.windowWidth > 0 && session.windowHeight > 0)
        resize(session.windowWidth, session.windowHeight);

    QStringList problems;
    DocumentView *active = nullptr;
    for (const Session::File &file : session.files) {
        QString error;
        std::unique_ptr<ByteBuffer> buffer = openBuffer(file.path, &error);
        if (!buffer) {
            problems.append(tr("Error opening file '%1': %2").arg(file.path, error));
            continue;
        }
        DocumentView *document = addDocument(std::move(buffer));
        HexView *view = document->hexView();
        const QString layout = HexLayout::findFile(file.layout);
        if (!file.layout.isEmpty() && layout != view->hexLayout().path) {
            try {
                view->setHexLayout(HexLayout::load(layout));
            } catch (const Error &e) {
                problems.append(tr("Error loading layout '%1' for file '%2': %3").arg(layout, file.path, e.message()));
            }
        }
        if (m_preferences.isTrue(pref("Session.RememberCursorPosition"))) {
            view->setFocusedArea(file.focusedArea);
            view->setCursor(file.cursorOffset, file.cursorDigit);
            view->setTopOffset(file.offset < document->buffer()->size() ? file.offset : 0);
        }
        if (file.path == session.activeFile)
            active = document;
    }
    if (active)
        m_tabs->setCurrentWidget(active);
    if (!problems.isEmpty())
        showError(this, tr("Some parts of the previous session could not be loaded."),
                  problems.join(QLatin1Char('\n')));
    return m_tabs->count() > 0;
}

void MainWindow::saveSession() const
{
    Session session;
    session.windowWidth = width();
    session.windowHeight = height();
    const QList<DocumentView *> all = documents();
    for (const DocumentView *document : all) {
        const HexView *view = document->hexView();
        if (!document->buffer()->hasFile())
            continue;
        session.files.push_back({document->buffer()->fileName(), view->topOffset(), view->cursorOffset(),
                                 view->cursorDigit(), view->hexLayout().path, qMax(0, view->focusedArea())});
        if (document == m_document)
            session.activeFile = document->buffer()->fileName();
    }
    session.save(Config::userPath(QStringLiteral("last.session")));
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    QStringList paths;
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl &url : urls)
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    event->acceptProposedAction();
    openFiles(paths);
}

//
// Editing
//

/// Apply an edit command to the bytes or, if the user is typing in some text
/// field, to its text.
template<typename LineFunction>
void MainWindow::edit(void (HexView::*viewFunction)(), LineFunction lineFunction)
{
    if (auto *line = qobject_cast<QLineEdit *>(focusWidget()))
        (line->*lineFunction)();
    else if (m_document)
        (m_document->hexView()->*viewFunction)();
}

void MainWindow::undo() { edit(&HexView::undo, &QLineEdit::undo); }
void MainWindow::redo() { edit(&HexView::redo, &QLineEdit::redo); }
void MainWindow::cut() { edit(&HexView::cut, &QLineEdit::cut); }
void MainWindow::copy() { edit(&HexView::copy, &QLineEdit::copy); }
void MainWindow::paste() { edit(&HexView::paste, &QLineEdit::paste); }
void MainWindow::remove() { edit(&HexView::deleteForward, &QLineEdit::del); }
void MainWindow::selectAll() { edit(&HexView::selectAll, &QLineEdit::selectAll); }

void MainWindow::copyOffset()
{
    if (!m_document)
        return;
    int base = m_preferences.toInt(pref("CopyOffset.NumberBase"), 10);
    if (base != 2 && base != 8 && base != 16)
        base = 10;
    const auto number = [=](qint64 n) { return NumberFormat::toString(n, base, true, true, 1); };
    const Range selection = m_document->hexView()->selection();
    QApplication::clipboard()->setText(
        selection.isEmpty() ? number(m_document->hexView()->cursorOffset())
                            : number(selection.start) + QLatin1Char(',') + number(selection.end));
}

void MainWindow::toggleOverwriting()
{
    if (m_document)
        m_document->hexView()->setOverwriting(!m_document->hexView()->isOverwriting());
}

void MainWindow::showContextMenu(const QPoint &position)
{
    QMenu menu(this);
    menu.addActions({m_cutAction, m_copyAction, m_pasteAction, m_deleteAction});
    menu.addSeparator();
    menu.addActions({m_copyOffsetAction, m_performBitwiseAction});
    menu.exec(position);
}

void MainWindow::openPreferences()
{
    PreferencesDialog(&m_preferences, this).exec();
}

void MainWindow::openLayouts()
{
    if (!m_document)
        return;
    LayoutDialog dialog(m_document->hexView()->hexLayout().path, this);
    if (dialog.exec() == QDialog::Accepted && m_document)
        m_document->hexView()->setHexLayout(dialog.selectedLayout());
}

//
// Bars
//

/// Show one bar at a time.
void MainWindow::openBar(Bar *bar)
{
    for (Bar *other : {static_cast<Bar *>(m_findBar), static_cast<Bar *>(m_gotoBar),
                       static_cast<Bar *>(m_rangeBar), static_cast<Bar *>(m_bitwiseBar)})
        if (other != bar)
            other->hide();
}

void MainWindow::closeBar(Bar *bar)
{
    bar->hide();
    focusDocument();
}

void MainWindow::openGotoOffset()
{
    openBar(m_gotoBar);
    m_gotoBar->open();
}

void MainWindow::gotoOffset(const QString &text)
{
    if (!m_document)
        return;
    try {
        const qint64 offset = NumberFormat::parse(text);
        if (offset > m_document->buffer()->size()) {
            showError(this, tr("Invalid Offset"), tr("The offset you specified is outside the file's limits."));
            return;
        }
        m_document->hexView()->setCursor(offset);
        m_document->hexView()->showOffset(offset);
        m_gotoBar->edit()->rememberText();
    } catch (const FormatError &e) {
        showError(this, tr("Error in Offset Format"), e.message());
    }
}

void MainWindow::openSelectRange()
{
    if (!m_document)
        return;
    openBar(m_rangeBar);
    m_rangeBar->open(m_document->hexView()->selection(), m_document->hexView()->cursorOffset());
}

void MainWindow::selectRange()
{
    if (!m_document)
        return;
    QString errorTitle;
    try {
        const auto range = SelectRangeBar::parse(m_rangeBar->fromEdit()->text(), m_rangeBar->toEdit()->text(), &errorTitle);
        const Range valid = Range::ofLength(0, m_document->buffer()->size());
        if (!valid.contains(range.first) || !valid.contains(range.second)) {
            showError(this, tr("Invalid Range"), tr("The range you specified is outside the file's limits."));
            return;
        }
        m_document->hexView()->setSelection(Range(range.first, range.second));
        m_document->hexView()->showOffset(range.second);
        m_rangeBar->fromEdit()->rememberText();
        m_rangeBar->toEdit()->rememberText();
    } catch (const FormatError &e) {
        showError(this, errorTitle, e.message());
    }
}

//
// Searching
//

void MainWindow::runOnBuffer(AsyncOperation *operation, ByteBuffer *buffer)
{
    ++m_operations;
    buffer->setBusy(true);
    m_progressBox->addWidget(new ProgressRow(operation, this));
    connect(operation, &AsyncOperation::finished, buffer, [=] { buffer->setBusy(false); });
    connect(operation, &AsyncOperation::finished, this, [this] { --m_operations; });
}

void MainWindow::openFind() { openFindReplace(false); }
void MainWindow::openReplace() { openFindReplace(true); }

void MainWindow::openFindReplace(bool replace)
{
    if (!m_document)
        return;
    // Search for what is selected, unless it is very long.
    const Range selection = m_document->hexView()->selection();
    if (!selection.isEmpty() && selection.size() <= 1024)
        m_findBar->searchPattern()->setBytes(m_document->buffer()->read(selection.start, selection.size()),
                                             m_document->hexView()->focusedBase());
    openBar(m_findBar);
    m_findBar->open(replace);
}

/// Read the patterns from the bar. Returns false if there is something wrong with them.
bool MainWindow::getPatterns(QByteArray *pattern, QByteArray *replacement)
{
    try {
        *pattern = m_findBar->searchPattern()->bytes();
    } catch (const FormatError &e) {
        showError(this, tr("Invalid Search Pattern"), e.message());
        return false;
    }
    if (pattern->isEmpty()) {
        openBar(m_findBar);
        m_findBar->open(replacement != nullptr);
        return false;
    }
    m_findBar->searchPattern()->edit()->rememberText();
    if (!replacement)
        return true;
    try {
        *replacement = m_findBar->replacement()->bytes();
    } catch (const FormatError &e) {
        showError(this, tr("Invalid Replace Pattern"), e.message());
        return false;
    }
    m_findBar->replacement()->edit()->rememberText();
    return true;
}

void MainWindow::find(FindOperation::Direction direction)
{
    QByteArray pattern;
    if (!m_document || m_document->buffer()->isBusy() || !getPatterns(&pattern))
        return;
    HexView *view = m_document->hexView();
    const Range selection = view->selection();
    qint64 position = view->cursorOffset();
    if (!selection.isEmpty())
        position = direction == FindOperation::Next ? selection.start + 1 : selection.end;

    auto *operation = new FindOperation(view->buffer(), pattern, direction, position);
    runOnBuffer(operation, view->buffer());
    connect(operation, &AsyncOperation::finished, view, [=] {
        const Range match = operation->match();
        if (!match.isEmpty()) {
            view->setSelection(match);
            view->showOffset(match.end);
            view->showOffset(match.start);
        } else if (operation->result() == AsyncOperation::Result::Finished) {
            showInformation(this, tr("The pattern you requested was not found."),
                            direction == FindOperation::Next ? tr("End of file reached.")
                                                             : tr("Beginning of file reached."));
        } else if (operation->result() == AsyncOperation::Result::Failed) {
            showError(this, tr("Error while searching"), operation->errorString());
        }
    });
    operation->start();
}

/// Replace the selection if it is a match, and go to the next one.
void MainWindow::replace()
{
    QByteArray pattern, replacement;
    if (!m_document || m_document->buffer()->isBusy() || !getPatterns(&pattern, &replacement))
        return;
    HexView *view = m_document->hexView();
    const Range selection = view->selection();
    if (selection.size() == pattern.size()
        && view->buffer()->read(selection.start, selection.size()) == pattern) {
        if (!view->buffer()->isResizable() && pattern.size() != replacement.size()) {
            showError(this, tr("The size of this file cannot change."),
                      tr("The replacement must have the same length as the search pattern."));
            return;
        }
        view->replaceSelection(replacement);
    }
    findNext();
}

void MainWindow::replaceAll()
{
    QByteArray pattern, replacement;
    if (!m_document || m_document->buffer()->isBusy() || !getPatterns(&pattern, &replacement))
        return;
    HexView *view = m_document->hexView();
    ByteBuffer *buffer = view->buffer();
    if (!buffer->isResizable() && pattern.size() != replacement.size()) {
        showError(this, tr("The size of this file cannot change."),
                  tr("The replacement must have the same length as the search pattern."));
        return;
    }

    auto *operation = new FindAllOperation(buffer, pattern, Range::ofLength(0, buffer->size()));
    runOnBuffer(operation, buffer);
    connect(operation, &AsyncOperation::finished, view, [=] {
        if (operation->result() == AsyncOperation::Result::Failed)
            showError(this, tr("Error while searching"), operation->errorString());
        if (operation->result() != AsyncOperation::Result::Finished)
            return;
        const std::vector<qint64> matches = operation->takeMatches();
        if (matches.empty()) {
            showInformation(this, tr("The pattern you requested was not found."), tr("End of file reached."));
            return;
        }
        const qint64 count = qint64(matches.size());
        const qint64 end = matches.back() + (count - 1) * (replacement.size() - pattern.size()) + replacement.size();
        if (buffer->replaceAll(matches, pattern, replacement)) {
            buffer->setLastEditCursor({matches.front(), 0, end, 0});
            view->setCursor(end);
            view->showOffset(end);
            m_statusBar->showInfo(count == 1 ? tr("Replaced 1 occurrence")
                                             : tr("Replaced %1 occurrences").arg(count));
        }
    });
    operation->start();
}

//
// Bitwise operations
//

void MainWindow::openBitwise()
{
    openBar(m_bitwiseBar);
    m_bitwiseBar->open();
}

void MainWindow::performBitwise()
{
    if (!m_document || m_document->buffer()->isBusy() || !m_bitwiseBar->isReady())
        return;
    const auto type = BitwiseOperation::Type(m_bitwiseBar->operation());
    QByteArray operand;
    if (type != BitwiseOperation::Not) {
        try {
            operand = m_bitwiseBar->operand()->bytes();
        } catch (const FormatError &e) {
            showError(this, tr("Error in Operand"), e.message());
            return;
        }
        m_bitwiseBar->operand()->edit()->rememberText();
    }

    // Without a selection, the bytes at the cursor that the operand covers.
    HexView *view = m_document->hexView();
    ByteBuffer *buffer = view->buffer();
    Range range = view->selection();
    if (range.isEmpty())
        range = Range::ofLength(view->cursorOffset(), qMax<qint64>(1, operand.size()))
                    .intersected(Range::ofLength(0, buffer->size()));
    if (range.isEmpty())
        return;

    auto *operation = new BitwiseOperation(buffer, range, type, operand);
    runOnBuffer(operation, buffer);
    connect(operation, &AsyncOperation::finished, view, [=] {
        if (operation->result() == AsyncOperation::Result::Finished)
            operation->apply(buffer);
        else if (operation->result() == AsyncOperation::Result::Failed)
            showError(this, tr("Error performing the operation"), operation->errorString());
    });
    operation->start();
}

//
// Help
//

void MainWindow::openHelp()
{
    auto *dialog = findChild<QDialog *>(QStringLiteral("help"));
    if (!dialog) {
        dialog = new QDialog(this);
        dialog->setObjectName(QStringLiteral("help"));
        dialog->setWindowTitle(tr("Bless Help"));
        auto *browser = new QTextBrowser(dialog);
        browser->setOpenExternalLinks(true);
        browser->setSource(QUrl(QStringLiteral("qrc:/help.html")));
        auto *box = new QVBoxLayout(dialog);
        box->setContentsMargins(0, 0, 0, 0);
        box->addWidget(browser);
        dialog->resize(720, 640);
    }
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

void MainWindow::openAbout()
{
    QMessageBox box(this);
    box.setWindowTitle(tr("About Bless"));
    box.setIconPixmap(QPixmap(QStringLiteral(":/images/about.png")));
    box.setTextFormat(Qt::RichText);
    box.setText(tr("<h2>Bless %1</h2>"
                   "<p>A hex editor. This is a port of the original, which uses Gtk#, to C++ and Qt %2.</p>"
                   "<p>Copyright 2004 - 2020 Alexandros Frantzis and contributors<br>"
                   "Artwork by Michael Iatrou</p>"
                   "<p>Bless is free software: you can redistribute it and/or modify it under the terms of "
                   "the GNU General Public License, version 2 or later. It comes with no warranty.</p>"
                   "<p><a href=\"https://github.com/afrantzis/bless\">github.com/afrantzis/bless</a></p>")
                    .arg(QCoreApplication::applicationVersion(), QLatin1String(qVersion())));
    box.exec();
}
