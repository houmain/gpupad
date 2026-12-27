#include "EditorScriptObject.h"
#include "AppScriptObject.h"
#include "Singletons.h"
#include "SynchronizeLogic.h"
#include "editors/EditorManager.h"
#include "editors/qml/QmlView.h"
#include "scripting/ScriptEngine.h"

EditorScriptObject::EditorScriptObject(AppScriptObject *appScriptObject,
    const QString &fileName)
    : QObject(appScriptObject)
    , mAppScriptObject(appScriptObject)
    , mFileName(fileName)
    , mTitle(FileDialog::getFileTitle(fileName))
{
}

EditorScriptObject::~EditorScriptObject()
{
    if (mAppScriptObject)
        mAppScriptObject->deregisterEditorScriptObject(this);
}

void EditorScriptObject::resetAppScriptObject()
{
    mAppScriptObject = nullptr;
}

void EditorScriptObject::update()
{
    Q_ASSERT(onMainThread());

    auto &editorManager = Singletons::editorManager();
    switch (editorManager.getEditorType(mFileName)) {
    case EditorType::None:
    case EditorType::Text:    mEditorType = "Text"; break;
    case EditorType::Shader:  mEditorType = "Shader"; break;
    case EditorType::Script:  mEditorType = "Script"; break;
    case EditorType::Binary:  mEditorType = "Binary"; break;
    case EditorType::Texture: mEditorType = "Texture"; break;
    case EditorType::QmlView: mEditorType = "QmlView"; break;
    }

    mViewportSizeWasRead = false;
    const auto viewportSize =
        editorManager.getViewportSize(mFileName);
    if (mViewportSize != viewportSize) {
        mViewportSize = viewportSize;
        Q_EMIT viewportResized();
    }
}

void EditorScriptObject::dispatchToMainThread(
    const std::function<void()> &function)
{
    if (mAppScriptObject)
        mAppScriptObject->dispatchToMainThread(function);
}

void EditorScriptObject::setTitle(QString title)
{
    dispatchToMainThread([&]() {
        if (auto editor = Singletons::editorManager().getQmlView(mFileName)) {
            mTitle = title.remove("&").replace("...", "");
            editor->setWindowTitle(mTitle);
        }
    });
}

QJSValue EditorScriptObject::viewportSize() const
{
    if (!mAppScriptObject)
        return {};
    mViewportSizeWasRead = true;
    return mAppScriptObject->engine().makeVector(
        std::array{ mViewportSize.width(), mViewportSize.height() });
}

bool EditorScriptObject::save()
{
    if (!mAppScriptObject
        || !mAppScriptObject->verifyPathAccess(mFileName))
        return false;
    auto result = false;
    dispatchToMainThread([&]() {
        Singletons::synchronizeLogic().finishEvaluation();
        result = Singletons::editorManager().saveEditor(mFileName, false);
    });
    return result;
}

bool EditorScriptObject::exportTo(QString fileName)
{
    if (!mAppScriptObject
        || !mAppScriptObject->verifyPathAccess(mFileName))
        return false;
    fileName = mAppScriptObject->getAbsolutePath(fileName);
    if (!mAppScriptObject->verifyPathAccess(fileName))
        return false;
    auto result = false;
    dispatchToMainThread([&]() {
        Singletons::synchronizeLogic().finishEvaluation();
        result =
            Singletons::editorManager().exportEditorTo(mFileName, fileName);
    });
    return result;
}

bool EditorScriptObject::reload()
{
    if (!mAppScriptObject
        || !mAppScriptObject->verifyPathAccess(mFileName))
        return false;
    auto result = false;
    dispatchToMainThread([&]() {
        result = Singletons::editorManager().reloadEditor(mFileName);
    });
    return result;
}

bool EditorScriptObject::close()
{
    auto result = false;
    dispatchToMainThread([&]() {
        result = Singletons::editorManager().closeEditor(mFileName, false);
    });
    return result;
}
