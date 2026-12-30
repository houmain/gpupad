#include "SynchronizeLogic.h"
#include "FileDialog.h"
#include "FileCache.h"
#include "Singletons.h"
#include "InputState.h"
#include "media/MediaManager.h"
#include "editors/EditorManager.h"
#include "editors/binary/BinaryEditor.h"
#include "editors/texture/TextureEditor.h"
#include "editors/source/SourceEditor.h"
#include "render/ProcessSource.h"
#include "render/Inspector.h"
#include "render/RenderSessionBase.h"
#include "session/SessionModel.h"
#include "session/properties/PropertiesEditor.h"
#include "scripting/ScriptTimeout.h"
#include "scripting/ScriptEngine.h"
#include "scripting/ScriptSession.h"
#include <QTimer>
#include <QItemSelectionModel>
#include <QEventLoop>
#include <QScopedValueRollback>
#include <QMetaEnum>

namespace {
    QString unsplitPascalCase(QString string)
    {
        if (string.isEmpty() || string.back().isSpace())
            return string;
        return string.removeIf([](QChar c) { return c.isSpace(); });
    }

    template <typename T>
    bool hasDefaultName(QString name, const QString &defaultName)
    {
        name = unsplitPascalCase(name);
        auto metaType = QMetaEnum::fromType<T>();
        for (auto i = 0; i < metaType.keyCount(); ++i)
            if (name == metaType.key(i))
                return true;
        return (name == defaultName);
    }

    template <typename T>
    QString getValueName(const T &value)
    {
        auto metaType = QMetaEnum::fromType<T>();
        if (auto key = metaType.key(static_cast<int>(value)))
            return splitPascalCase(key);
        return { };
    }

    template <typename T>
    bool hasDefaultName(const Item &item)
    {
        const auto typeName = getValueName(item.type);
        return hasDefaultName<T>(item.name, typeName);
    }
} // namespace

SynchronizeLogic::SynchronizeLogic(QObject *parent)
    : QObject(parent)
    , mModel(Singletons::sessionModel())
    , mSessionSelection(new QItemSelectionModel(&mModel, this))
    , mSessionReloadTimer(new QTimer(this))
    , mUpdateEditorsTimer(new QTimer(this))
    , mEvaluationTimer(new QTimer(this))
    , mProcessSourceTimer(new QTimer(this))
{
    const auto invalidate = [this](const Item *item) {
        // Session scripts and output downloads are part of this evaluation.
        if (mApplyingEvaluation)
            return;
        mEvaluatedProperties.blocks.remove(item->id);
        mEvaluatedProperties.textures.remove(item->id);
        mModifiedItems.insert(item->id);
        if (item->parent)
            mModifiedItems.insert(item->parent->id);
        ++mRevision;
        if (auto inspector = mInspector.lock())
            inspector->invalidate();
    };
    connect(this, &SynchronizeLogic::itemAdded, this, invalidate);
    connect(this, &SynchronizeLogic::itemModified, this, invalidate);
    connect(this, &SynchronizeLogic::itemRemoved, this, invalidate);
    connect(this, &SynchronizeLogic::itemRemoved, this, [this](const Item *item) {
        if (!castItem<Session>(item))
            return;
        mPendingInspector.reset();
        if (auto inspector = mInspector.lock())
            inspector->clear();
    });
    connect(mSessionReloadTimer, &QTimer::timeout, this,
        &SynchronizeLogic::reloadSession);
    connect(mUpdateEditorsTimer, &QTimer::timeout, this,
        &SynchronizeLogic::updateEditors);
    connect(mEvaluationTimer, &QTimer::timeout, this,
        &SynchronizeLogic::handleEvaluateTimout);
    connect(mProcessSourceTimer, &QTimer::timeout, this,
        &SynchronizeLogic::processSource);
    // Keep QItemSelection's persistent indexes on the model thread when
    // notifying script engines on other threads.
    connect(mSessionSelection, &QItemSelectionModel::currentChanged, this,
        &SynchronizeLogic::currentItemChanged);
    connect(mSessionSelection, &QItemSelectionModel::selectionChanged, this,
        &SynchronizeLogic::selectionChanged);
    // Drop persistent selection indexes before recursively removing the tree.
    connect(&mModel, &SessionModel::aboutToClear, mSessionSelection,
        &QItemSelectionModel::clear);
    connect(&mModel, &SessionModel::itemRenamed, this,
        &SynchronizeLogic::handleItemRenamed);
    connect(&mModel, &SessionModel::dataChanged, this,
        &SynchronizeLogic::handleItemsModified);
    connect(&mModel, &SessionModel::rowsInserted, this,
        &SynchronizeLogic::handleItemAdded);
    connect(&mModel, &SessionModel::rowsAboutToBeRemoved, this,
        &SynchronizeLogic::handleItemRemoved);
    connect(&mModel, &SessionModel::rowsMoved, this, [this](const QModelIndex &parent) {
        invalidateRenderSession();
        Q_EMIT itemModified(&mModel.getItem(parent));
    });
    connect(&Singletons::fileCache(), &FileCache::fileChanged, this,
        &SynchronizeLogic::handleFileChanged);
    connect(&Singletons::fileCache(), &FileCache::videoFrameChanged, this,
        [this](const QString &fileName) {
            if (mEvaluationMode != EvaluationMode::Automatic || !mRenderSession)
                return;
            const auto used = mRenderSession->usedItems();
            mModel.forEachItem<Texture>([&](const Texture &texture) {
                if (texture.sourceType == Texture::SourceType::Video
                    && texture.fileName == fileName
                    && (mRenderSession->updating() || used.contains(texture.id)))
                    triggerAutomaticEvaluation();
            });
        });
    connect(&Singletons::editorManager(), &EditorManager::editorRenamed, this,
        &SynchronizeLogic::handleEditorFileRenamed);
    connect(&Singletons::editorManager(), &EditorManager::viewportSizeChanged,
        this, &SynchronizeLogic::handleViewportSizeChanged);
    connect(&Singletons::inputState(), &InputState::frameIndexChanged, this,
        &SynchronizeLogic::triggerAutomaticEvaluation);
    connect(&Singletons::inputState(), &InputState::timeChanged, this,
        &SynchronizeLogic::triggerAutomaticEvaluation);
    connect(&Singletons::inputState(), &InputState::mouseChanged, this,
        &SynchronizeLogic::handleMouseStateChanged);
    connect(&Singletons::inputState(), &InputState::keysChanged, this,
        &SynchronizeLogic::handleKeyboardStateChanged);
    mUpdateEditorsTimer->start(100);
    mSessionReloadTimer->setInterval(50);
    mSessionReloadTimer->setSingleShot(true);
    mEvaluationTimer->setTimerType(Qt::PreciseTimer);

    mProcessSourceTimer->setInterval(50);
    mProcessSourceTimer->setSingleShot(true);
}

SynchronizeLogic::~SynchronizeLogic() = default;

void InspectorState::invalidate()
{
    if (snapshot && !std::exchange(outdated, true))
        Q_EMIT changed(snapshot, outdated);
}

void InspectorState::clear()
{
    if (!snapshot)
        return;
    snapshot.reset();
    outdated = false;
    Q_EMIT changed(snapshot, outdated);
}

void InspectorState::publish(std::shared_ptr<InspectorSnapshot> result, bool stale)
{
    result->finish();
    snapshot = std::move(result);
    outdated = stale;
    Q_EMIT changed(snapshot, outdated);
    Q_EMIT updated();
}

std::shared_ptr<InspectorState> SynchronizeLogic::acquireInspector()
{
    Q_ASSERT(onMainThread());
    auto state = mInspector.lock();
    if (!state) {
        state = std::shared_ptr<InspectorState>(new InspectorState,
            [](InspectorState *state) { state->deleteLater(); });
        mInspector = state;
    }
    return state;
}

void SynchronizeLogic::selectItem(ItemId id, bool activate)
{
    // Without a view there is still a selection model for headless scripts.
    const auto item = mModel.findItem(id);
    if (activate && Singletons::isHeadless()) {
        if (const auto call = castItem<Call>(item);
            call && call->callType == Call::CallType::Invoke)
            id = call->callGroupId;
        if (const auto binding = castItem<Binding>(item);
            binding && binding->bindingType == Binding::BindingType::BindingSet)
            id = binding->bindingSetId;
    }
    const auto index = mModel.getIndex(mModel.findItem(id));
    if (!index.isValid())
        return;
    mSessionSelection->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect);
    Q_EMIT itemSelected(id, activate);
}

void SynchronizeLogic::setValidateSource(bool validate)
{
    if (std::exchange(mValidateSource, validate) != validate)
        mProcessSourceTimer->start();
}

void SynchronizeLogic::setProcessSourceType(QString type)
{
    if (std::exchange(mProcessSourceType, type) != type)
        mProcessSourceTimer->start();
}

void SynchronizeLogic::setCurrentEditorFileName(QString fileName)
{
    if (std::exchange(mCurrentEditorFileName, fileName) != fileName) {
        mProcessSourceTimer->start();

        Q_EMIT currentEditorChanged(fileName);
    }
}

void SynchronizeLogic::setCurrentEditorSourceType(SourceType sourceType)
{
    if (std::exchange(mCurrentEditorSourceType, sourceType) != sourceType)
        mProcessSourceTimer->start();
}

bool SynchronizeLogic::initializeRenderSession()
{
    Q_ASSERT(onMainThread());
    if (mRenderSession)
        return true;

    const auto sessionRenderer = Singletons::sessionRenderer();
    if (!sessionRenderer)
        return false;

    mRenderSession = RenderSessionBase::create(sessionRenderer);
    if (!mRenderSession)
        return false;
    mRenderSession->setSoundPlaying(mEvaluationMode == EvaluationMode::Steady);
    mProcessSource = std::make_unique<ProcessSource>(sessionRenderer);

    connect(mRenderSession.get(), &RenderTask::preparing, this,
        &SynchronizeLogic::handlePreparingEvaluation);
    connect(mRenderSession.get(), &RenderTask::updated, this,
        &SynchronizeLogic::handleEvaluated);
    connect(mProcessSource.get(), &ProcessSource::outputChanged, this,
        &SynchronizeLogic::outputChanged);
    return true;
}

void SynchronizeLogic::finishEvaluation()
{
    if (mRenderSession)
        mRenderSession->renderer().finish();
}

std::optional<double> SynchronizeLogic::soundGenerationTime() const
{
    Q_ASSERT(onMainThread());
    return mRenderSession ? mRenderSession->soundGenerationTime()
                          : std::nullopt;
}

void SynchronizeLogic::resetRenderSession()
{
    Q_ASSERT(onMainThread());

    interruptRunningScriptEngines();
    Singletons::defaultScriptEngine().resetMessages();
    finishEvaluation();
    mProcessSource.reset();
    mRenderSession.reset();
    mEvaluatedProperties = {};
    if (auto inspector = mInspector.lock())
        inspector->clear();
}

void SynchronizeLogic::resetEvaluation()
{
    evaluate(EvaluationType::Reset);
}

void SynchronizeLogic::manualEvaluation()
{
    evaluate(EvaluationType::Manual);
}

void SynchronizeLogic::setEvaluationMode(EvaluationMode mode)
{
    if (mEvaluationMode == mode)
        return;

    // Refresh manual-only outputs on stop without advancing the playhead.
    if (mEvaluationMode == EvaluationMode::Steady) {
        Singletons::inputState().holdPosition();
        manualEvaluation();
    }

    mEvaluationMode = mode;
    if (mRenderSession)
        mRenderSession->setSoundPlaying(mode == EvaluationMode::Steady);
    Q_EMIT evaluationModeChanged(mEvaluationMode);

    if (mEvaluationMode == EvaluationMode::Steady) {
        triggerEvaluation(EvaluationType::Steady);
    } else if (mEvaluationMode == EvaluationMode::Automatic) {
        mEvaluationTimer->stop();
        if (mRenderSessionInvalidated)
            triggerEvaluation(EvaluationType::Automatic);
        if (mRenderSession)
            Singletons::sessionModel().setActiveItems(
                mRenderSession->usedItems());
    } else {
        mEvaluationTimer->stop();
        Singletons::sessionModel().setActiveItems({ });
    }
}

void SynchronizeLogic::handleFileChanged(const QString &fileName)
{
    if (fileName == mSessionFileName) {
        mSessionReloadTimer->start();
        return;
    }

    mModel.forEachFileItem([&](const FileItem &item) {
        if (item.fileName == fileName) {
            const auto output = mRenderSession && mRenderSession->updating()
                && FileDialog::isUntitled(fileName)
                && (castItem<Texture>(item) || castItem<Buffer>(item));
            // Publishing GPU output to an editor is not a new input edit.
            if (output && mApplyingEvaluation)
                return;
            const auto guard = QScopedValueRollback(mApplyingEvaluation,
                mApplyingEvaluation || output);
            const auto index = mModel.getIndex(&item);
            Q_EMIT mModel.dataChanged(index, index);
        }
    });

    auto &editorManager = Singletons::editorManager();
    if (editorManager.currentEditorFileName() == fileName)
        mProcessSourceTimer->start();

    editorManager.resetQmlViewsDependingOn(fileName);
}

void SynchronizeLogic::reloadSession()
{
    if (mSessionFileName.isEmpty())
        return;

    auto errorMessage = QString();
    if (!mModel.reload(mSessionFileName, false, &errorMessage))
        qWarning("Reloading session '%s' failed: %s",
            qUtf8Printable(mSessionFileName), qUtf8Printable(errorMessage));
}

void SynchronizeLogic::handleItemsModified(const QModelIndex &topLeft,
    const QModelIndex &bottomRight, const QVector<int> &roles)
{
    Q_UNUSED(bottomRight)
    // ignore ForegroundRole...
    if (roles.empty())
        handleItemModified(topLeft);
}

void SynchronizeLogic::invalidateRenderSession()
{
    mRenderSessionInvalidated = true;
    triggerAutomaticEvaluation();
}

void SynchronizeLogic::handleItemRenamed(const QModelIndex &index,
    const QString &prevName)
{
    Q_ASSERT(index.column() == SessionModel::Name);
    if (auto fileItem = mModel.item<FileItem>(index))
        handleFileItemRenamed(*fileItem, prevName);
}

void SynchronizeLogic::handleItemAdded(const QModelIndex &parent, int first)
{
    invalidateRenderSession();
    Q_EMIT itemAdded(&mModel.getItem(mModel.index(first, 0, parent)));
}

void SynchronizeLogic::handleItemRemoved(const QModelIndex &parent, int first)
{
    invalidateRenderSession();
    Q_EMIT itemRemoved(&mModel.getItem(mModel.index(first, 0, parent)));
}

void SynchronizeLogic::handleItemModified(const QModelIndex &index)
{
    const auto &item = mModel.getItem(index);

    if (auto fileItem = castItem<FileItem>(item))
        if (index.column() == SessionModel::FileName)
            handleFileItemFileChanged(*fileItem);

    if (auto call = castItem<Call>(item))
        if (index.column() == SessionModel::CallType && !mModel.isLoading()
            && hasDefaultName<Call::CallType>(*call))
            mModel.setField(index, SessionModel::Name,
                getValueName(call->callType));

    if (auto buffer = castItem<Buffer>(item)) {
        mEditorItemsModified.insert(buffer->id);
    } else if (auto block = castItem<Block>(item)) {
        mEditorItemsModified.insert(block->parent->id);
    } else if (auto field = castItem<Field>(item)) {
        mEditorItemsModified.insert(field->parent->parent->id);
    } else if (auto texture = castItem<Texture>(item)) {
        mEditorItemsModified.insert(texture->id);
    }

    // The next evaluation always needs a fresh snapshot. Only schedule one
    // for a used item or a change that can make an item active.
    mRenderSessionInvalidated = true;
    const auto call = castItem<Call>(item);
    if ((mRenderSession && mRenderSession->usedItems().contains(item.id))
        || index.column() == SessionModel::SessionLibraries
        || index.column() == SessionModel::ScriptExecuteOn
        || (call && call->checked
            && call->executeOn == Call::ExecuteOn::EveryEvaluation)
        || castItem<Group>(item)
        || (index.column() == SessionModel::Name
            && (castItem<Binding>(item) || castItem<Attribute>(item))))
        triggerAutomaticEvaluation();

    if (castItem<Session>(item)) {
        mProcessSourceTimer->start();
    }
    Q_EMIT itemModified(&item);
}

void SynchronizeLogic::handleEditorFileRenamed(const QString &prevFileName,
    const QString &fileName)
{
    // update references to untitled file
    if (FileDialog::isUntitled(prevFileName))
        mModel.forEachFileItem([&](const FileItem &item) {
            if (item.fileName == prevFileName) {
                mModel.setField(&item, SessionModel::FileName, fileName);

                // also synchronize shader type
                if (item.type == Item::Type::Shader) {
                    auto &editorManager = Singletons::editorManager();
                    if (auto editor = editorManager.getSourceEditor(fileName))
                        mModel.setField(&item, SessionModel::ShaderType,
                            getShaderType(editor->sourceType()));
                }
            }
        });
}

void SynchronizeLogic::handleFileItemFileChanged(const FileItem &item)
{
    // update item name
    auto name = FileDialog::getFileTitle(item.fileName);
    if (name.isEmpty()) {
        // only reset to type name when it currently has a filename
        if (FileDialog::getFileExtension(item.name).isEmpty())
            return;
        name = getItemTypeName(item.type);
    }
    if (name != item.name)
        mModel.setField(&item, SessionModel::Name, name);
}

void SynchronizeLogic::handleFileItemRenamed(const FileItem &item,
    const QString &prevName)
{
    // change filename only when item name previously matched the filename
    // and new name also has a suffix
    if (item.fileName.isEmpty()
        || FileDialog::getFileTitle(item.fileName) != prevName
        || FileDialog::getFileTitle(item.fileName) == item.name
        || QFileInfo(item.name).suffix().isEmpty())
        return;

    // do not rename file when changing name to/from sequence name
    if (FileDialog::isSequenceFileName(item.name)
        != FileDialog::isSequenceFileName(prevName)) {
        const auto fileName = toNativeCanonicalFilePath(
            QFileInfo(item.fileName).dir().filePath(item.name));
        mModel.setField(&item, SessionModel::FileName, fileName);
    }

    mModel.beginUndoMacro("Update filename");

    const auto prevFileName = item.fileName;
    if (!FileDialog::isEmptyOrUntitled(item.fileName)) {
        const auto fileName = toNativeCanonicalFilePath(
            QFileInfo(item.fileName).dir().filePath(item.name));
        const auto file = QFileInfo(fileName);
        const auto prevFile = QFileInfo(prevFileName);

        const auto isDuplicate = [](const QFileInfo &a, const QFileInfo &b) {
            if (a.fileName().compare(b.fileName(), Qt::CaseInsensitive) == 0)
                return false;
            if (!a.exists() || !b.exists() || a.size() != b.size())
                return false;
            return QFile(a.fileName()).readAll()
                == QFile(b.fileName()).readAll();
        };

        const auto mergeRenameOrCopy = [&]() {
            if (isDuplicate(prevFile, file))
                return QFile::remove(prevFileName);

            auto fileReferencedByOtherItem = false;
            mModel.forEachFileItem([&](const FileItem &other) {
                if (&item != &other && item.fileName == other.fileName)
                    fileReferencedByOtherItem = true;
            });
            if (!fileReferencedByOtherItem)
                return QFile::rename(prevFileName, fileName);

            return QFile::copy(prevFileName, fileName);
        };
        if (prevFile.exists() && !mergeRenameOrCopy()) {
            // failed, rename item back
            const auto name = QFileInfo(item.fileName).fileName();
            mModel.setField(&item, SessionModel::Name, name);
            return;
        }

        // update item filename
        mModel.setField(&item, SessionModel::FileName, fileName);
    } else {
        // update item filename
        const auto fileName =
            FileDialog::generateNextUntitledFileName(item.name);
        mModel.setField(&item, SessionModel::FileName, fileName);
    }

    mModel.endUndoMacro();

    // rename editor filenames
    Singletons::editorManager().renameEditors(prevFileName, item.fileName);
}

void SynchronizeLogic::triggerEvaluation(EvaluationType type, int delayMs)
{
    if (mWaitingForAudioSources) {
        mPendingEvaluationType = std::max(mPendingEvaluationType, type);
    } else if (!mEvaluationTimer->isActive()) {
        mPendingEvaluationType = type;
        mEvaluationTimer->start(delayMs);
    } else {
        mPendingEvaluationType = std::max(mPendingEvaluationType, type);
    }
}

void SynchronizeLogic::triggerAutomaticEvaluation()
{
    if (!mApplyingEvaluation && mEvaluationMode == EvaluationMode::Automatic)
        triggerEvaluation(EvaluationType::Automatic, 10);
}

void SynchronizeLogic::handleEvaluateTimout()
{
    evaluate(mPendingEvaluationType);
}

bool SynchronizeLogic::waitForAudioSources(EvaluationType &evaluationType)
{
    if (mWaitingForAudioSources) {
        mPendingEvaluationType =
            std::max(mPendingEvaluationType, evaluationType);
        return false;
    }

    auto &mediaManager = Singletons::mediaManager();
    if (mediaManager.prepareAudioSources(mRenderSessionInvalidated))
        return true;

    mPendingEvaluationType = (mEvaluationTimer->isActive()
            ? std::max(mPendingEvaluationType, evaluationType)
            : evaluationType);
    mEvaluationTimer->stop();
    const auto waiting = QScopedValueRollback(mWaitingForAudioSources, true);

    // Synchronous callers must be able to finish the submitted render after
    // evaluate() returns. Audio decoding needs main-thread event delivery.
    auto eventLoop = QEventLoop();
    connect(&mediaManager, &MediaManager::audioSourcesReady, &eventLoop,
        &QEventLoop::quit);
    eventLoop.exec();

    evaluationType = mPendingEvaluationType;
    return true;
}

void SynchronizeLogic::evaluate(EvaluationType evaluationType)
{
    if (!waitForAudioSources(evaluationType))
        return;

    // The event loop may have processed a renderer change or session reset.
    const auto sessionRenderer = Singletons::sessionRenderer();
    if (mRenderSession && &mRenderSession->renderer() != sessionRenderer.get())
        resetRenderSession();
    if (!initializeRenderSession())
        return;

    // interrupt script engines when resetting twice
    if (mEvaluationType == EvaluationType::Reset)
        interruptRunningScriptEngines();

    // reset messages of default script engine
    const auto prevMessages = Singletons::defaultScriptEngine().resetMessages();

    mEvaluationType = std::max(mEvaluationType, evaluationType);
    mRenderSession->update();
}

void SynchronizeLogic::handlePreparingEvaluation(bool &itemsChanged,
    EvaluationType &evaluationType)
{
    Singletons::fileCache().synchronizeEditors();
    Q_EMIT waitingForSync();

    itemsChanged = mRenderSessionInvalidated;
    mRenderSession->setModifiedItems(std::exchange(mModifiedItems, {}));
    evaluationType = mEvaluationType;

    auto &inputState = Singletons::inputState();

    const auto timeSeeked = inputState.timeSeeked();
    inputState.update(mEvaluationType, mRenderSession->soundTime());
    if (timeSeeked && mEvaluationType != EvaluationType::Reset)
        mRenderSession->synchronizeSoundToAppTime();

    if (itemsChanged)
        Singletons::mediaManager().unloadFiles([](const QString &fileName) {
            return (!Singletons::editorManager().getTextureEditor(fileName)
                && !Singletons::sessionModel().findFileItem(fileName));
        });
    Singletons::mediaManager().seek(inputState.time());

    mPendingInspector = mInspector;
    if (!mPendingInspector.expired()) {
        auto snapshot = std::make_shared<InspectorSnapshot>();
        snapshot->frame = inputState.frameIndex();
        snapshot->time = inputState.time();
        mPendingRevision = mRevision;
        mRenderSession->setInspector(std::move(snapshot));
    }

    mEvaluationType = EvaluationType::Steady;
    mRenderSessionInvalidated = false;
    mEvaluationTimer->stop();
}

void SynchronizeLogic::handleEvaluated()
{
    // Publish only completed evaluations. Edits made while rendering need a
    // fresh preview until the next evaluation incorporates them.
    if (mRenderSession && !mRenderSessionInvalidated) {
        const auto &properties = mRenderSession->evaluatedProperties();
        for (const auto [id, layout] : properties.textures.asKeyValueRange())
            if (layout != mEvaluatedProperties.textures.value(id))
                mEditorItemsModified.insert(id);
        for (const auto [id, layout] : properties.blocks.asKeyValueRange())
            if (layout != mEvaluatedProperties.blocks.value(id))
                if (auto block = mModel.findItem<Block>(id))
                    mEditorItemsModified.insert(block->parent->id);
        mEvaluatedProperties = properties;
    }

    {
        const auto guard = applyingEvaluation();
        Singletons::fileCache().synchronizeEditors();
    }

    if (mEvaluationMode != EvaluationMode::Paused && mRenderSession)
        Singletons::sessionModel().setActiveItems(mRenderSession->usedItems());

    if (mRenderSession) {
        auto result = mRenderSession->takeInspector();
        if (auto inspector = mPendingInspector.lock(); inspector && result)
            inspector->publish(std::move(result), mRevision != mPendingRevision);
    }

    if (mEvaluationMode == EvaluationMode::Steady) {
        triggerEvaluation(EvaluationType::Steady);
    } else {
        Singletons::mediaManager().pause();
    }
}

void SynchronizeLogic::updateEditors()
{
    for (auto itemId : std::as_const(mEditorItemsModified))
        updateEditor(itemId, false);
    mEditorItemsModified.clear();
}

void SynchronizeLogic::updateEditor(ItemId itemId, bool activated)
{
    auto &editors = Singletons::editorManager();
    if (auto texture = mModel.findItem<Texture>(itemId)) {
        if (auto editor = editors.getTextureEditor(texture->fileName))
            updateTextureEditor(*texture, *editor);
    } else if (auto buffer = mModel.findItem<Buffer>(itemId)) {
        if (auto editor = editors.getBinaryEditor(buffer->fileName)) {
            updateBinaryEditor(*buffer, *editor);
            if (activated)
                editor->scrollToOffset();
        }
    }
}

void SynchronizeLogic::updateTextureEditor(const Texture &texture,
    TextureEditor &editor)
{
    const auto layout = evaluateTextureProperties(texture);
    editor.setRawFormat({
        texture.target,
        texture.format,
        layout.width,
        layout.height,
        layout.depth,
        layout.layers,
        texture.samples,
    });
}

void SynchronizeLogic::updateBinaryEditor(const Buffer &buffer,
    BinaryEditor &editor)
{
    const auto getDataType = [](Field::DataType type) {
        switch (type) {
        case Field::DataType::Int8:   return BinaryEditor::DataType::Int8;
        case Field::DataType::Int16:  return BinaryEditor::DataType::Int16;
        case Field::DataType::Int32:  return BinaryEditor::DataType::Int32;
        case Field::DataType::Int64:  return BinaryEditor::DataType::Int64;
        case Field::DataType::Uint8:  return BinaryEditor::DataType::Uint8;
        case Field::DataType::Uint16: return BinaryEditor::DataType::Uint16;
        case Field::DataType::Uint32: return BinaryEditor::DataType::Uint32;
        case Field::DataType::Uint64: return BinaryEditor::DataType::Uint64;
        case Field::DataType::Float:  return BinaryEditor::DataType::Float;
        case Field::DataType::Double: return BinaryEditor::DataType::Double;
        }
        return BinaryEditor::DataType::Int8;
    };

    auto blocks = QList<BinaryEditor::Block>();
    for (const auto *item : std::as_const(buffer.items)) {
        const auto &block = static_cast<const Block &>(*item);
        auto fields = QList<BinaryEditor::Field>();
        for (const auto *item : std::as_const(block.items)) {
            const auto &field = static_cast<const Field &>(*item);
            fields.append({ field.name, getDataType(field.dataType),
                field.count, field.padding });
        }
        const auto [offset, rowCount] = evaluateBlockProperties(block);
        blocks.append({ block.name, offset, rowCount, fields });
    }
    editor.setBlocks(blocks);
}

bool SynchronizeLogic::applySessionUpdates(ScriptSession &scripts,
    SessionModel &renderModel)
{
    // Script edits are already in this snapshot. Preserve any user edits
    // that arrived during configuration for the next evaluation.
    const auto guard = applyingEvaluation();
    const auto pending = QScopedValueRollback(mRenderSessionInvalidated, false);
    scripts.applySessionUpdates();

    // Unnamed outputs need the same temporary file in both models so that
    // GPU readback reaches the editor without using the export path as input.
    for (const auto id : std::as_const(mOutputItems)) {
        const auto item = mModel.findItem<FileItem>(id);
        const auto resource = renderModel.findItem<FileItem>(id);
        if (item && resource && item->fileName.isEmpty()) {
            const auto name = FileDialog::generateNextUntitledFileName(item->name);
            mModel.ensureFileName(*item, name);
            renderModel.ensureFileName(*resource, name);
        }
    }
    return mRenderSessionInvalidated;
}

void SynchronizeLogic::handleTextureDeviceDataChanged(ItemId itemId,
    const TextureData &data, const ShareHandle &shareHandle, int samples)
{
    auto &editors = Singletons::editorManager();
    auto &sessionModel = Singletons::sessionModel();
    editors.setAutoRaise(false);
    if (const auto fileItem = sessionModel.findItem<FileItem>(itemId))
        if (auto editor = editors.openTextureEditor(fileItem->fileName, true)) {
            editor->replace(data, false);
            editor->copySharedTexture(shareHandle, samples);
        }
    editors.setAutoRaise(true);
}

void SynchronizeLogic::handleBufferDataChanged(ItemId itemId,
    const QByteArray &data)
{
    auto &editors = Singletons::editorManager();
    auto &sessionModel = Singletons::sessionModel();
    editors.setAutoRaise(false);
    if (auto fileItem = sessionModel.findItem<FileItem>(itemId))
        if (auto editor = editors.openBinaryEditor(fileItem->fileName, true))
            editor->replace(data, false);
    editors.setAutoRaise(true);
}

void SynchronizeLogic::processSource()
{
    if (!mValidateSource && mProcessSourceType.isEmpty()) {
        if (mProcessSource)
            mProcessSource->clearMessages();
        return;
    }

    if (mCurrentEditorFileName.isEmpty()
        || !Singletons::editorManager().getSourceEditor(mCurrentEditorFileName))
        return;

    Singletons::fileCache().synchronizeEditors();

    if (!initializeRenderSession())
        return;

    mProcessSource->setFileName(mCurrentEditorFileName);
    mProcessSource->setSourceType(mCurrentEditorSourceType);
    mProcessSource->setValidateSource(mValidateSource);
    mProcessSource->setProcessType(mProcessSourceType);
    mProcessSource->update();
}

void SynchronizeLogic::handleSessionFileNameChanged(const QString &fileName)
{
    Q_ASSERT(FileDialog::isEmptyOrUntitled(fileName)
        || QDir::current() == QFileInfo(fileName).dir());
    mSessionReloadTimer->stop();
    // Scripted closeSession() clears the children but retains the root.
    if (fileName.isEmpty()) {
        mPendingInspector.reset();
        if (auto inspector = mInspector.lock())
            inspector->clear();
    }
    const auto changed = (mSessionFileName != fileName);
    mSessionFileName = fileName;
    Singletons::fileCache().setSessionFileWatch(fileName);
    if (changed)
        Q_EMIT sessionFileNameChanged(fileName);
}

bool SynchronizeLogic::loadSession(const QString &fileName,
    bool strictProperties, QString *errorMessage)
{
    mSessionReloadTimer->stop();

    const auto previousDirectory = QDir::currentPath();
    auto &fileCache = Singletons::fileCache();
    fileCache.setSessionFileWatch({ });
    if (!mModel.load(fileName, strictProperties, errorMessage)) {
        QDir::setCurrent(previousDirectory);
        fileCache.setSessionFileWatch(mSessionFileName);
        return false;
    }

    handleSessionFileNameChanged(fileName);
    Q_EMIT sessionLoaded(fileName);
    return true;
}

bool SynchronizeLogic::saveSession(const QString &fileName)
{
    mSessionReloadTimer->stop();

    auto &fileCache = Singletons::fileCache();
    fileCache.setSessionFileWatch({ });
    const auto result = mModel.save(fileName);
    fileCache.setSessionFileWatch(mSessionFileName);
    return result;
}

void SynchronizeLogic::handleMouseStateChanged()
{
    if (mRenderSession && mRenderSession->usesMouseState())
        if (mEvaluationMode == EvaluationMode::Automatic)
            triggerEvaluation(EvaluationType::Automatic);
}

void SynchronizeLogic::handleKeyboardStateChanged()
{
    if (mRenderSession && mRenderSession->usesKeyboardState())
        if (mEvaluationMode == EvaluationMode::Automatic)
            triggerEvaluation(EvaluationType::Automatic);
}

void SynchronizeLogic::handleViewportSizeChanged(const QString &fileName)
{
    if (mRenderSession && mRenderSession->usesViewportSize(fileName))
        invalidateRenderSession();
}

BlockLayout SynchronizeLogic::evaluateBlockProperties(const Block &block)
{
    const auto &blocks = mEvaluatedProperties.blocks;
    if (const auto it = blocks.constFind(block.id); it != blocks.cend())
        return it.value();
    return initializeRenderSession() ? mRenderSession->previewBlock(block)
                                     : BlockLayout{};
}

TextureLayout SynchronizeLogic::evaluateTextureProperties(const Texture &texture)
{
    const auto &textures = mEvaluatedProperties.textures;
    if (const auto it = textures.constFind(texture.id); it != textures.cend())
        return it.value();
    return initializeRenderSession() ? mRenderSession->previewTexture(texture)
                                     : TextureLayout{};
}
