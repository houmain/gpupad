
#include "AppScriptObject.h"
#include "KeyboardScriptObject.h"
#include "WebScriptObject.h"
#include "EditorScriptObject.h"
#include "MouseScriptObject.h"
#include "LibraryScriptObject.h"
#include "MediaEncoderScriptObject.h"
#include "SessionRendererScriptObject.h"
#include "../ScriptEngine.h"
#include "../ScriptTimeout.h"
#include "../CustomActions.h"
#include "../../media/Camera.h"
#include "SynchronizeLogic.h"
#include "Singletons.h"
#include "FileCache.h"
#include "Settings.h"
#include "extractZipArchive.h"
#include "editors/EditorManager.h"
#include "editors/qml/QmlView.h"
#include <QApplication>
#include <QCryptographicHash>
#include <QDirIterator>
#include <QFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUuid>
#include <QQmlEngine>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace {
    std::optional<QString> getAssetDirectoryName(const QString &collection)
    {
        if (collection == QStringLiteral("sessions"))
            return SessionsDir;
        if (collection == QStringLiteral("actions"))
            return ActionsDir;
        if (collection == QStringLiteral("libs"))
            return LibrariesDir;
        return std::nullopt;
    }

    bool writeFile(QString fileName, const QByteArray &data,
        QIODevice::OpenMode mode)
    {
        fileName = toNativeCanonicalAbsoluteFilePath(fileName);
        if (FileDialog::isEmptyOrUntitled(fileName))
            return false;

        auto saveFile = QSaveFile(fileName);
        auto appendFile = QFile(fileName);
        const auto append = mode.testFlag(QFile::Append);
        auto &file = (append ? static_cast<QFileDevice &>(appendFile)
                             : static_cast<QFileDevice &>(saveFile));
        if (!file.open(mode) || file.write(data) != data.size())
            return false;

        if (append) {
            if (!appendFile.flush())
                return false;
            appendFile.close();
        } else if (!saveFile.commit()) {
            return false;
        }
        Singletons::fileCache().invalidateFile(fileName);
        return true;
    }

    QString canonicalAccessPath(QString path)
    {
        if (FileDialog::isEmptyOrUntitled(path))
            return { };

        path = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        auto missingComponents = QStringList();
        while (true) {
            const auto fileInfo = QFileInfo(path);
            if (fileInfo.isSymLink() && !fileInfo.exists())
                return { };
            if (fileInfo.exists()) {
                path = fileInfo.canonicalFilePath();
                if (path.isEmpty())
                    return { };
                for (const auto &component : missingComponents)
                    path = QDir(path).filePath(component);
                return QDir::cleanPath(path);
            }

            const auto component = fileInfo.fileName();
            const auto parent = fileInfo.absoluteDir().absolutePath();
            if (component.isEmpty() || parent == path)
                return { };
            missingComponents.prepend(component);
            path = parent;
        }
    }

    bool isWithinDirectory(const QString &path, const QString &directory)
    {
        auto relative = QDir(directory).relativeFilePath(path);
        relative = QDir::fromNativeSeparators(QDir::cleanPath(relative));
        return relative == "."
            || (!QDir::isAbsolutePath(relative) && relative != ".."
                && !relative.startsWith("../"));
    }
} // namespace

AppScriptObject::AppScriptObject(const ScriptEnginePtr &enginePtr,
    const QDir &basePath)
    : QObject(static_cast<QObject *>(enginePtr.get()))
    , mEnginePtr(enginePtr)
    , mJsEngine(&enginePtr->jsEngine())
    , mBasePath(basePath)
    , mMouseScriptObject(new MouseScriptObject(this))
    , mKeyboardScriptObject(new KeyboardScriptObject(this))
    , mWebScriptObject(new WebScriptObject(mJsEngine, this))
{
    Q_ASSERT(mBasePath.isAbsolute());
    for (const auto &directoryName :
        { SessionsDir, ActionsDir, LibrariesDir, QmlDir }) {
        for (const auto &directory : getApplicationDirectories(directoryName)) {
            const auto path = canonicalAccessPath(directory.absolutePath());
            if (path.isEmpty())
                continue;
            const auto root = canonicalAccessPath(QFileInfo(path).path());
            if (!root.isEmpty() && !mApplicationDirectoryPaths.contains(root))
                mApplicationDirectoryPaths.append(root);
        }
    }
    mMouseProperty = mJsEngine->newQObject(mMouseScriptObject);
    mKeyboardProperty = mJsEngine->newQObject(mKeyboardScriptObject);
    mWebProperty = mJsEngine->newQObject(mWebScriptObject);
    mDateProperty = mJsEngine->newArray(4);

    mMainThreadObject = new QObject();
    if (!onMainThread())
        mMainThreadObject->moveToThread(QApplication::instance()->thread());

    dispatchToMainThread([&]() {
        connect(&Singletons::synchronizeLogic(),
            &SynchronizeLogic::evaluationModeChanged, this,
            &AppScriptObject::handleEvaluationModeChanged);

        connect(&Singletons::synchronizeLogic(),
            &SynchronizeLogic::currentEditorChanged, this,
            &AppScriptObject::currentEditorChanged);

        connect(&Singletons::synchronizeLogic(),
            &SynchronizeLogic::sessionFileNameChanged, this,
            &AppScriptObject::sessionFileNameChanged);

        connect(&Singletons::synchronizeLogic(), &SynchronizeLogic::itemAdded,
            this, &AppScriptObject::handleItemAdded);
        connect(&Singletons::synchronizeLogic(),
            &SynchronizeLogic::itemModified, this,
            &AppScriptObject::handleItemModified);
        connect(&Singletons::synchronizeLogic(), &SynchronizeLogic::itemRemoved,
            this, &AppScriptObject::handleItemRemoved);

        connect(&Singletons::settings(), &Settings::windowThemeChanged, this,
            &AppScriptObject::paletteChanged);

        auto &inputState = Singletons::inputState();
        mFrame = inputState.frameIndex();
        mTime = inputState.time();
        connect(&inputState, &InputState::frameIndexChanged, this,
            &AppScriptObject::handleFrameChanged);
        connect(&inputState, &InputState::timeChanged, this,
            &AppScriptObject::handleTimeChanged);
    });
}

AppScriptObject::~AppScriptObject()
{
    for (auto &[editorScriptObject, scriptValue] : mEditorScriptObjects)
        editorScriptObject->resetAppScriptObject();

    mMainThreadObject->deleteLater();
}

ScriptEngine &AppScriptObject::engine()
{
    auto engine = mEnginePtr.lock();
    Q_ASSERT(engine);
    return *engine;
}

QJSEngine &AppScriptObject::jsEngine()
{
    Q_ASSERT(mEnginePtr.lock());
    return *mJsEngine;
}

void AppScriptObject::throwJsError(const QString &error)
{
    jsEngine().throwError(error);
}

bool AppScriptObject::isUntitled(QString fileName)
{
    return FileDialog::isUntitled(fileName);
}

QString AppScriptObject::getFileTitle(QString fileName)
{
    return FileDialog::getFileTitle(fileName);
}

QString AppScriptObject::getAbsolutePath(const QString &fileName) const
{
    if (FileDialog::isEmptyOrUntitled(fileName))
        return fileName;
    return toNativeCanonicalFilePath(mBasePath.filePath(fileName));
}

bool AppScriptObject::isPathAccessible(const QString &path)
{
    const auto canonicalPath = canonicalAccessPath(path);
    if (canonicalPath.isEmpty())
        return false;

    const auto currentSessionFile = sessionFileName();
    const auto sessionDirectory =
        canonicalAccessPath(FileDialog::isEmptyOrUntitled(currentSessionFile)
                ? QDir::currentPath()
                : QFileInfo(currentSessionFile).absolutePath());
    if (!sessionDirectory.isEmpty()
        && isWithinDirectory(canonicalPath, sessionDirectory))
        return true;

    return std::any_of(mApplicationDirectoryPaths.cbegin(),
        mApplicationDirectoryPaths.cend(), [&](const QString &directory) {
            return isWithinDirectory(canonicalPath, directory);
        });
}

bool AppScriptObject::verifyPathAccess(const QString &path)
{
    if (FileDialog::isUntitled(path))
        return true;
    if (isPathAccessible(path))
        return true;
    throwJsError(
        "Path is outside the session and application directories: " + path);
    return false;
}

void AppScriptObject::dispatchToMainThread(
    const std::function<void()> &function)
{
    if (QThread::currentThread() == mMainThreadObject->thread()) {
        function();
        return;
    }
    auto done = std::atomic<bool>{ };
    QMetaObject::invokeMethod(
        mMainThreadObject,
        [&]() {
            function();
            done.store(true);
        },
        Qt::QueuedConnection);

    while (!done.load())
        QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
}

void AppScriptObject::deregisterEditorScriptObject(EditorScriptObject *object)
{
    mEditorScriptObjects.erase(object);
}

void AppScriptObject::update()
{
    Q_ASSERT(onMainThread());

    auto &inputState = Singletons::inputState();
    mMouseScriptObject->update(inputState);
    mKeyboardScriptObject->update(inputState);

    for (auto &[editorScriptObject, scriptValue] : mEditorScriptObjects)
        editorScriptObject->update();
}

bool AppScriptObject::usesMouseState() const
{
    Q_ASSERT(onMainThread());
    return mMouseScriptObject->wasRead();
}

bool AppScriptObject::usesKeyboardState() const
{
    Q_ASSERT(onMainThread());
    return mKeyboardScriptObject->wasRead();
}

bool AppScriptObject::usesViewportSize(const QString &fileName) const
{
    Q_ASSERT(onMainThread());
    for (const auto &[editorScriptObject, scriptValue] : mEditorScriptObjects)
        if (editorScriptObject->fileName() == fileName)
            return editorScriptObject->viewportSizeWasRead();
    return false;
}

QString AppScriptObject::evaluation() const
{
    switch (mEvaluationMode) {
    case EvaluationMode::Paused:    return "Paused";
    case EvaluationMode::Steady:    return "Steady";
    case EvaluationMode::Automatic: return "Automatic";
    }
    return "";
}

void AppScriptObject::setEvaluation(QString mode)
{
    if (mode == "Automatic") {
        mEvaluationMode = EvaluationMode::Automatic;
    } else if (mode == "Steady") {
        mEvaluationMode = EvaluationMode::Steady;
    } else if (mode == "Paused") {
        mEvaluationMode = EvaluationMode::Paused;
    } else {
        return throwJsError("Invalid evaluation mode");
    }
    dispatchToMainThread([&]() {
        Singletons::synchronizeLogic().setEvaluationMode(mEvaluationMode);
    });
}

void AppScriptObject::evaluate(bool reset)
{
    dispatchToMainThread([&]() {
        if (reset)
            Singletons::synchronizeLogic().resetEvaluation();
        else
            Singletons::synchronizeLogic().manualEvaluation();
    });
}

void AppScriptObject::handleEvaluationModeChanged(EvaluationMode evaluationMode)
{
    mEvaluationMode = evaluationMode;
    Q_EMIT evaluationChanged();
}

void AppScriptObject::setFrame(int frame)
{
    dispatchToMainThread(
        [&]() { Singletons::inputState().setFrameIndex(frame); });
}

void AppScriptObject::handleFrameChanged(int frame)
{
    mFrame = frame;
    Q_EMIT frameChanged();
}

void AppScriptObject::setTime(double time)
{
    dispatchToMainThread([&]() { Singletons::inputState().setTime(time); });
}

double AppScriptObject::soundTime()
{
    auto result = mTime;
    dispatchToMainThread([&]() {
        if (const auto time =
                Singletons::synchronizeLogic().soundGenerationTime())
            result = *time;
    });
    return result;
}

void AppScriptObject::handleTimeChanged(double time)
{
    mTimeDelta = time - mTime;
    mTime = time;
    Q_EMIT timeChanged();
    Q_EMIT timeDeltaChanged();
}

QJSValue AppScriptObject::date()
{
    const auto date = QDate::currentDate();
    mDateProperty.setProperty(0, date.year());
    mDateProperty.setProperty(1, date.month());
    mDateProperty.setProperty(2, date.day());
    mDateProperty.setProperty(3,
        QTime::currentTime().msecsSinceStartOfDay() / 1000.0);
    return mDateProperty;
}

QJsonObject AppScriptObject::palette() const
{
    const auto p = qApp->palette();
    auto palette = QJsonObject();
    palette["alternateBase"] = p.color(QPalette::AlternateBase).name();
    palette["base"] = p.color(QPalette::Base).name();
    palette["brightText"] = p.color(QPalette::BrightText).name();
    palette["button"] = p.color(QPalette::Button).name();
    palette["buttonText"] = p.color(QPalette::ButtonText).name();
    palette["dark"] = p.color(QPalette::Dark).name();
    palette["highlight"] = p.color(QPalette::Highlight).name();
    palette["highlightedText"] = p.color(QPalette::HighlightedText).name();
    palette["light"] = p.color(QPalette::Light).name();
    palette["link"] = p.color(QPalette::Link).name();
    palette["linkVisited"] = p.color(QPalette::LinkVisited).name();
    palette["mid"] = p.color(QPalette::Mid).name();
    palette["midlight"] = p.color(QPalette::Midlight).name();
    palette["placeholderText"] = p.color(QPalette::PlaceholderText).name();
    palette["shadow"] = p.color(QPalette::Shadow).name();
    palette["text"] = p.color(QPalette::Text).name();
    palette["toolTipBase"] = p.color(QPalette::ToolTipBase).name();
    palette["toolTipText"] = p.color(QPalette::ToolTipText).name();
    palette["window"] = p.color(QPalette::Window).name();
    palette["windowText"] = p.color(QPalette::WindowText).name();
    return palette;
}

QJsonArray AppScriptObject::messages() const
{
    auto result = QJsonArray();
    const auto messages = MessageList::getMessagesSnapshot();
    for (const auto &message : messages) {
        auto object = QJsonObject{ };
        object["id"] = static_cast<qint64>(message.id);
        object["severity"] = getMessageSeverityText(message);
        object["text"] = getMessageText(message);
        if (!message.fileName.isEmpty())
            object["fileName"] = message.fileName;
        if (message.line)
            object["line"] = message.line;
        if (message.itemId)
            object["itemId"] = message.itemId;
        result.append(object);
    }
    return result;
}

QJSValue AppScriptObject::createSessionRenderer(QVariantMap options)
{
    auto object = new SessionRendererScriptObject(options);
    QQmlEngine::setObjectOwnership(object, QQmlEngine::JavaScriptOwnership);
    return jsEngine().newQObject(object);
}

QJSValue AppScriptObject::createMediaEncoder(QVariantMap options)
{
    auto outputFile = options.value("outputFile").toString().trimmed();
    if (!outputFile.isEmpty()) {
        outputFile = getAbsolutePath(outputFile);
        if (!verifyPathAccess(outputFile))
            return QJSValue::UndefinedValue;
        options["outputFile"] = outputFile;
    }
    auto object = new MediaEncoderScriptObject(options);
    QQmlEngine::setObjectOwnership(object, QQmlEngine::JavaScriptOwnership);
    return jsEngine().newQObject(object);
}

QJsonObject AppScriptObject::mediaEncoderFormats() const
{
    return MediaEncoderScriptObject::formats();
}

QJSValue AppScriptObject::currentEditor()
{
    auto fileName = QString();
    dispatchToMainThread([&]() {
        fileName = Singletons::editorManager().currentEditorFileName();
    });
    if (!fileName.isEmpty() && !verifyPathAccess(fileName))
        return QJSValue::UndefinedValue;
    return getEditorObject(fileName);
}

QJSValue AppScriptObject::tryGetEditorObject(const QString &fileName)
{
    const auto it = std::find_if(mEditorScriptObjects.begin(),
        mEditorScriptObjects.end(),
        [&](const auto &kv) { return kv.first->fileName() == fileName; });
    if (it != mEditorScriptObjects.end())
        return it->second;
    return QJSValue::UndefinedValue;
}

QJSValue AppScriptObject::getEditorObject(const QString &fileName)
{
    if (fileName.isEmpty())
        return QJSValue::UndefinedValue;
    if (auto editor = tryGetEditorObject(fileName); !editor.isUndefined())
        return editor;

    auto editorScriptObject = new EditorScriptObject(this, fileName);
    dispatchToMainThread([&]() { editorScriptObject->update(); });
    return mEditorScriptObjects
        .emplace(editorScriptObject, jsEngine().newQObject(editorScriptObject))
        .first->second;
}

QJSValue AppScriptObject::loadLibrary(QString name)
{
    // search in script's base path and in libs
    auto libDirs = QList<QDir>();
    libDirs += mBasePath;
    libDirs += getApplicationDirectories(LibrariesDir);

    const auto extension = FileDialog::getFileExtension(name);
    auto jsFileName = QString();
    if (extension == "js")
        jsFileName = findJsLibrary(name, libDirs);
    else if (extension.isEmpty())
        jsFileName = findJsLibrary(name + ".js", libDirs);

    const auto cacheKey = jsFileName.isEmpty() ? name : jsFileName;
    if (auto it = mLoadedLibraries.find(cacheKey);
        it != mLoadedLibraries.end()) {
        return *it;
    }

    auto library = QJSValue();
    if (!jsFileName.isEmpty()) {
        library = loadJsLibrary(jsFileName);
    } else if (extension != "js") {
        // search folders also in actions
        const auto actionDirs = getApplicationDirectories(ActionsDir);
        for (const auto &dir : actionDirs)
            libDirs += dir.filePath(name);

        library = loadNativeLibrary(name, libDirs);
    }

    if (library.isUndefined()) {
        throwJsError("Loading library '" + name + "' failed");
        return QJSValue::UndefinedValue;
    }
    if (!library.isObject()) {
        throwJsError("Library '" + name + "' does not export an object");
        return QJSValue::UndefinedValue;
    }

    mLoadedLibraries[cacheKey] = library;
    return library;
}

QString AppScriptObject::findJsLibrary(QString name, const QList<QDir> &libDirs)
{
    for (const auto &dir : std::as_const(libDirs)) {
        auto candidates = QStringList{ name };
        const auto fileInfo = QFileInfo(name);
        if (fileInfo.path() == ".")
            candidates += fileInfo.completeBaseName() + "/" + name;

        for (const auto &candidate : std::as_const(candidates)) {
            if (dir.exists(candidate)) {
                const auto fileName =
                    toNativeCanonicalFilePath(dir.filePath(candidate));
                if (isPathAccessible(fileName))
                    return fileName;
            }
        }
    }
    return { };
}

QJSValue AppScriptObject::loadJsLibrary(const QString &fileName)
{
    if (!verifyPathAccess(fileName))
        return QJSValue::UndefinedValue;
    auto source = QString();
    if (!Singletons::fileCache().getSource(fileName, &source))
        return QJSValue::UndefinedValue;

    const auto wrapperSource =
        QStringLiteral("(function(module, exports, require) {%1\n})")
            .arg(source);
    auto wrapper =
        engine().evaluateScript(wrapperSource, fileName, mCurrentItemId, false);
    if (wrapper.isError()) {
        jsEngine().throwError(wrapper);
        return QJSValue::UndefinedValue;
    }

    auto exports = jsEngine().newObject();
    auto module = jsEngine().newObject();
    module.setProperty("exports", exports);
    auto require = jsEngine().evaluate(
        "(function(name) { throw new Error(\"CommonJS dependency '\" + name "
        "+ \"' is not supported by app.loadLibrary\") })");
    auto result = engine().call(wrapper, { module, exports, require },
        mCurrentItemId, false);
    if (result.isError()) {
        jsEngine().throwError(result);
        return QJSValue::UndefinedValue;
    }
    return module.property("exports");
}

QJSValue AppScriptObject::loadNativeLibrary(QString name, QList<QDir> libDirs)
{
    if (QFileInfo(name).fileName() != name) {
        throwJsError("Native library name must not contain a path");
        return QJSValue::UndefinedValue;
    }
    auto searchPaths = QStringList();
    for (const auto &dir : std::as_const(libDirs))
        if (isPathAccessible(dir.absolutePath()))
            searchPaths += dir.path();

    auto library = std::make_unique<LibraryScriptObject>();
    if (library->load(&jsEngine(), name, searchPaths))
        return jsEngine().newQObject(library.release());

    return QJSValue::UndefinedValue;
}

void AppScriptObject::evaluateScript(QString fileName)
{
    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return;
    auto source = QString();
    if (!Singletons::fileCache().getSource(fileName, &source))
        return throwJsError(
            "Loading file '" + FileDialog::getFileTitle(fileName) + "' failed");

    engine().evaluateScript(source, fileName, mCurrentItemId);
}

QJSValue AppScriptObject::callAction(QString id, QJSValue arguments)
{
    auto &engine = this->engine();
    engine.setGlobal("arguments", arguments);

    auto &customActions = Singletons::customActions();
    const auto applied = customActions.applyActionInEngine(id, engine);
    engine.setGlobal("arguments", QJSValue::UndefinedValue);
    if (!applied)
        throwJsError("Applying action '" + id + "' failed");

    const auto result = engine.getGlobal("result");
    engine.setGlobal("result", QJSValue::UndefinedValue);
    return result;
}

QJSValue AppScriptObject::callAction(QString id)
{
    return callAction(id, jsEngine().newObject());
}

QJSValue AppScriptObject::openFileDialog(QString pattern)
{
    return showFileDialog(pattern, FileDialog::Options{ });
}

QJSValue AppScriptObject::saveFileDialog(QString pattern)
{
    return showFileDialog(pattern, FileDialog::Saving);
}

QJSValue AppScriptObject::showFileDialog(QString pattern,
    FileDialog::Options options)
{
    auto result = QString();
    dispatchToMainThread([&]() {
        const auto guard = suspendScriptEngineTimeout();
        if (Singletons::fileDialog().exec(options, pattern))
            result = Singletons::fileDialog().fileName();
    });
    if (!result.isEmpty())
        return result;
    return { };
}

QJSValue AppScriptObject::enumerate(QString pattern, bool directories)
{
    const auto fileInfo = QFileInfo(getAbsolutePath(pattern));
    auto dir = fileInfo.dir();
    auto flags = QDirIterator::IteratorFlags{ };
    if (dir.dirName() == "**") {
        dir.cdUp();
        flags |= QDirIterator::Subdirectories;
    }
    if (!verifyPathAccess(dir.absolutePath()))
        return QJSValue::UndefinedValue;
    dir.setFilter(directories ? QDir::Dirs | QDir::NoDotAndDotDot
                              : QDir::Files);
    dir.setNameFilters({ fileInfo.fileName() });
    dir.setSorting(QDir::Name);
    auto it = QDirIterator(dir, flags);
    auto result = jsEngine().newArray();
    for (auto i = 0; it.hasNext();) {
        const auto path = it.next();
        if (isPathAccessible(path))
            result.setProperty(i++, path);
    }
    return result;
}

QJSValue AppScriptObject::enumerateFiles(QString pattern)
{
    return enumerate(pattern, false);
}

QJSValue AppScriptObject::enumerateDirectories(QString pattern)
{
    return enumerate(pattern, true);
}

bool AppScriptObject::makeDirectory(QString path)
{
    path = getAbsolutePath(path);
    return verifyPathAccess(path) && QDir().mkpath(path);
}

bool AppScriptObject::removeDirectory(QString path)
{
    path = getAbsolutePath(path);
    if (!verifyPathAccess(path))
        return false;
    const auto fileInfo = QFileInfo(path);
    if (FileDialog::isEmptyOrUntitled(path) || QDir(path).isRoot()
        || fileInfo.fileName().isEmpty())
        return false;
    if (!fileInfo.exists() && !fileInfo.isSymLink())
        return true;
    if (fileInfo.isSymLink())
        return QFile::remove(path);
    return fileInfo.isDir() && QDir(path).removeRecursively();
}

bool AppScriptObject::removeFile(QString fileName)
{
    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return false;
    const auto fileInfo = QFileInfo(fileName);
    if (FileDialog::isEmptyOrUntitled(fileName))
        return false;
    if (!fileInfo.exists() && !fileInfo.isSymLink())
        return true;
    if (fileInfo.isDir() && !fileInfo.isSymLink())
        return false;
    if (!QFile::remove(fileName))
        return false;
    Singletons::fileCache().invalidateFile(fileName);
    return true;
}

QJSValue AppScriptObject::writeTextFile(QString fileName, QString string)
{
    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return false;
    return writeFile(fileName, string.toUtf8(), QFile::WriteOnly | QFile::Text);
}

QJSValue AppScriptObject::appendTextFile(QString fileName, QString string)
{
    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return false;
    return writeFile(fileName, string.toUtf8(),
        QFile::WriteOnly | QFile::Append | QFile::Text);
}

bool AppScriptObject::getBinaryData(const QJSValue &data, QByteArray *binary)
{
    auto variant = data.toVariant();
    if (variant.metaType() == QMetaType::fromType<QByteArray>()) {
        *binary = variant.toByteArray();
        return true;
    }

    variant = data.property("buffer").toVariant();
    if (variant.metaType() != QMetaType::fromType<QByteArray>())
        return false;

    const auto storage = variant.toByteArray();
    const auto offsetValue = data.property("byteOffset");
    const auto sizeValue = data.property("byteLength");
    if (!offsetValue.isNumber() || !sizeValue.isNumber())
        return false;

    const auto offsetNumber = offsetValue.toNumber();
    const auto sizeNumber = sizeValue.toNumber();
    if (offsetNumber < 0 || sizeNumber < 0
        || std::floor(offsetNumber) != offsetNumber
        || std::floor(sizeNumber) != sizeNumber
        || offsetNumber > static_cast<double>(storage.size()))
        return false;

    const auto offset = static_cast<qsizetype>(offsetNumber);
    if (sizeNumber > static_cast<double>(storage.size() - offset))
        return false;

    *binary = storage.mid(offset, static_cast<qsizetype>(sizeNumber));
    return true;
}

QJSValue AppScriptObject::makeBinaryData(const QByteArray &binary)
{
    return QJSValue(jsEngine().toManagedValue(binary));
}

QJSValue AppScriptObject::writeBinaryFile(QString fileName, QJSValue data)
{
    auto binary = QByteArray();
    if (!getBinaryData(data, &binary))
        return false;
    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return false;
    return writeFile(fileName, binary, QFile::WriteOnly);
}

QJSValue AppScriptObject::appendBinaryFile(QString fileName, QJSValue data)
{
    auto binary = QByteArray();
    if (!getBinaryData(data, &binary))
        return false;
    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return false;
    return writeFile(fileName, binary, QFile::WriteOnly | QFile::Append);
}

QJSValue AppScriptObject::readTextFile(QString fileName)
{
    if (fileName.isEmpty())
        return { };

    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return QJSValue::UndefinedValue;
    auto source = QString{ };
    if (!Singletons::fileCache().getSource(fileName, &source))
        return QJSValue::UndefinedValue;
    return source;
}

QJSValue AppScriptObject::readBinaryFile(QString fileName)
{
    if (fileName.isEmpty())
        return { };

    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return QJSValue::UndefinedValue;
    auto binary = QByteArray{ };
    if (!Singletons::fileCache().getBinary(fileName, &binary))
        return QJSValue::UndefinedValue;
    return makeBinaryData(binary);
}

QJSValue AppScriptObject::enumerateCameras()
{
#if defined(MULTIMEDIA_ENABLED)
    return engine().toJsValue(::enumerateCameras());
#else
    return { };
#endif
}

QStringList AppScriptObject::assetDirectories(QString collection)
{
    const auto directoryName = getAssetDirectoryName(collection);
    if (!directoryName) {
        throwJsError("Invalid asset collection: " + collection);
        return { };
    }

    auto result = QStringList();
    for (const auto &directory : getApplicationDirectories(*directoryName))
        result.append(directory.absolutePath());
    return result;
}

QString AppScriptObject::userAssetDirectory(QString collection)
{
    const auto directoryName = getAssetDirectoryName(collection);
    if (!directoryName) {
        throwJsError("Invalid asset collection: " + collection);
        return { };
    }
    const auto directory = getUserDirectory(*directoryName);
    return directory ? directory->absolutePath() : QString();
}

QString AppScriptObject::extractArchive(QString directory, QJSValue archive,
    QString sha256)
{
    directory = getAbsolutePath(directory);
    if (!verifyPathAccess(directory))
        return { };
    const auto targetInfo = QFileInfo(directory);
    if (directory.isEmpty() || FileDialog::isUntitled(directory)
        || QDir(directory).isRoot() || targetInfo.fileName().isEmpty()) {
        throwJsError("Invalid archive destination: " + directory);
        return { };
    }

    auto data = QByteArray();
    if (!getBinaryData(archive, &data)) {
        throwJsError("Archive must be an ArrayBuffer");
        return { };
    }

    if (!sha256.isEmpty()) {
        const auto actual =
            QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
        if (actual.compare(sha256.toLatin1(), Qt::CaseInsensitive) != 0) {
            throwJsError("Archive checksum mismatch");
            return { };
        }
    }

    const auto parentDirectory = targetInfo.dir();
    if (!QDir().mkpath(parentDirectory.absolutePath())) {
        throwJsError("Creating the archive destination failed: "
            + parentDirectory.absolutePath());
        return { };
    }

    auto temporaryDirectory = QTemporaryDir(
        parentDirectory.filePath(QStringLiteral(".extract-XXXXXX")));
    if (!temporaryDirectory.isValid()) {
        throwJsError("Creating the archive extraction directory failed");
        return { };
    }
    auto rootDirectory = QString();
    auto error = QString();
    if (!extractZipArchive(data, temporaryDirectory.path(), &rootDirectory,
            &error)) {
        throwJsError(error);
        return { };
    }

    const auto extractedPath = temporaryDirectory.filePath(rootDirectory);
    const auto targetPath = targetInfo.absoluteFilePath();
    if (QFileInfo::exists(targetPath) && !QFileInfo(targetPath).isDir()) {
        throwJsError("Archive destination is not a directory: " + targetPath);
        return { };
    }

    auto backupPath = QString();
    if (QFileInfo::exists(targetPath)) {
        backupPath = parentDirectory.filePath(QStringLiteral(".%1-backup-%2")
                .arg(targetInfo.fileName(),
                    QUuid::createUuid().toString(QUuid::Id128)));
        if (!QDir().rename(targetPath, backupPath)) {
            throwJsError(
                "Replacing the archive destination failed: " + targetPath);
            return { };
        }
    }

    if (!QDir().rename(extractedPath, targetPath)) {
        if (!backupPath.isEmpty())
            QDir().rename(backupPath, targetPath);
        throwJsError("Moving the extracted archive failed: " + targetPath);
        return { };
    }

    if (!backupPath.isEmpty())
        QDir(backupPath).removeRecursively();
    return QDir::toNativeSeparators(targetPath);
}
