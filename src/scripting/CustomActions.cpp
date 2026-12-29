#include "CustomActions.h"
#include "FileDialog.h"
#include "FileCache.h"
#include "Singletons.h"
#include "ScriptEngine.h"
#include "editors/EditorManager.h"
#include "editors/source/SourceEditor.h"
#include "objects/AppScriptObject.h"
#include <QApplication>
#include <QFile>
#include <QTextStream>

namespace {
    QString actionScript(const QDir &dir)
    {
        const auto path = dir.filePath("script.js");
        return QFileInfo(path).isFile() ? toNativeCanonicalFilePath(path)
                                       : QString();
    }
} // namespace

CustomAction::CustomAction(const QString &filePath) : mFilePath(filePath)
{
    const auto dir = QFileInfo(filePath).dir();
    setObjectName(dir.dirName());
    setText(objectName());
    auto readme = QFile(dir.filePath("readme.md"));
    if (readme.open(QIODevice::ReadOnly | QIODevice::Text)) {
        auto stream = QTextStream(&readme);
        const auto heading = stream.readLine().trimmed();
        if (heading.startsWith("# "))
            setText(heading.mid(2).trimmed());
        while (!stream.atEnd()) {
            const auto line = stream.readLine().trimmed();
            if (!line.startsWith('`') || !line.endsWith('`'))
                break;
            if (line.startsWith("`when:", Qt::CaseInsensitive)) {
                mConditions = line.chopped(1).section(':', 1).split(',');
                break;
            }
        }
    }
}

bool CustomAction::isApplicable(SourceType sourceType) const
{
    for (const auto &condition : mConditions) {
        const auto name = condition.trimmed();
        if (name == "script-editor" && sourceType == SourceType::JavaScript)
            continue;
        if (name == "glsl-fragment-shader"
            && sourceType == SourceType::GLSL_FragmentShader)
            continue;
        return false;
    }
    return true;
}

void CustomAction::openInEditor()
{
    Singletons::editorManager().openEditor(mFilePath);
}

MessageList CustomAction::apply()
{
    mScriptEngine.reset();

    mScriptEngine = ScriptEngine::makeAction(objectName(), mFilePath);

    applyInEngine(*mScriptEngine);

    mScriptEngine->appScriptObject().applyBackgroundUpdates();

    auto messages = mScriptEngine->resetMessages();
    // A QML view owns its engine. Closing the last view must also release
    // action callbacks and any inspector subscription.
    if (mScriptEngine->appScriptObject().hasQmlView())
        mScriptEngine.reset();
    return messages;
}

void CustomAction::applyInEngine(ScriptEngine &scriptEngine) const
{
    auto source = QString();
    if (Singletons::fileCache().getSource(mFilePath, &source))
        scriptEngine.evaluateAction(source, mFilePath);
}

//-------------------------------------------------------------------------

CustomActions::CustomActions(QObject *parent) { }

CustomActions::~CustomActions() = default;

void CustomActions::actionTriggered()
{
    Q_ASSERT(onMainThread());
    auto &action = static_cast<CustomAction &>(
        *qobject_cast<QAction *>(QObject::sender()));

    const auto modifiers = QApplication::queryKeyboardModifiers();
    if (modifiers & Qt::ControlModifier)
        return action.openInEditor();

    mMessages = action.apply();
}

QList<CustomActionPtr> CustomActions::getActions()
{
    Q_ASSERT(onMainThread());
    Singletons::fileCache().synchronizeEditors();

    mMessages.clear();
    mActions.clear();

    for (const auto &dir : getApplicationDirectories(ActionsDir)) {
        for (const auto &id : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (mActions.contains(id))
                continue;
            const auto filePath = actionScript(dir.filePath(id));
            if (filePath.isEmpty())
                continue;
            auto action = std::make_shared<CustomAction>(filePath);
            connect(action.get(), &QAction::triggered, this,
                &CustomActions::actionTriggered);
            mActions.emplace(id, std::move(action));
        }
    }
    auto &editors = Singletons::editorManager();
    const auto fileName = editors.currentEditorFileName();
    const auto editor =
        fileName.isEmpty() ? nullptr : editors.getSourceEditor(fileName);
    const auto sourceType = editor ? editor->sourceType() : SourceType::PlainText;

    auto actions = QList<CustomActionPtr>();
    for (const auto &[id, action] : mActions)
        if (action->isApplicable(sourceType))
            actions += action;
    return actions;
}

bool CustomActions::applyAction(const QString &id)
{
    Q_ASSERT(onMainThread());
    auto action = getActionById(id);
    if (!action)
        return false;

    mMessages += action->apply();
    return true;
}

CustomActionPtr CustomActions::getActionById(const QString &id)
{
    if (id.isEmpty() || id == "." || id == ".." || id.contains('/')
        || id.contains('\\') || id.contains(':'))
        return nullptr;
    for (const auto &dir : getApplicationDirectories(ActionsDir)) {
        const auto path = actionScript(dir.filePath(id));
        if (!path.isEmpty())
            return std::make_shared<CustomAction>(path);
    }
    return nullptr;
}

bool CustomActions::applyActionInEngine(const QString &id,
    ScriptEngine &scriptEngine)
{
    auto action = getActionById(id);
    if (!action)
        return false;
    action->applyInEngine(scriptEngine);
    return true;
}
