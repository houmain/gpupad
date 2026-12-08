#pragma once

#include "DockWindow.h"
#include "EditActions.h"
#include "FileDialog.h"
#include "session/Item.h"
#include <QStack>

class IEditor;
class SourceEditor;
class BinaryEditor;
class TextureEditor;
class FindReplaceBar;
class TextureInfoBar;
class TextureEditorToolBar;
class BinaryEditorToolBar;
class SourceEditorToolBar;
class QmlView;
using ScriptEnginePtr = std::shared_ptr<class ScriptEngine>;

enum class EditorType {
    None,
    Text,
    Script,
    Shader,
    Texture,
    Binary,
    QmlView,
};

class EditorManager final : public DockWindow
{
    Q_OBJECT
public:
    explicit EditorManager(QWidget *parent = nullptr);
    ~EditorManager() override;
    QWidget *createEditorPropertiesPanel(QAction *toggleAction);
    void createEditorToolBars(QToolBar *mainToolBar);
    void setEditorToolBarPalette(const QPalette &palette);

    SourceEditor *openNewSourceEditor(const QString &fileName,
        SourceType sourceType = SourceType::PlainText);
    BinaryEditor *openNewBinaryEditor(const QString &fileName);
    TextureEditor *openNewTextureEditor(const QString &fileName);
    IEditor *openEditor(const FileItem &item);
    IEditor *openEditor(const QString &fileName, bool asBinaryFile = false);
    SourceEditor *openSourceEditor(const QString &fileName,
        bool loadOrCreate = false, int line = -1, int column = -1);
    BinaryEditor *openBinaryEditor(const QString &fileName,
        bool loadOrCreate = false);
    TextureEditor *openTextureEditor(const QString &fileName,
        bool loadOrCreate = false);
    QmlView *openQmlView(const QString &fileName,
        const ScriptEnginePtr &enginePtr = {});
    void setEditorToReplace(const QString &fileName);
    void setAutoRaise(bool raise) { mAutoRaise = raise; }
    void setAutoFocus(bool focus) { mAutoFocus = focus; }

    EditorType getEditorType(const QString &fileName);
    IEditor *getEditor(const QString &fileName);
    SourceEditor *getSourceEditor(const QString &fileName);
    BinaryEditor *getBinaryEditor(const QString &fileName);
    TextureEditor *getTextureEditor(const QString &fileName);
    QmlView *getQmlView(const QString &fileName);
    QStringList getSourceFileNames() const;
    QStringList getBinaryFileNames() const;
    QStringList getImageFileNames() const;

    bool hasEditor() const { return !mDocks.empty(); }
    bool canNavigateBackward() const;
    bool canNavigateForward() const;
    void navigateBackward();
    void navigateForward();
    bool focusNextEditor(bool wrap);
    bool focusPreviousEditor(bool wrap);
    void updateCurrentEditor();
    bool hasCurrentEditor() const { return (mCurrentDock != nullptr); }
    QString currentEditorFileName();
    void forEachEditor(const std::function<void(IEditor &)> &function) const;
    void recreateRenderWidgets();
    QList<QMetaObject::Connection> connectEditActions(
        const EditActions &actions);
    void renameEditors(const QString &prevFileName, const QString &fileName);
    void resetQmlViewsDependingOn(const QString &fileName);
    bool saveEditor();
    bool saveEditor(const QString &fileName, bool promptFileName = true);
    bool exportEditorTo(const QString &fileName, const QString &targetFileName);
    bool saveEditorAs();
    bool saveAllEditors();
    bool reloadEditor();
    bool reloadEditor(const QString &fileName);
    bool closeEditor();
    bool closeEditor(const QString &fileName, bool promptSave = true);
    bool promptSaveAllEditors();
    bool closeAllEditors(
        bool promptSave = true, bool keepMarkedOpen = false);
    QString getEditorObjectName(const IEditor *editor) const;
    void setEditorObjectName(IEditor *editor, const QString &name);
    void pasteInNewEditor();
    bool canPasteInNewEditor() const;
    QSize getViewportSize(const QString &fileName);

Q_SIGNALS:
    void editorRenamed(const QString &prevFileName, const QString &fileName);
    void currentEditorChanged(QString fileName);
    void canNavigateBackwardChanged(bool canNavigate);
    void canNavigateForwardChanged(bool canNavigate);
    void canPasteInNewEditorChanged(bool canPaste);
    void viewportSizeChanged(const QString &fileName);

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    int getFocusedEditorIndex() const;
    bool focusEditorByIndex(int index, bool wrap);
    IEditor *currentEditor();
    IEditor *getEditor(const QDockWidget *dock);
    QDockWidget *findEditorDock(const IEditor *editor) const;
    void closeUntitledUntouchedSourceEditor();
    void addSourceEditor(SourceEditor *editor);
    void addBinaryEditor(BinaryEditor *editor);
    void addTextureEditor(TextureEditor *editor);
    void setDockWindowTitle(QDockWidget *dock, const QString &fileName);
    void handleEditorFilenameChanged(QDockWidget *dock);
    bool saveDock(QDockWidget *dock);
    bool promptSaveDock(QDockWidget *dock);
    void closeDockEditor(QDockWidget *dock);
    void closeDock(QDockWidget *dock);
    void syncDockClosing();
    void autoRaise(QWidget *editor);
    void updateEditorToolBarVisibility();
    void updateEditorPropertiesVisibility();
    QDockWidget *getDockToReplace();
    QDockWidget *findDockToAddTab(int tabifyGroup);
    QDockWidget *createDock(QWidget *widget, IEditor *editor);
    void clearNavigationStack();
    void addNavigationPosition(const QString &position, bool update);
    bool restoreNavigationPosition(int index);

    QList<SourceEditor *> mSourceEditors;
    QList<BinaryEditor *> mBinaryEditors;
    QList<TextureEditor *> mTextureEditors;
    QList<QmlView *> mQmlViews;
    std::map<QDockWidget *, IEditor *> mDocks;
    std::map<int, QDockWidget *> mLastFocusedTabifyGroupDock;
    QDockWidget *mCurrentDock{};
    FindReplaceBar *mFindReplaceBar{};
    TextureInfoBar *mTextureInfoBar{};
    TextureEditorToolBar *mTextureEditorToolBar{};
    BinaryEditorToolBar *mBinaryEditorToolBar{};
    SourceEditorToolBar *mSourceEditorToolBar{};
    bool mAutoRaise{ true };
    bool mAutoFocus{ true };
    QStack<QPair<QObject *, QString>> mNavigationStack;
    int mNavigationStackPosition{};
    QString mEditorToReplace;
};

void updateDockCurrentProperty(QDockWidget *dock, bool current);
