#include "MainWindow.h"
#include "AboutDialog.h"
#include "AutoOrientationSplitter.h"
#include "FileBrowserWindow.h"
#include "MessageWindow.h"
#include "OutputWindow.h"
#include "Settings.h"
#include "Singletons.h"
#include "SynchronizeLogic.h"
#include "Theme.h"
#include "WindowTitle.h"
#include "InputState.h"
#include "FileCache.h"
#include "media/MediaManager.h"
#include "render/RenderWidget.h"
#include "editors/EditorManager.h"
#include "editors/IEditor.h"
#include "editors/qml/QmlView.h"
#include "getEventPosition.h"
#include "scripting/CustomActions.h"
#include "scripting/ScriptTimeout.h"
#include "session/SessionEditor.h"
#include "session/SessionModel.h"
#include "session/properties/PropertiesEditor.h"
#include "ui_MainWindow.h"
#include <QActionGroup>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDockWidget>
#include <QMimeData>
#include <QToolButton>
#include <QLabel>

// increase when restoring old session states does not work properly
const auto MainWindowStateVersion = 1;
const auto EditorManagerStateVersion = 1;

void setFileDialogDirectory(const QString &fileName)
{
    if (!FileDialog::isEmptyOrUntitled(fileName))
        Singletons::fileDialog().setDirectory(QFileInfo(fileName).dir());
}

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , mUi(new Ui::MainWindow)
    , mMessageWindow(std::make_unique<MessageWindow>())
    , mSingletons(new Singletons(this))
    , mOutputWindow(std::make_unique<OutputWindow>())
    , mFileBrowserWindow(std::make_unique<FileBrowserWindow>())
    , mEditorManager(Singletons::editorManager())
    , mSessionEditor(std::make_unique<SessionEditor>())
    , mPropertiesEditor(std::make_unique<PropertiesEditor>())
{
    mUi->setupUi(this);
    setFont(qApp->font());
    setAcceptDrops(true);

    auto icon = QIcon(":images/16x16/icon.png");
    icon.addFile(":images/32x32/icon.png");
    icon.addFile(":images/64x64/icon.png");
    setWindowIcon(icon);

    mUi->toolBarMain->toggleViewAction()->setVisible(false);
    mUi->toolBarEditor->toggleViewAction()->setVisible(false);

    setDockOptions(QMainWindow::AllowNestedDocks);
    takeCentralWidget();

    setDefaultContentsMargins();
    auto content = new QWidget(this);
    mEditorManager.setParent(content);
    auto layout = new QVBoxLayout(content);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(&mEditorManager);
    layout->addWidget(
        mEditorManager.createEditorPropertiesPanel(mUi->actionFindReplace));

    mFullScreenBar = new QToolBar(this);
    mFullScreenTitle = new QLabel(this);
    auto fullScreenCloseButton = new QToolButton(this);
    fullScreenCloseButton->setDefaultAction(mUi->actionFullScreenClose);
    fullScreenCloseButton->setMaximumSize(16, 16);
    mFullScreenBar->setVisible(false);
    mFullScreenBar->addWidget(mFullScreenTitle);
    mFullScreenBar->addWidget(fullScreenCloseButton);
    mFullScreenBar->setStyleSheet("* { margin:0 }");
    mUi->menubar->setCornerWidget(mFullScreenBar);

    mEditorManager.createEditorToolBars(mUi->toolBarEditor);

    auto menuHamburger = new QMenu(this);
    for (auto action : mUi->menuFile->actions())
        menuHamburger->addAction(action);
    menuHamburger->insertSeparator(mUi->actionQuit);
    menuHamburger->insertMenu(mUi->actionQuit, mUi->menuEdit);
    menuHamburger->insertMenu(mUi->actionQuit, mUi->menuSession);
    menuHamburger->insertMenu(mUi->actionQuit, mUi->menuView);
    menuHamburger->insertMenu(mUi->actionQuit, mUi->menuHelp);
    menuHamburger->insertSeparator(mUi->actionQuit);

    mMenuButton = new QToolButton(this);
    mMenuButton->setVisible(false);
    mMenuButton->setMenu(menuHamburger);
    mMenuButton->setStyleSheet("*::menu-indicator { image: none; }");
    mMenuButton->setArrowType(Qt::NoArrow);
    mMenuButton->setText("Menu");
    mMenuButton->setToolTip("Menu");
    mMenuButton->setIcon(QIcon::fromTheme("hamburger-menu"));
    mMenuButton->setPopupMode(QToolButton::InstantPopup);

    auto dock = new QDockWidget(this);
    dock->setWidget(content);
    dock->setObjectName("Editors");
    dock->setFeatures(QDockWidget::NoDockWidgetFeatures);
    dock->setTitleBarWidget(new QWidget(this));
    dock->toggleViewAction()->setVisible(false);
    dock->setMinimumSize(150, 150);
    addDockWidget(Qt::RightDockWidgetArea, dock);
    auto editorsDock = dock;

    mSessionSplitter = new AutoOrientationSplitter(this);
    mSessionSplitter->addWidget(mSessionEditor.get());
    mSessionSplitter->addWidget(mPropertiesEditor.get());
    mSessionEditor->setMinimumSize(100, 100);
    mPropertiesEditor->setMinimumSize(100, 100);

    dock = new QDockWidget(tr("Session"), this);
    dock->setObjectName("Session");
    dock->setTitleBarWidget(new WindowTitle(dock));
    dock->setWidget(mSessionSplitter);
    dock->setVisible(false);
    dock->setMinimumSize(200, 150);
    dock->setSizePolicy({ QSizePolicy::Fixed, QSizePolicy::Fixed });
    auto action = dock->toggleViewAction();
    action->setObjectName("toggle" + dock->objectName());
    action->setText(tr("Show &") + action->text());
    action->setIcon(QIcon::fromTheme("format-indent-more"));
    mUi->menuView->addAction(action);
    mUi->toolBarMain->insertAction(mUi->actionEvalReset, action);
    addDockWidget(Qt::LeftDockWidgetArea, dock);
    mSessionEditor->addItemActions(mUi->menuSession);
    mSessionDock = dock;

    dock = new QDockWidget(tr("File-Browser"), this);
    dock->setObjectName("FileBrowser");
    dock->setTitleBarWidget(mFileBrowserWindow->titleBar());
    dock->setWidget(mFileBrowserWindow.get());
    dock->setVisible(false);
    dock->setMinimumSize(150, 150);
    dock->setSizePolicy({ QSizePolicy::Fixed, QSizePolicy::Fixed });
    action = dock->toggleViewAction();
    action->setObjectName("toggle" + dock->objectName());
    action->setText(tr("Show &") + action->text());
    action->setIcon(QIcon::fromTheme("folder"));
    mUi->menuView->addAction(action);
    mUi->toolBarMain->insertAction(mUi->actionEvalReset, action);
    splitDockWidget(mSessionDock, dock, Qt::Vertical);

    dock = new QDockWidget(tr("Messages"), this);
    dock->setObjectName("Messages");
    dock->setTitleBarWidget(mMessageWindow->titleBar());
    dock->setWidget(mMessageWindow.get());
    dock->setVisible(false);
    dock->setMinimumSize(150, 150);
    dock->setSizePolicy({ QSizePolicy::Fixed, QSizePolicy::Fixed });
    action = dock->toggleViewAction();
    action->setObjectName("toggle" + dock->objectName());
    action->setText(tr("Show &") + action->text());
    action->setIcon(QIcon::fromTheme("help-faq"));
    mUi->menuView->addAction(action);
    mUi->toolBarMain->insertAction(mUi->actionEvalReset, action);
    addDockWidget(Qt::RightDockWidgetArea, dock);

    dock = new QDockWidget(tr("Output"), this);
    dock->setObjectName("Output");
    dock->setTitleBarWidget(mOutputWindow->titleBar());
    dock->setWidget(mOutputWindow.get());
    dock->setVisible(false);
    dock->setMinimumSize(150, 150);
    dock->setSizePolicy({ QSizePolicy::Fixed, QSizePolicy::Fixed });
    action = dock->toggleViewAction();
    action->setObjectName("toggle" + dock->objectName());
    action->setText(tr("Show &") + action->text());
    action->setIcon(QIcon::fromTheme("utilities-terminal"));
    mUi->menuView->addAction(action);
    mUi->toolBarMain->insertAction(mUi->actionEvalReset, action);
    splitDockWidget(editorsDock, dock, Qt::Horizontal);
    auto outputDock = dock;

    mUi->toolBarMain->insertSeparator(mUi->actionEvalReset);

    mUi->actionQuit->setShortcuts(QKeySequence::Quit);
    mUi->actionNew->setShortcuts(QKeySequence::New);
    mUi->actionOpen->setShortcuts(QKeySequence::Open);
    mUi->actionSave->setShortcuts(QKeySequence::Save);
    mUi->actionSaveAs->setShortcuts(QKeySequence::SaveAs);
    mUi->actionSaveAll->setShortcut(QKeySequence("Ctrl+Shift+S"));
    mUi->actionClose->setShortcuts(QKeySequence::Close);
    mUi->actionUndo->setShortcuts(QKeySequence::Undo);
    mUi->actionRedo->setShortcuts(QKeySequence::Redo);
    mUi->actionCut->setShortcuts(QKeySequence::Cut);
    mUi->actionCopy->setShortcuts(QKeySequence::Copy);
    mUi->actionPaste->setShortcuts(QKeySequence::Paste);
    mUi->actionDelete->setShortcuts(QKeySequence::Delete);
    mUi->actionSelectAll->setShortcuts(QKeySequence::SelectAll);
    mUi->actionOnlineHelp->setShortcuts(QKeySequence::HelpContents);
    mUi->actionFindReplace->setShortcuts(
        { QKeySequence::Find, QKeySequence::Replace });

    addAction(mUi->actionFocusNextEditor);
    addAction(mUi->actionFocusPreviousEditor);

    auto windowFileName = new QAction(this);
    mEditActions = EditActions{ windowFileName, mUi->actionUndo,
        mUi->actionRedo, mUi->actionCut, mUi->actionCopy, mUi->actionPaste,
        mUi->actionDelete, mUi->actionSelectAll, mUi->actionRename,
        mUi->actionFindReplace };

    connect(mUi->actionNew, &QAction::triggered, this, &MainWindow::newFile);
    connect(mUi->actionOpen, &QAction::triggered, this,
        static_cast<void (MainWindow::*)()>(&MainWindow::openFile));
    connect(mUi->actionReload, &QAction::triggered, this,
        &MainWindow::reloadFile);
    connect(mUi->actionSave, &QAction::triggered, this, &MainWindow::saveFile);
    connect(mUi->actionSaveAs, &QAction::triggered, this,
        &MainWindow::saveFileAs);
    connect(mUi->actionSaveAll, &QAction::triggered, this,
        &MainWindow::saveAllFiles);
    connect(mUi->actionClose, &QAction::triggered, this,
        &MainWindow::closeFile);
    connect(mUi->actionCloseAll, &QAction::triggered, this,
        &MainWindow::closeAllFiles);
    connect(mUi->actionQuit, &QAction::triggered, this, &MainWindow::close);
    connect(mUi->actionFullScreenClose, &QAction::triggered, this,
        &MainWindow::close);
    connect(mUi->actionOpenContainingFolder, &QAction::triggered, this,
        &MainWindow::openContainingFolder);
    connect(mUi->actionOnlineHelp, &QAction::triggered, this,
        &MainWindow::openOnlineHelp);
    connect(mUi->menuWindowThemes, &QMenu::aboutToShow, this,
        &MainWindow::populateThemesMenu);
    connect(mUi->menuEditorThemes, &QMenu::aboutToShow, this,
        &MainWindow::populateThemesMenu);
    connect(mUi->menuSampleSessions, &QMenu::aboutToShow, this,
        &MainWindow::populateSampleSessions);
    connect(mUi->menuRecentFiles, &QMenu::aboutToShow, this,
        &MainWindow::updateRecentFileActions);
    connect(mUi->actionAbout, &QAction::triggered, this,
        &MainWindow::openAbout);
    connect(windowFileName, &QAction::changed, this,
        &MainWindow::updateFileActions);
    connect(mUi->actionFocusNextEditor, &QAction::triggered, this,
        &MainWindow::focusNextEditor);
    connect(mUi->actionFocusPreviousEditor, &QAction::triggered, this,
        &MainWindow::focusPreviousEditor);
    connect(mUi->actionNavigateBackward, &QAction::triggered, &mEditorManager,
        &EditorManager::navigateBackward);
    connect(mUi->actionNavigateForward, &QAction::triggered, &mEditorManager,
        &EditorManager::navigateForward);
    connect(&mEditorManager, &EditorManager::canNavigateBackwardChanged,
        mUi->actionNavigateBackward, &QAction::setEnabled);
    connect(&mEditorManager, &EditorManager::canNavigateForwardChanged,
        mUi->actionNavigateForward, &QAction::setEnabled);
    connect(&mEditorManager, &EditorManager::canPasteInNewEditorChanged,
        mUi->actionPasteInNewEditor, &QAction::setEnabled);
    connect(mUi->actionPasteInNewEditor, &QAction::triggered, &mEditorManager,
        &EditorManager::pasteInNewEditor);
    connect(qApp, &QApplication::focusChanged, this,
        &MainWindow::updateCurrentEditor);
    connect(mUi->actionFullScreen, &QAction::triggered, this,
        &MainWindow::setFullScreen);
    connect(mSessionEditor->selectionModel(),
        &QItemSelectionModel::currentChanged, mPropertiesEditor.get(),
        &PropertiesEditor::setCurrentModelIndex);
    connect(mSessionEditor.get(), &SessionEditor::itemAdded, this,
        &MainWindow::openSessionDock);
    connect(mSessionEditor.get(), &SessionEditor::itemActivated,
        mPropertiesEditor.get(), &PropertiesEditor::openItemEditor);
    connect(mUi->menuSession, &QMenu::aboutToShow, mSessionEditor.get(),
        &SessionEditor::updateItemActions);
    connect(&mEditorManager, &DockWindow::openNewDock, this,
        &MainWindow::newFile);
    connect(mFileBrowserWindow.get(), &FileBrowserWindow::fileActivated,
        [this](const QString &fileName) { openFile(fileName); });
    connect(mFileBrowserWindow.get(), &FileBrowserWindow::previewFileChanged,
        this, &MainWindow::replacePreviewFileEditor);

    auto &synchronizeLogic = Singletons::synchronizeLogic();
    connect(&synchronizeLogic, &SynchronizeLogic::waitingForSync, this,
        &MainWindow::waitForSync);
    connect(&synchronizeLogic, &SynchronizeLogic::sessionFileNameChanged,
        this, &MainWindow::handleSessionFileNameChanged);
    connect(&synchronizeLogic, &SynchronizeLogic::sessionLoaded, this,
        &MainWindow::handleSessionLoaded);
    connect(mOutputWindow.get(), &OutputWindow::typeSelectionChanged,
        &synchronizeLogic, &SynchronizeLogic::setProcessSourceType);
    connect(outputDock, &QDockWidget::visibilityChanged, [this](bool visible) {
        Singletons::synchronizeLogic().setProcessSourceType(
            visible ? mOutputWindow->selectedType() : "");
    });
    connect(mMessageWindow.get(), &MessageWindow::messageActivated, this,
        &MainWindow::handleMessageActivated);
    connect(mMessageWindow.get(), &MessageWindow::messagesAdded, this,
        &MainWindow::openMessageDock);
    connect(&synchronizeLogic, &SynchronizeLogic::outputChanged,
        [this](const QVariant &value) {
            mOutputWindow->setText(value.toString());
        });

    auto &settings = Singletons::settings();
    connect(mUi->actionSelectFont, &QAction::triggered, &settings,
        &Settings::selectFont);
    connect(mUi->actionShowWhiteSpace, &QAction::toggled, &settings,
        &Settings::setShowWhiteSpace);
    connect(mUi->actionHideMenuBar, &QAction::toggled, &settings,
        &Settings::setHideMenuBar);
    connect(mUi->actionLineWrapping, &QAction::toggled, &settings,
        &Settings::setLineWrap);
    connect(mUi->actionIndentWithSpaces, &QAction::toggled, &settings,
        &Settings::setIndentWithSpaces);
    connect(&settings, &Settings::windowThemeChanging, this,
        &MainWindow::handleThemeChanging);
    connect(&settings, &Settings::hideMenuBarChanged, this,
        &MainWindow::handleHideMenuBarChanged);

    connect(mUi->actionEvalReset, &QAction::triggered, this,
        &MainWindow::updateEvaluationMode);
    connect(mUi->actionEvalManual, &QAction::triggered, this,
        &MainWindow::updateEvaluationMode);
    connect(mUi->actionEvalAuto, &QAction::toggled, this,
        &MainWindow::updateEvaluationMode);
    connect(mUi->actionEvalSteady, &QAction::toggled, this,
        &MainWindow::updateEvaluationMode);
    connect(&synchronizeLogic, &SynchronizeLogic::evaluationModeChanged, this,
        &MainWindow::setEvaluationMode);

    connect(mUi->menuCustomActions, &QMenu::aboutToShow, this,
        &MainWindow::updateCustomActionsMenu);
    connect(mUi->actionCustomActions, &QAction::triggered, [this]() {
        if (auto *tb = qobject_cast<QToolButton *>(
                mUi->toolBarMain->widgetForAction(mUi->actionCustomActions))) {
            tb->setDown(true);
            tb->showMenu();
        }
    });

    for (auto dock : findChildren<QDockWidget *>()) {
        if (dock != editorsDock)
            dock->setFeatures(QDockWidget::DockWidgetMovable
                | QDockWidget::DockWidgetClosable);
        connect(dock, &QDockWidget::topLevelChanged, [dock](bool topLevel) {
            if (topLevel)
                dock->hide();
            else
                dock->show();
        });
    }

    auto *customActionsButton = static_cast<QToolButton *>(
        mUi->toolBarMain->widgetForAction(mUi->actionCustomActions));
    customActionsButton->setMenu(mUi->menuCustomActions);
    customActionsButton->setPopupMode(QToolButton::InstantPopup);

#if defined(NDEBUG)
    setScriptEngineTimeout(std::chrono::seconds(1));
#endif
    qApp->installEventFilter(this);

    mUi->actionPasteInNewEditor->setEnabled(
        mEditorManager.canPasteInNewEditor());

    auto syncIntervalActionGroup = new QActionGroup(this);
    connect(syncIntervalActionGroup, &QActionGroup::triggered, [](QAction *a) {
        Singletons::settings().setSyncInterval(a->data().toInt());
    });
    auto i = 0;
    for (const auto &text : {
             tr("Free Run"),
             tr("Every V-Sync"),
             tr("Every 2nd V-Sync"),
             tr("Every 3rd V-Sync"),
             tr("Every 4th V-Sync"),
         }) {
        auto action = mUi->menuSyncInterval->addAction(text);
        action->setData(i);
        action->setCheckable(true);
        action->setChecked(i == settings.syncInterval());
        action->setActionGroup(syncIntervalActionGroup);
        if (i == 0)
            mUi->menuSyncInterval->addSeparator();
        ++i;
    }

    auto indentActionGroup = new QActionGroup(this);
    connect(indentActionGroup, &QActionGroup::triggered, [](QAction *a) {
        Singletons::settings().setTabSize(a->data().toInt());
    });
    for (auto i = 2; i <= 8; i++) {
        auto action = mUi->menuTabSize->addAction(tr("%1 Spaces").arg(i));
        action->setData(i);
        action->setCheckable(true);
        action->setChecked(i == settings.tabSize());
        action->setActionGroup(indentActionGroup);
    }

    for (auto i = 0; i < 9; ++i) {
        auto action = mUi->menuRecentFiles->addAction("");
        connect(action, &QAction::triggered, this, &MainWindow::openRecentFile);
        mRecentSessionActions += action;
    }

    mUi->menuRecentFiles->addSeparator();

    for (auto i = 0; i < 26; ++i) {
        auto action = mUi->menuRecentFiles->addAction("");
        connect(action, &QAction::triggered, this, &MainWindow::openRecentFile);
        mRecentFileActions += action;
    }

    newFile();
    readSettings();
}

MainWindow::~MainWindow()
{
    disconnect(qApp, &QApplication::focusChanged, this,
        &MainWindow::updateCurrentEditor);

    mSingletons.reset();
    delete mUi;
}

void MainWindow::writeSettings()
{
    auto &settings = Singletons::settings();
    if (!isMaximized() && !isFullScreen())
        settings.setValue("geometry", saveGeometry());
    if (!isFullScreen())
        settings.setValue("maximized", isMaximized());
    settings.setValue("fullScreen", isFullScreen());
    settings.setValue("state", saveState(MainWindowStateVersion));
    settings.setValue("sessionSplitter", mSessionSplitter->saveState());

    auto &fileDialog = Singletons::fileDialog();
    settings.setValue("lastDirectory", fileDialog.directory().absolutePath());

    settings.setValue("recentFiles", mRecentFiles);

    auto hiddenIcons = QStringList();
    for (auto action : mUi->toolBarMain->actions())
        if (!action->isVisible() && !action->objectName().isEmpty())
            hiddenIcons += action->objectName();
    settings.setValue("hiddenIcons", hiddenIcons);
}

void MainWindow::readSettings()
{
    auto &settings = Singletons::settings();
    settings.applyTheme();

    if (settings.hideMenuBar())
        handleHideMenuBarChanged(true);

    if (!restoreGeometry(settings.value("geometry").toByteArray()))
        setGeometry(100, 100, 800, 600);

    if (settings.value("fullScreen").toBool()) {
        setFullScreen(true);
    } else if (settings.value("maximized").toBool()) {
        showMaximized();
    } else {
        show();
    }

    restoreState(settings.value("state").toByteArray(), MainWindowStateVersion);
    mSessionSplitter->restoreState(
        settings.value("sessionSplitter").toByteArray());

    Singletons::fileDialog().setDirectory(
        settings.value("lastDirectory").toString());

    mRecentFiles = settings.value("recentFiles").toStringList();
    mUi->actionIndentWithSpaces->setChecked(settings.indentWithSpaces());
    mUi->actionShowWhiteSpace->setChecked(settings.showWhiteSpace());
    mUi->actionHideMenuBar->setChecked(settings.hideMenuBar());
    mUi->actionLineWrapping->setChecked(settings.lineWrap());
    mUi->actionFullScreen->setChecked(isFullScreen());

    auto prevVisibleAction = std::add_pointer_t<QAction>{};
    const auto hiddenIconNames = settings.value("hiddenIcons").toStringList();
    for (auto action : mUi->toolBarMain->actions()) {
        if (action->isSeparator())
            action->setVisible(prevVisibleAction
                && !prevVisibleAction->isSeparator());

        if (hiddenIconNames.contains(action->objectName())) {
            setToolbarIconVisible(action, false);
        } else {
            prevVisibleAction = action;
        }
    }
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    // drop on editor at position
    if (auto widget = qApp->widgetAt(mapToGlobal(getEventPosition(event)))) {
        widget->setFocus();
        updateCurrentEditor();
    }
    const auto urls = event->mimeData()->urls();
    for (const QUrl &url : std::as_const(urls))
        openFile(toNativeCanonicalFilePath(url.toLocalFile()));

    raise();
    activateWindow();
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
        if (const auto button = static_cast<QMouseEvent *>(event)->button();
            button == Qt::BackButton || button == Qt::ForwardButton) {

            if (event->type() == QEvent::MouseButtonRelease) {
                if (button == Qt::BackButton)
                    mEditorManager.navigateBackward();
                else
                    mEditorManager.navigateForward();
            }
            return true;
        }
        [[fallthrough]];

    case QEvent::KeyPress:
    case QEvent::MouseMove:
    case QEvent::Wheel:     mLastPressWasAlt = false; break;

    default: break;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Alt)
        mLastPressWasAlt = true;

    QMainWindow::keyPressEvent(event);
}

void MainWindow::keyReleaseEvent(QKeyEvent *event)
{
    if (mMenuButton->isVisible())
        if (event->key() == Qt::Key_Alt && mLastPressWasAlt)
            if (!std::exchange(mIgnoreNextAlt, false))
                return mMenuButton->click();

    mLastPressWasAlt = false;

    QMainWindow::keyReleaseEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    updateSyncWidgetGeometry();
}

void MainWindow::updateSyncWidgetGeometry()
{
    if (!mSyncWidget)
        return;

    auto toolBarGeometry = mUi->toolBarMain->geometry();
    if (mUi->toolBarEditor->isVisible())
        toolBarGeometry = toolBarGeometry.united(
            mUi->toolBarEditor->geometry());

    // Prefer the margin just to the right of the toolbar area. When there is
    // no margin (e.g. in full-screen mode), use the rightmost pixels instead.
    const auto x = std::min(width() - mSyncWidget->width(),
        contentsRect().right() + 1);
    const auto y = toolBarGeometry.center().y()
        - mSyncWidget->height() / 2;
    mSyncWidget->move(x, y);
    mSyncWidget->raise();
}

void MainWindow::waitForSync()
{
    const auto syncInterval = Singletons::settings().syncInterval();
    if (!syncInterval)
        return;

    if (!mSyncWidget) {
        mSyncWidget = new RenderWidget(true, this);
        mSyncWidget->setAutoFillBackground(false);
        mSyncWidget->setMinimumSize(2, 2);
        mSyncWidget->setMaximumSize(2, 2);
    }
    updateSyncWidgetGeometry();
    mSyncWidget->setAdapter(Singletons::selectedAdapter());
    mSyncWidget->raise();

    for (auto i = 0; i < syncInterval; ++i)
        mSyncWidget->redraw();
}

void MainWindow::setToolbarIconVisible(QAction *action, bool visible)
{
    if (action->isVisible() == visible)
        return;

    // do not simply set visible of action, since it would also
    // disappear in menu. Therefore replace with an invisble
    // placeholder, which allows to restore the original
    auto menu = mUi->toolBarMain;
    if (!visible) {
        auto placeholder = new QAction(menu);
        placeholder->setObjectName(action->objectName());
        placeholder->setData(QVariant::fromValue(action));
        placeholder->setText(action->text());
        placeholder->setVisible(false);
        menu->insertAction(action, placeholder);
        menu->removeAction(action);
    } else {
        auto placeholder = action;
        action = qvariant_cast<QAction *>(placeholder->data());
        menu->insertAction(placeholder, action);
        menu->removeAction(placeholder);
        placeholder->deleteLater();
    }
}

QMenu *MainWindow::createPopupMenu()
{
    const auto menu = QMainWindow::createPopupMenu();
    const auto toggleVisibleMenu = new QMenu("Show &Toolbar Icons", menu);
    for (auto action : mUi->toolBarMain->actions()) {
        if (action->isSeparator()) {
            toggleVisibleMenu->addSeparator();
            continue;
        }
        if (action->text().isEmpty())
            continue;
        auto toggleVisible = new QAction(action->text(), menu);
        toggleVisible->setCheckable(true);
        toggleVisible->setChecked(action->isVisible());
        connect(toggleVisible, &QAction::toggled, [this, action](bool checked) {
            setToolbarIconVisible(action, checked);
        });
        toggleVisibleMenu->addAction(toggleVisible);
    }

    const auto firstSeparator = [&]() {
        auto separator = std::add_pointer_t<QAction>{};
        const auto actions = menu->actions();
        for (auto it = actions.rbegin(); it != actions.rend(); ++it) {
            auto action = *it;
            if (!action->isVisible())
                continue;
            if (!action->isSeparator())
                break;
            separator = action;
        }
        return separator;
    }();
    menu->insertMenu(firstSeparator, toggleVisibleMenu);
    menu->addSeparator();
    menu->addAction(mUi->actionHideMenuBar);
    menu->addAction(mUi->actionFullScreen);
    return menu;
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (!closeSession()) {
        event->ignore();
        return;
    }
    event->accept();
    writeSettings();
}

void MainWindow::focusNextEditor()
{
    if (!mEditorManager.focusNextEditor(!mSessionDock->isVisible()))
        mSessionEditor->setFocus();
}

void MainWindow::focusPreviousEditor()
{
    if (!mEditorManager.focusPreviousEditor(!mSessionDock->isVisible()))
        mSessionEditor->setFocus();
}

void MainWindow::setDefaultContentsMargins()
{
#if defined(_WIN32)
    setContentsMargins(4, 0, 4, 4);
#else
    setContentsMargins(0, 0, 0, 0);
#endif
}

void MainWindow::setFullScreen(bool fullScreen)
{
    if (fullScreen) {
        setContentsMargins(0, 0, 0, 0);
        showFullScreen();
        mFullScreenBar->show();
        updateFileActions();
    } else {
        setDefaultContentsMargins();
        mFullScreenBar->hide();
        if (mSingletons->settings().value("maximized").toBool()) {
            showMaximized();
        } else {
            showNormal();
        }
    }
}

void MainWindow::updateCurrentEditor()
{
    // do not switch, when there are both
    // session and editors, but none is focused
    auto focusWidget = qApp->focusWidget();
    if (mEditorManager.hasEditor() && !mEditorManager.isAncestorOf(focusWidget)
        && !mSessionSplitter->isAncestorOf(focusWidget))
        return;

    mEditorManager.updateCurrentEditor();
    disconnectEditActions();
    connectEditActions();
    updateDockCurrentProperty(mSessionDock, !mEditorManager.hasCurrentEditor());
    setFileDialogDirectory(mEditorManager.hasCurrentEditor()
            ? mEditorManager.currentEditorFileName()
            : mSessionEditor->fileName());
}

void MainWindow::disconnectEditActions()
{
    for (const auto &connection : std::as_const(mConnectedEditActions))
        disconnect(connection);
    mConnectedEditActions.clear();

    auto actions = { mEditActions.undo, mEditActions.redo, mEditActions.cut,
        mEditActions.copy, mEditActions.paste, mEditActions.delete_,
        mEditActions.selectAll, mEditActions.rename, mEditActions.findReplace };
    for (auto action : actions)
        action->setEnabled(false);
}

void MainWindow::connectEditActions()
{
    mConnectedEditActions = mEditorManager.hasCurrentEditor()
        ? mEditorManager.connectEditActions(mEditActions)
        : mSessionEditor->connectEditActions(mEditActions);
}

void MainWindow::updateFileActions()
{
    const auto fileName = mEditActions.windowFileName->text();
    const auto modified = mEditActions.windowFileName->isEnabled();
    auto title = QString((modified ? "*" : "")
        + FileDialog::getFullWindowTitle(fileName) + " - "
        + qApp->applicationName());
    setWindowTitle(title);

    if (isFullScreen()) {
        title.replace("[*]", "");
        mFullScreenTitle->setText(title + "  ");
        mFullScreenBar->hide();
        mFullScreenBar->show();
    }

    const auto desc =
        QString(" \"%1\"").arg(FileDialog::getFileTitle(fileName));
    mUi->actionSave->setText(tr("&Save%1").arg(desc));
    mUi->actionSaveAs->setText(tr("Save%1 &As...").arg(desc));
    mUi->actionClose->setText(tr("&Close%1").arg(desc));

    const auto hasFile = !FileDialog::isEmptyOrUntitled(fileName);
    mUi->actionReload->setEnabled(hasFile);
    mUi->actionReload->setText(tr("&Reload%1").arg(hasFile ? desc : ""));
    mUi->actionOpenContainingFolder->setEnabled(hasFile);
}

void MainWindow::stopSteadyEvaluation()
{
    if (mUi->actionEvalSteady->isChecked())
        setEvaluationMode(EvaluationMode::Automatic);
}

void MainWindow::setEvaluationMode(EvaluationMode evaluationMode)
{
    if (evaluationMode == EvaluationMode::Automatic) {
        mUi->actionEvalAuto->setChecked(true);
    } else if (evaluationMode == EvaluationMode::Steady) {
        mUi->actionEvalSteady->setChecked(true);
    } else {
        mUi->actionEvalSteady->setChecked(false);
        mUi->actionEvalAuto->setChecked(false);
    }
}

void MainWindow::updateEvaluationMode()
{
    if (QObject::sender() == mUi->actionEvalReset) {
        Singletons::synchronizeLogic().resetEvaluation();
    } else if (QObject::sender() == mUi->actionEvalManual) {
        Singletons::synchronizeLogic().manualEvaluation();
    } else if (QObject::sender() == mUi->actionEvalAuto) {
        if (mUi->actionEvalAuto->isChecked())
            mUi->actionEvalSteady->setChecked(false);
    } else {
        if (mUi->actionEvalSteady->isChecked())
            mUi->actionEvalAuto->setChecked(false);
    }

    Singletons::synchronizeLogic().setEvaluationMode(
        mUi->actionEvalAuto->isChecked()         ? EvaluationMode::Automatic
            : mUi->actionEvalSteady->isChecked() ? EvaluationMode::Steady
                                                 : EvaluationMode::Paused);
}

bool MainWindow::hasEditor() const
{
    return mEditorManager.hasEditor();
}

void MainWindow::newFile()
{
    mEditorManager.openNewSourceEditor(
        FileDialog::generateNextUntitledFileName(tr("Untitled")));
}

void MainWindow::openFile()
{
    auto options = FileDialog::Options{ FileDialog::Multiselect
        | FileDialog::AllExtensionFilters };
    auto &dialog = Singletons::fileDialog();
    if (dialog.exec(options)) {
        const auto fileNames = dialog.fileNames();
        for (const QString &fileName : fileNames)
            openFile(fileName, dialog.asBinaryFile());
    }
}

bool MainWindow::openFile(const QString &fileName_, bool asBinaryFile)
{
    const auto fileName = toNativeCanonicalAbsoluteFilePath(fileName_);
    if (FileDialog::isSessionFileName(fileName)) {
        if (!openSession(fileName))
            return false;
    } else {
        if (!mEditorManager.openEditor(fileName, asBinaryFile))
            return false;
    }
    addToRecentFileList(fileName);
    return true;
}

bool MainWindow::saveFile()
{
    if (!mEditorManager.hasCurrentEditor()) {
        if (!saveSession())
            return false;
        addToRecentFileList(mSessionEditor->fileName());
    } else {
        if (!mEditorManager.saveEditor())
            return false;
        addToRecentFileList(mEditorManager.currentEditorFileName());
    }
    return true;
}

bool MainWindow::saveFileAs()
{
    if (!mEditorManager.hasCurrentEditor()) {
        if (!saveSessionAs())
            return false;
        addToRecentFileList(mSessionEditor->fileName());
    } else {
        if (!mEditorManager.saveEditorAs())
            return false;
        addToRecentFileList(mEditorManager.currentEditorFileName());
    }
    return true;
}

bool MainWindow::saveAllFiles()
{
    if (!mEditorManager.saveAllEditors())
        return false;

    return saveSession();
}

bool MainWindow::reloadFile()
{
    if (mEditorManager.hasCurrentEditor())
        return mEditorManager.reloadEditor();

    return reloadSession();
}

bool MainWindow::closeFile()
{
    if (mEditorManager.hasCurrentEditor())
        return mEditorManager.closeEditor();

    return closeSession();
}

bool MainWindow::closeAllFiles()
{
    if (!mEditorManager.closeAllEditors())
        return false;

    updateCurrentEditor();
    return true;
}

bool MainWindow::openSession(const QString &fileName)
{
    if (!closeSession())
        return false;

    mSessionEditor->setAnimated(false);
    const auto loaded =
        Singletons::synchronizeLogic().loadSession(fileName);
    mSessionEditor->setAnimated(true);
    if (!loaded)
        return false;

    return true;
}

bool MainWindow::saveSession()
{
    if (FileDialog::isUntitled(mSessionEditor->fileName())
        || !mSessionEditor->save())
        return saveSessionAs();

    saveSessionState(mSessionEditor->fileName());
    addToRecentFileList(mSessionEditor->fileName());
    return true;
}

bool MainWindow::saveSessionAs()
{
    auto options = FileDialog::Options{ FileDialog::Saving
        | FileDialog::SessionExtensions };
    const auto prevFileName = mSessionEditor->fileName();
    for (;;) {
        if (!Singletons::fileDialog().exec(options,
                mSessionEditor->fileName())) {
            mSessionEditor->setFileName(prevFileName);
            return false;
        }
        mSessionEditor->setFileName(Singletons::fileDialog().fileName());
        if (mSessionEditor->save())
            break;
    }

    if (!copySessionFiles(QFileInfo(prevFileName).path(),
            QFileInfo(mSessionEditor->fileName()).path()))
        showCopyingSessionFailedMessage(this);

    mSessionEditor->save();
    mSessionEditor->clearUndo();
    Singletons::synchronizeLogic().handleSessionFileNameChanged(
        mSessionEditor->fileName());
    saveSessionState(mSessionEditor->fileName());
    addToRecentFileList(mSessionEditor->fileName());
    return true;
}

bool MainWindow::copySessionFiles(const QString &fromPath,
    const QString &toPath)
{
    const auto startsWithPath = [](const QString &string,
                                    const QString &start) {
        if (start.length() > string.length())
            return false;
        const auto isSlash = [](QChar c) { return (c == '/' || c == '\\'); };
        for (auto i = 0; i < start.length(); ++i)
            if (start[i] != string[i]
                && (!isSlash(string[i]) || !isSlash(start[i])))
                return false;
        return true;
    };

    auto succeeded = true;
    auto &model = Singletons::sessionModel();
    model.forEachFileItem([&](const FileItem &fileItem) {
        const auto prevFileName = fileItem.fileName;
        if (startsWithPath(prevFileName, fromPath)) {
            const auto newFileName = toNativeCanonicalFilePath(
                toPath + prevFileName.mid(fromPath.length()));

            model.setField(&fileItem, SessionModel::FileName, newFileName);

            // rename editor filenames
            Singletons::editorManager().renameEditors(prevFileName,
                newFileName);

            if (!QFileInfo::exists(newFileName)) {
                QDir().mkpath(QFileInfo(newFileName).path());
                succeeded &= QFile(prevFileName).copy(newFileName);
            }
        }
    });
    return succeeded;
}

void MainWindow::saveSessionState(const QString &sessionFileName)
{
    const auto sessionStateFile = QString(sessionFileName + ".state");
    auto settings = QSettings(sessionStateFile, QSettings::IniFormat);

    // add file items by id (may not have a filename)
    auto activeActions = QStringList();
    auto openEditors = QStringList();
    auto filesAdded = QSet<QString>();
    mSingletons->sessionModel().forEachFileItem([&](const FileItem &item) {
        if (auto editor = mEditorManager.getEditor(item.fileName)) {
            openEditors += QString("%1|%2").arg(item.id).arg(
                mEditorManager.getEditorObjectName(editor));
            filesAdded += item.fileName;
        }
    });

    // add other editors by relative filename
    mEditorManager.forEachEditor([&](const IEditor &editor) {
        // obtain filenames of actions to reapply from QmlViews
        if (auto qmlView = mEditorManager.getQmlView(editor.fileName())) {
            const auto actionId = qmlView->actionId();
            if (!actionId.isEmpty() && !activeActions.contains(actionId))
                activeActions += actionId;

        } else if (FileDialog::getFileExtension(editor.fileName()) == "qml") {
            // not saving/restoring Qml source editors for now
            return;
        }

        if (!filesAdded.contains(editor.fileName()))
            openEditors += QString("%1|%2").arg(
                toForwardSlashRelativeFilePath(editor.fileName()),
                mEditorManager.getEditorObjectName(&editor));
    });

    settings.setValue("editorState",
        mEditorManager.saveState(EditorManagerStateVersion));
    settings.setValue("activeActions", activeActions);
    settings.setValue("openEditors", openEditors);
    auto &synchronizeLogic = Singletons::synchronizeLogic();
    settings.setValue("evaluationMode",
        static_cast<int>(synchronizeLogic.evaluationMode()));
}

bool MainWindow::restoreSessionState(const QString &sessionFileName)
{
    const auto sessionStateFile = QString(sessionFileName + ".state");
    const auto sessionDir = QFileInfo(sessionFileName).dir();
    if (!QFileInfo::exists(sessionStateFile))
        return false;

    auto &model = Singletons::sessionModel();
    auto settings = QSettings(sessionStateFile, QSettings::IniFormat);

    const auto activeActions = settings.value("activeActions").toStringList();
    for (const auto &actionId : activeActions)
        Singletons::customActions().applyAction(actionId);

    const auto openEditors = settings.value("openEditors").toStringList();
    mEditorManager.setAutoRaise(false);
    for (const auto &openEditor : openEditors)
        if (const auto sep = openEditor.indexOf('|'); sep > 0) {
            const auto identifier = openEditor.mid(0, sep);
            const auto editorObjectName = openEditor.mid(sep + 1);

            auto isItemId = false;
            if (const auto itemId = identifier.toInt(&isItemId); isItemId) {
                if (auto item = model.findItem(itemId))
                    if (auto editor = mPropertiesEditor->openItemEditor(
                            model.getIndex(item)))
                        mEditorManager.setEditorObjectName(editor,
                            editorObjectName);
            } else {
                const auto fileName = toNativeCanonicalFilePath(
                    sessionDir.absoluteFilePath(identifier));
                if (auto editor = mEditorManager.openEditor(fileName))
                    mEditorManager.setEditorObjectName(editor,
                        editorObjectName);
            }
        }
    mEditorManager.restoreState(settings.value("editorState").toByteArray(),
        EditorManagerStateVersion);
    mEditorManager.setAutoRaise(true);

    setEvaluationMode(
        static_cast<EvaluationMode>(settings.value("evaluationMode").toInt()));
    return true;
}

bool MainWindow::closeSession()
{
    stopSteadyEvaluation();

    if (!mEditorManager.promptSaveAllEditors())
        return false;

    if (mSessionEditor->isModified()) {
        const auto ret = showNotSavedDialog(this, mSessionEditor->fileName());
        if (ret == QMessageBox::Cancel)
            return false;
        if (ret == QMessageBox::Save && !saveSession())
            return false;
    }

    setEvaluationMode(EvaluationMode::Paused);
    Singletons::synchronizeLogic().resetRenderSession();
    Singletons::synchronizeLogic().handleSessionFileNameChanged("");
    Singletons::mediaManager().unloadAll();
    Singletons::fileCache().unloadAll();
    Singletons::inputState().reset();
    mEditorManager.closeAllEditors(false);
    mOutputWindow->setText("");
    updateCurrentEditor();

    return mSessionEditor->clear();
}

bool MainWindow::reloadSession()
{
    return openFile(mSessionEditor->fileName());
}

void MainWindow::handleSessionFileNameChanged(QString fileName)
{
    mSessionEditor->setFileName(fileName);
    if (!FileDialog::isEmptyOrUntitled(fileName))
        addToRecentFileList(fileName);
    updateCurrentEditor();
}

void MainWindow::handleSessionLoaded(QString fileName)
{
    mSessionEditor->selectSession();
    if (!restoreSessionState(fileName)) {
        openSessionDock();
        auto &editors = Singletons::editorManager();
        editors.setAutoRaise(false);
        mSessionEditor->activateFirstTextureItem();
        editors.setAutoRaise(true);
    }
}

void MainWindow::addToRecentFileList(QString fileName)
{
    fileName = QDir::toNativeSeparators(fileName);
    mRecentFiles.removeAll(fileName);
    mRecentFiles.prepend(fileName);
    setFileDialogDirectory(fileName);
}

void MainWindow::updateRecentFileActions()
{
    auto recentFileIndex = 0;
    auto recentSessionIndex = 0;
    QMutableStringListIterator i(mRecentFiles);
    while (i.hasNext()) {
        const auto filename = i.next();
        auto action = std::add_pointer_t<QAction>();
        if (FileDialog::isSessionFileName(filename)) {
            if (recentSessionIndex < mRecentSessionActions.size())
                action = mRecentSessionActions[recentSessionIndex++];
        } else {
            if (recentFileIndex < mRecentFileActions.size())
                action = mRecentFileActions[recentFileIndex++];
        }
        if (action) {
            action->setText(filename);
            action->setData(filename);
            if (!filename.startsWith("\\"))
                action->setEnabled(QFile::exists(filename));
            action->setVisible(true);
        } else {
            i.remove();
        }
    }
    for (auto i = recentSessionIndex; i < mRecentSessionActions.size(); ++i)
        mRecentSessionActions[i]->setVisible(false);
    for (auto i = recentFileIndex; i < mRecentFileActions.size(); ++i)
        mRecentFileActions[i]->setVisible(false);

    auto index = 0;
    for (const auto &actions : { mRecentSessionActions, mRecentFileActions })
        for (const auto action : actions)
            if (action->isVisible()) {
                auto text = action->text();
                if (text.size() > 100)
                    text = text.replace(45, text.size() - 90, "...  ...");
                action->setText(QStringLiteral("  &%1 %2")
                        .arg(QChar(index < 9 ? '1' + index : 'A' + (index - 9)))
                        .arg(text));
                ++index;
            }
}

void MainWindow::openRecentFile()
{
    if (auto action = qobject_cast<QAction *>(sender()))
        openFile(action->data().toString());
}

void MainWindow::updateCustomActionsMenu()
{
    auto &customActions = Singletons::customActions();
    customActions.setSelection(
        mSessionEditor->selectionModel()->selectedIndexes());

    // keep actions referenced
    const auto actionPtrs = customActions.getApplicableActions();
    mUi->menuCustomActions->setProperty("actions",
        QVariant::fromValue(actionPtrs));

    auto actions = QList<QAction *>();
    for (const auto &actionPtr : actionPtrs)
        actions += actionPtr.get();

    if (actions.isEmpty()) {
        const static auto sEmpty = [&]() {
            auto action = new QAction(this);
            action->setText(tr("No custom actions"));
            action->setEnabled(false);
            return action;
        }();
        actions.append(sEmpty);
    }
    mUi->menuCustomActions->clear();
    mUi->menuCustomActions->addActions(actions);
}

void MainWindow::handleMessageActivated(ItemId itemId, QString fileName,
    int line, int column)
{
    if (itemId)
        mSessionEditor->setCurrentItem(itemId);

    if (!fileName.isEmpty()) {
        Singletons::editorManager().openSourceEditor(fileName, false, line,
            column);
    } else if (itemId) {
        openSessionDock();
    }
}

void MainWindow::handleThemeChanging(const Theme &theme)
{
    auto palette = theme.palette();
    qApp->setPalette(palette);

    const auto frameDarker = (theme.isDarkTheme() ? 70 : 120);
    const auto currentFrameDarker = (theme.isDarkTheme() ? 50 : 180);
    const auto color = [&](QPalette::ColorRole role, QPalette::ColorGroup group,
                           int darker = 100) {
        return palette.brush(group, role)
            .color()
            .darker(darker)
            .name(QColor::HexRgb);
    };
    const auto format = QStringLiteral(
        "QLabel:disabled { color: %2 }\n"
        "QComboBox:disabled { color: %2 }\n"
        "QDockWidget { color: %1; background-color: %5 }\n"
        "QDockWidget > QFrame { border:1px solid %3 }\n"
        "QDockWidget[current=true] > QFrame { border:1px solid %4 }\n"
        "QDockWidget > QFrame[no-bottom-border=true] { border-bottom: none }\n"
        "QMenuBar { color: %1; background-color: %5; border:none; margin:0; "
        "padding:0; "
        "padding-top:2px; }\n"
        "QToolButton { margin:2; margin:0px; padding:2px; }\n"
        "QToolBar { spacing:2px; margin:0; padding:2px; padding-left:4px; "
        "background-color: %5; border:none }\n");
    const auto styleSheet =
        format.arg(color(QPalette::WindowText, QPalette::Active),
            color(QPalette::WindowText, QPalette::Disabled),
            color(QPalette::Window, QPalette::Active, frameDarker),
            color(QPalette::Window, QPalette::Active, currentFrameDarker),
            color(QPalette::Base, QPalette::Active));

    setStyleSheet(styleSheet);

    // fix checkbox borders in dark theme
    if (theme.isDarkTheme())
        palette.setColor(QPalette::Window, 0x666666);
    mUi->toolBarMain->setPalette(palette);
    mUi->menuView->setPalette(palette);
    mEditorManager.setEditorToolBarPalette(palette);

    Singletons::sessionModel().setActiveItemColor(
        theme.getColor(ThemeColor::BuiltinConstant));

#if defined(_WIN32)
    // something in qApp->setPalette changes the border color back
    qApp->processEvents();
    auto hwnd = reinterpret_cast<void *>(winId());
    auto dark = theme.isDarkTheme();
    extern void setWindowBorderTheme(void *hwnd, bool dark);
    setWindowBorderTheme(hwnd, dark);
#endif
}

void MainWindow::handleHideMenuBarChanged(bool hide)
{
    mUi->menubar->setVisible(!hide);
    mMenuButton->setVisible(hide);
    if (hide) {
        mUi->toolBarMain->insertWidget(mUi->actionNew, mMenuButton);
        mUi->toolBarMain->insertSeparator(mUi->actionNew);
    } else {
        const auto &actions = mUi->toolBarMain->actions();
        mUi->toolBarMain->removeAction(actions[0]);
        mUi->toolBarMain->removeAction(actions[1]);
    }
}

void MainWindow::openSessionDock()
{
    mSessionDock->setVisible(true);
}

void MainWindow::openMessageDock()
{
    // only open once automatically
    if (QObject::sender() == mMessageWindow.get())
        disconnect(mMessageWindow.get(), &MessageWindow::messagesAdded, this,
            &MainWindow::openMessageDock);

    for (auto p = mMessageWindow->parentWidget(); p; p = p->parentWidget())
        p->setVisible(true);
}

void MainWindow::openContainingFolder()
{
    if (mEditorManager.hasCurrentEditor())
        return showInFileManager(mEditorManager.currentEditorFileName());

    return showInFileManager(mSessionEditor->fileName());
}

void MainWindow::populateThemesMenu()
{
    if (!mUi->menuWindowThemes->actions().empty())
        return;

    const auto *currentWindowTheme = &Singletons::settings().windowTheme();
    const auto *currentEditorTheme = &Singletons::settings().editorTheme();
    auto windowThemeActionGroup = new QActionGroup(this);
    auto editorThemeActionGroup = new QActionGroup(this);

    const auto fileNames = Theme::getThemeFileNames();
    for (const auto &fileName : fileNames) {
        const auto &theme = Theme::getTheme(fileName);
        for (auto menu : { mUi->menuWindowThemes, mUi->menuEditorThemes }) {
            auto action =
                menu->addAction(theme.name(), this, SLOT(setSelectedTheme()));
            action->setData(QVariant::fromValue(&theme));
            action->setCheckable(true);
            action->setChecked(&theme
                == (menu == mUi->menuWindowThemes ? currentWindowTheme
                                                  : currentEditorTheme));
            action->setActionGroup(menu == mUi->menuWindowThemes
                    ? windowThemeActionGroup
                    : editorThemeActionGroup);
            if (fileName.isEmpty()) {
                action->setText("Default");
                menu->addSeparator();
            }
        }
    }
}

void MainWindow::setSelectedTheme()
{
    const auto action = qobject_cast<QAction *>(QObject::sender());
    const auto menu = qobject_cast<QMenu *>(action->parent());
    const auto &theme = *action->data().value<const Theme *>();
    if (menu == mUi->menuWindowThemes)
        Singletons::settings().setWindowTheme(theme);
    else
        Singletons::settings().setEditorTheme(theme);
}

void MainWindow::populateSampleSessions()
{
    if (!mUi->menuSampleSessions->actions().empty())
        return;
    const auto sampleDirs = enumerateApplicationPaths(SamplesDir, QDir::Dirs);
    for (const auto &dirInfo : sampleDirs) {
        const auto addDirs = [this](const auto &addDirs, QMenu &menu,
                                 const QFileInfo &dirInfo) -> void {
            auto dir = QDir(dirInfo.absoluteFilePath());
            dir.setFilter(QDir::Files);
            dir.setNameFilters({ "*.gpjs" });
            const auto sessions = dir.entryInfoList();
            if (!sessions.empty()) {
                const auto &session = sessions.first();
                auto action = menu.addAction("&" + dirInfo.fileName(), this,
                    SLOT(openSampleSession()));
                action->setData(session.absoluteFilePath());
            } else {
                dir.setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
                dir.setNameFilters({});
                auto subMenu =
                    std::make_unique<QMenu>("&" + dirInfo.fileName());
                const auto subDirInfos = dir.entryInfoList();
                for (const auto &subDirInfo : subDirInfos)
                    addDirs(addDirs, *subMenu, subDirInfo);
                if (!subMenu->isEmpty())
                    menu.addMenu(subMenu.release());
            }
        };
        addDirs(addDirs, *mUi->menuSampleSessions, dirInfo);
    }
}

void MainWindow::openSampleSession()
{
    const auto evalSteady = mUi->actionEvalSteady->isChecked();

    if (auto action = qobject_cast<QAction *>(QObject::sender()))
        if (openFile(action->data().toString()))
            setEvaluationMode(evalSteady ? EvaluationMode::Steady
                                         : EvaluationMode::Automatic);
}

void MainWindow::openOnlineHelp()
{
    QDesktopServices::openUrl(QUrl("https://github.com/houmain/gpupad"));
}

void MainWindow::openAbout()
{
    auto about = AboutDialog(this);
    about.setModal(true);
    about.exec();
}

void MainWindow::replacePreviewFileEditor(QString fileName)
{
    auto &editorManager = Singletons::editorManager();
    editorManager.setAutoFocus(false);
    editorManager.setEditorToReplace(mPreviewFileName);
    editorManager.openEditor(fileName);
    mPreviewFileName = fileName;
    editorManager.setAutoFocus(true);
}
