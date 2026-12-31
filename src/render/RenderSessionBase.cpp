
#include "RenderSessionBase.h"
#include "Inspector.h"
#include "BufferBase.h"
#include "FileCache.h"
#include "InputState.h"
#include "Singletons.h"
#include "SynchronizeLogic.h"
#include "media/MediaManager.h"
#include "scripting/ScriptEngine.h"
#include "scripting/ScriptSession.h"
#include "session/SessionModel.h"
#include "opengl/GLRenderSession.h"
#include "vulkan/VKRenderSession.h"
#include "direct3d/D3DRenderSession.h"
#include "media/MediaFrameWriter.h"
#include "media/SoundOutput.h"
#include <QScopeGuard>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>

namespace {
    struct alignas(16) SoundBufferHeader
    {
        uint32_t sampleBaseLow;
        uint32_t sampleBaseHigh;
        uint32_t sampleRate;
        uint32_t frameCount;
    };

    static_assert(sizeof(SoundBufferHeader) == 16);

    inline constexpr auto SoundWorkGroupSize = 256;
    inline constexpr auto SoundBufferBindingName = "soundBuffer";
} // namespace

std::unique_ptr<RenderSessionBase> RenderSessionBase::create(
    RendererPtr renderer)
{
    auto session = std::unique_ptr<RenderSessionBase>();
    switch (renderer->type()) {
    case Renderer::Type::OpenGL:
#if defined(OPENGL_ENABLED)
        return std::make_unique<GLRenderSession>(renderer);
#endif
        break;

    case Renderer::Type::Vulkan:
#if defined(VULKAN_ENABLED)
        return std::make_unique<VKRenderSession>(renderer);
#endif
        break;

    case Renderer::Type::Direct3D:
#if defined(D3D_ENABLED)
        return std::make_unique<D3DRenderSession>(renderer);
#endif
        break;
    }
    return { };
}

RenderSessionBase::RenderSessionBase(RendererPtr renderer, QObject *parent)
    : RenderTask(std::move(renderer), parent)
    , mMediaFrameWriter(std::make_unique<MediaFrameWriter>())
    , mSoundOutput(std::make_unique<SoundOutput>())
{
    connect(mMediaFrameWriter.get(), &MediaFrameWriter::frameReady,
        mSoundOutput.get(), &SoundOutput::writeFrame);
}

RenderSessionBase::~RenderSessionBase() = default;

void RenderSessionBase::prepare(bool itemsChanged,
    EvaluationType evaluationType)
{
    Q_ASSERT(onMainThread());
    MessageList::beginUpdate();
    mItemsChanged = itemsChanged;
    mEvaluationType = evaluationType;
    mMessages.clear();

    const auto &model = Singletons::sessionModel();
    if (!mScriptSession || (itemsChanged
            && session().libraries != model.sessionItem().libraries))
        mEvaluationType = EvaluationType::Reset;
    else if (mEvaluationType != EvaluationType::Reset)
        mScriptSession->update();
    if (mItemsChanged || mEvaluationType == EvaluationType::Reset) {
        mUsedItems.clear();
        mSessionModelCopy = model;
    } else if (!mModifiedItems.isEmpty()) {
        // Keep the queue unless the new values change a resource layout.
        for (const auto id : std::as_const(mModifiedItems)) {
            const auto item = model.findItem(id);
            const auto copy = mSessionModelCopy.findItem(id);
            if (!item || !copy || !id)
                continue;
            mSessionModelCopy.setField(copy, SessionModel::Custom, item->custom);
            if (const auto binding = castItem<Binding>(item))
                mSessionModelCopy.setField(copy, SessionModel::BindingValues, binding->values);
        }
        mSessionModelCopy.clearUndoStack();
    }
    if (!recording()) {
        mSoundOutput->setBufferDuration(session().audioBufferSize);
        mSoundOutput->setFormat(session().audioSampleRate,
            session().audioChunkSize);
        mSoundOutput->setAppTime(Singletons::inputState().time(),
            mEvaluationType == EvaluationType::Reset);
    }
    prepareAudioGeneration();
}

void RenderSessionBase::setSoundPlaying(bool playing)
{
    Q_ASSERT(onMainThread());
    mSoundOutput->setPlaying(playing);
}

std::optional<double> RenderSessionBase::soundTime() const
{
    Q_ASSERT(onMainThread());
    return mSoundOutput->playbackTime();
}

std::optional<double> RenderSessionBase::soundGenerationTime() const
{
    Q_ASSERT(onMainThread());
    const auto frameCount = mMediaFrameWriter->audioFrameCount();
    if (updating() && mAudioSampleRate > 0 && frameCount > 0) {
        const auto sampleBase = mAudioSampleBase
            + static_cast<uint64_t>(frameCount);
        return static_cast<double>(sampleBase) / mAudioSampleRate;
    }
    return mSoundOutput->generationTime();
}

void RenderSessionBase::synchronizeSoundToAppTime()
{
    Q_ASSERT(onMainThread());
    mSoundOutput->synchronizeToAppTime();
    mVisualAudioSampleBaseInitialized = false;
}

bool RenderSessionBase::recording() const
{
    return mMediaFrameWriter->recording();
}

int RenderSessionBase::getSoundBufferSize() const
{
    return static_cast<int>(sizeof(SoundBufferHeader))
        + mAudioChunkSize * BytesPerFrame;
}

int RenderSessionBase::getSoundWorkGroupCount(int bufferSize) const
{
    const auto sampleDataSize =
        static_cast<int>(bufferSize - sizeof(SoundBufferHeader));
    Q_ASSERT(sampleDataSize >= 0 && sampleDataSize % BytesPerFrame == 0);
    const auto frameCount = sampleDataSize / BytesPerFrame;
    return (frameCount + SoundWorkGroupSize - 1) / SoundWorkGroupSize;
}

bool RenderSessionBase::hasAudio() const
{
    return Singletons::mediaManager().hasAudio()
        || hasSoundCalls(mSessionModelCopy, mEvaluationType);
}

void RenderSessionBase::prepareAudioGeneration()
{
    if (mAudioSampleRate != session().audioSampleRate
        || mAudioChunkSize != session().audioChunkSize)
        mVisualAudioSampleBaseInitialized = false;
    mAudioSampleRate = session().audioSampleRate;
    mAudioChunkSize = session().audioChunkSize;

    if (!recording())
        mMediaFrameWriter->beginFrame({
            .audioSampleBase = mSoundOutput->sampleBase(),
            .audioFrameCount = mSoundOutput->requestedChunkCount(hasAudio())
                * mAudioChunkSize,
            .audioSampleRate = mAudioSampleRate,
        });

    mAudioSampleBase = mMediaFrameWriter->audioSampleBase();
    mAudioChunkCount =
        (mMediaFrameWriter->audioFrameCount() + mAudioChunkSize - 1)
        / mAudioChunkSize;
    prepareAudioTextureFrames();
}

void RenderSessionBase::prepareAudioTextureFrames()
{
    mAudioTextureFrames.clear();
    mAudioTextureFrames.resize(static_cast<size_t>(mAudioChunkCount));
    auto &mediaManager = Singletons::mediaManager();
    for (auto chunkIndex = 0; chunkIndex < mAudioChunkCount; ++chunkIndex) {
        mediaManager.prepareAudioFrame(mAudioSampleBase
            + static_cast<uint64_t>(chunkIndex) * mAudioChunkSize);
        mSessionModelCopy.forEachItem<Texture>([&](const Texture &texture) {
            if (!isAudioSource(texture.sourceType))
                return;

            const auto width = previewTexture(texture).width;
            auto data = TextureData{ };
            const auto source = MediaSource{ texture.fileName,
                texture.sourceType, texture.target, QSize(width, 1) };
            if (Singletons::fileCache().getTexture(source, &data))
                mAudioTextureFrames[chunkIndex].insert(texture.id,
                    std::move(data));
        });
    }

    mediaManager.prepareAudioFrame(advanceVisualAudioSampleBase());
}

uint64_t RenderSessionBase::advanceVisualAudioSampleBase()
{
    const auto time = Singletons::inputState().time();
    Q_ASSERT(std::isfinite(time) && time >= 0.0);
    const auto targetSampleBase =
        static_cast<uint64_t>(time * std::max(mAudioSampleRate, 1));

    if (recording() || mEvaluationType != EvaluationType::Steady
        || !mVisualAudioSampleBaseInitialized) {
        mVisualAudioSampleBase = targetSampleBase;
        mVisualAudioSampleBaseInitialized = true;
        return mVisualAudioSampleBase;
    }

    const auto chunkFrameCount = static_cast<uint64_t>(mAudioChunkSize);
    const auto nextSampleBase = mVisualAudioSampleBase + chunkFrameCount;
    const auto bufferDuration =
        static_cast<uint64_t>(std::clamp(session().audioBufferSize, 50, 1000));
    const auto bufferFrameCount =
        (static_cast<uint64_t>(mAudioSampleRate) * bufferDuration + 999) / 1000;
    const auto correctionThreshold =
        std::max(chunkFrameCount * 2, bufferFrameCount / 2);

    // Prefer one texture frame per evaluation. Only correct persistent drift;
    // small playback-clock jitter must not change a feedback shader's input.
    if (targetSampleBase + correctionThreshold < nextSampleBase)
        return mVisualAudioSampleBase;

    if (targetSampleBase > nextSampleBase + correctionThreshold) {
        const auto distance = targetSampleBase - mVisualAudioSampleBase;
        auto chunkCount = distance / chunkFrameCount;
        if (distance % chunkFrameCount >= (chunkFrameCount + 1) / 2)
            ++chunkCount;
        mVisualAudioSampleBase += std::max<uint64_t>(chunkCount, 1)
            * chunkFrameCount;
    } else {
        mVisualAudioSampleBase = nextSampleBase;
    }
    return mVisualAudioSampleBase;
}

void RenderSessionBase::prepareSoundBuffer(Bindings &bindings,
    ItemId callItemId, int chunkIndex, BufferBase &buffer) const
{
    const auto sampleBase = mAudioSampleBase + chunkIndex * mAudioChunkSize;
    const auto header = SoundBufferHeader{
        .sampleBaseLow = static_cast<uint32_t>(sampleBase),
        .sampleBaseHigh = static_cast<uint32_t>(sampleBase >> 32),
        .sampleRate = static_cast<uint32_t>(mAudioSampleRate),
        .frameCount = static_cast<uint32_t>(mAudioChunkSize),
    };
    auto &data = buffer.writableData();
    std::memcpy(data.data(), &header, sizeof(header));

    const auto name = QString::fromLatin1(SoundBufferBindingName);
    bindings.buffers[name] =
        BufferBinding{ callItemId, name, &buffer, 0 };
}

QByteArray RenderSessionBase::getSoundBufferData(const BufferBase &buffer) const
{
    return buffer.data().mid(sizeof(SoundBufferHeader));
}

void RenderSessionBase::writeAudioBuffers(
    std::vector<std::pair<SoundBufferKey, QByteArray>> soundBuffers)
{
    Q_ASSERT(onMainThread());
    if (mAudioChunkCount > 0) {
        auto batches = QMap<ItemId, QByteArray>{ };
        for (auto &[key, samples] : soundBuffers)
            batches[key.first].append(samples);
        const auto requestedByteCount = mMediaFrameWriter->audioFrameCount() * 2
            * sizeof(float);
        for (auto &samples : batches) {
            samples.truncate(requestedByteCount);
            mMediaFrameWriter->writeAudio(std::move(samples), 100);
        }
        mSessionModelCopy.forEachItem<Texture>([&](const Texture &texture) {
            if (!isAudioSource(texture.sourceType))
                return;

            const auto width = previewTexture(texture).width;
            const auto source = MediaSource{ texture.fileName,
                texture.sourceType, texture.target, QSize(width, 1) };
            auto samples = Singletons::mediaManager().audioSamples(source,
                mMediaFrameWriter->audioSampleBase(),
                mMediaFrameWriter->audioFrameCount());
            if (!samples.isEmpty()) {
                const auto volume = std::clamp(texture.audioVolume, 0, 100);
                mMediaFrameWriter->writeAudio(std::move(samples), volume);
            }
        });
    }
    mMediaFrameWriter->endFrame();
}

void RenderSessionBase::configure()
{
    Q_ASSERT(!onMainThread());

    if (mEvaluationType == EvaluationType::Reset) {
        mScriptSession.reset(new ScriptSession(this));
    } else {
        mScriptSession->resetMessages();
    }

    if (mItemsChanged || mEvaluationType == EvaluationType::Reset)
        mProperties.histories.clear();
    for (auto &history : mProperties.histories)
        history.beginEvaluation();
    mScriptSession->beginSessionUpdate(mModifiedItems);
    const auto endSessionUpdate = qScopeGuard(
        [this]() { mScriptSession->endSessionUpdate(); });
    auto &scriptEngine = mScriptSession->engine();
    scriptEngine.beginEvaluation();
    scriptEngine.setGlobal(QStringLiteral("iteration"), QJSValue(0));

    if (mEvaluationType == EvaluationType::Reset)
        scriptEngine.loadSessionLibraries(session().libraries, session().id);

    // Scripts can edit or remove later items. Snapshot only their IDs.
    auto scripts = QList<ItemId>();
    mSessionModelCopy.forEachItem<Script>([&](const Script &script) {
        if (shouldExecute(script.executeOn, mEvaluationType))
            scripts.append(script.id);
    });
    for (auto id : std::as_const(scripts)) {
        const auto script = mSessionModelCopy.findItem<Script>(id);
        auto source = QString();
        if (script && Singletons::fileCache().getSource(script->fileName, &source))
            scriptEngine.evaluateScript(source, script->fileName, id);
    }

    auto plan = planCalls(mSessionModelCopy, mEvaluationType,
        mAudioChunkCount > 0, mUsedItems, mMessages);
    mCallGroups = std::move(plan.groups);
    mBindingSets = std::move(plan.bindingSets);

    if (mItemsChanged || mEvaluationType == EvaluationType::Reset) {
        auto expressions = QStringList();
        mSessionModelCopy.forEachItem<Binding>([&](const Binding &binding) {
            if (binding.bindingType == Binding::BindingType::Uniform)
                expressions.append(binding.values);
        });
        scriptEngine.prepareExpressions(expressions);
    }
    scriptEngine.pushUniformScope();
}

void RenderSessionBase::configured()
{
    Q_ASSERT(onMainThread());
    if (mScriptSession && Singletons::synchronizeLogic().applySessionUpdates(
            *mScriptSession, mSessionModelCopy))
        mItemsChanged = true;
}

void RenderSessionBase::finish()
{
    Q_ASSERT(onMainThread());
    Singletons::fileCache().releaseVideoFrames();

    if (mEvaluationType == EvaluationType::Reset) {
        mLastResetMessages.clear();
        for (const auto &message : std::as_const(mMessages))
            if (getMessageSeverity(*message) != MessageSeverity::Info)
                mLastResetMessages += message;
    }
    QMutexLocker lock{ &mUsedItemsCopyMutex };
    mUsedItemsCopy = mUsedItems;

    MessageList::endUpdate();
}

void RenderSessionBase::release()
{
    if (mScriptSession)
        mScriptSession->resetEngine();
}

const Session &RenderSessionBase::session() const
{
    return mSessionModelCopy.sessionItem();
}

QSet<ItemId> RenderSessionBase::usedItems() const
{
    QMutexLocker lock{ &mUsedItemsCopyMutex };
    return mUsedItemsCopy;
}

bool RenderSessionBase::usesMouseState() const
{
    return (mScriptSession && mScriptSession->usesMouseState());
}

bool RenderSessionBase::usesKeyboardState() const
{
    return (mScriptSession && mScriptSession->usesKeyboardState());
}

bool RenderSessionBase::usesViewportSize(const QString &fileName) const
{
    return (mScriptSession && mScriptSession->usesViewportSize(fileName));
}

int RenderSessionBase::getBufferSize(const Buffer &buffer)
{
    const auto size = bufferSize(buffer,
        [this](const Block &block) { return blockLayout(block); });
    if (size > std::numeric_limits<int>::max()) {
        mMessages.insert(buffer.id, MessageType::RenderingFailed,
            QStringLiteral("Buffer size exceeds the supported range"));
        return 1;
    }
    return static_cast<int>(size);
}

std::array<int, 3> TextureLayout::evaluateSize(const Texture &texture,
    ScriptEngine &engine, int axis)
{
    const auto kind = getKind(texture);
    const auto dimension = [&](const QString &expression) {
        return std::max(1, engine.evaluateLayoutValue(expression, texture.id));
    };
    const auto width = axis < 0 || axis == 0 || (axis == 1 && kind.cubeMap)
        ? dimension(texture.width) : 1;
    const auto height = kind.cubeMap ? width
        : (axis < 0 || axis == 1) && kind.dimensions >= 2
        ? dimension(texture.height) : 1;
    const auto depth = (axis < 0 || axis == 2) && kind.dimensions >= 3
        ? dimension(texture.depth) : 1;
    return { width, height, depth };
}

int TextureLayout::evaluateLevels(const Texture &texture, ScriptEngine &engine,
    int maximum)
{
    if (texture.levels.trimmed().isEmpty())
        return -1; // Resolve automatic levels from the source image.
    const auto count = engine.evaluateLayoutValue(texture.levels, texture.id);
    if (count < 0 || count > maximum)
        return 0; // Report the invalid request when creating the texture.
    return count ? count : maximum;
}

size_t RenderSessionBase::timeQueryCount() const
{
    return mInspector ? mInspector->queries.size() : 0;
}

void RenderSessionBase::setTimeQueryResult(size_t index, double seconds)
{
    const auto id = mInspector->queries.at(index);
    mInspector->calls[id - 1].duration = seconds;
}

namespace {
    BlockLayout evaluate(const Block &block, ScriptEngine &engine)
    {
        const auto guard = engine.beginSettingFirstError(block.id);
        return { engine.evaluateLayoutValue(block.offset, block.id),
            engine.evaluateLayoutValue(block.rowCount, block.id) };
    }

    TextureLayout evaluate(const Texture &texture, ScriptEngine &engine)
    {
        const auto guard = engine.beginSettingFirstError(texture.id);
        const auto [w, h, d] = TextureLayout::evaluateSize(texture, engine);
        const auto layers = getKind(texture).array
            ? std::max(1, engine.evaluateLayoutValue(texture.layers, texture.id)) : 1;
        const auto maximum = TextureData::maximumLevels(texture.target,
            texture.samples, w, h, d);
        return { w, h, d, layers,
            TextureLayout::evaluateLevels(texture, engine, maximum) };
    }

    TargetLayout evaluate(const Target &target, ScriptEngine &engine)
    {
        const auto guard = engine.beginSettingFirstError(target.id);
        return { engine.evaluateInt(target.defaultWidth, target.id),
            engine.evaluateInt(target.defaultHeight, target.id),
            engine.evaluateInt(target.defaultLayers, target.id) };
    }

    template <typename T, typename Layout>
    Layout resolve(const T &item, ScriptEngine &engine,
        QHash<ItemId, Layout> &layouts)
    {
        const auto it = layouts.constFind(item.id);
        if (it != layouts.cend())
            return it.value();
        return *layouts.insert(item.id, evaluate(item, engine));
    }
} // namespace

bool RenderSessionBase::prepareCommandQueue()
{
    // Building the queue discovers the resources it needs. On subsequent
    // evaluations only revisit those resources, after all Scripts have run.
    mScriptSession->engine().beginResourceLayout();
    const auto previous = std::exchange(mProperties.layouts, {});
    if (mItemsChanged || mEvaluationType == EvaluationType::Reset)
        return true;

    for (const auto [id, layout] : previous.blocks.asKeyValueRange())
        if (const auto block = mSessionModelCopy.findItem<Block>(id))
            blockLayout(*block);
    for (const auto [id, layout] : previous.textures.asKeyValueRange())
        if (const auto texture = mSessionModelCopy.findItem<Texture>(id))
            textureLayout(*texture);
    for (const auto [id, layout] : previous.targets.asKeyValueRange())
        if (const auto target = mSessionModelCopy.findItem<Target>(id))
            targetLayout(*target);
    return mProperties.layouts != previous;
}

BlockLayout RenderSessionBase::blockLayout(const Block &block)
{
    return resolve(block, mScriptSession->engine(), mProperties.layouts.blocks);
}

TextureLayout RenderSessionBase::textureLayout(const Texture &texture)
{
    return resolve(texture, mScriptSession->engine(), mProperties.layouts.textures);
}

TargetLayout RenderSessionBase::targetLayout(const Target &target)
{
    return resolve(target, mScriptSession->engine(), mProperties.layouts.targets);
}

Target::FrontFace RenderSessionBase::frontFace(const Target &target) const
{
    const auto &settings = session();
    const auto flipped = (settings.renderer != Session::Renderer::OpenGL
        && settings.flipViewport);
    if (settings.reverseWinding == flipped)
        return target.frontFace;
    using Face = Target::FrontFace;
    return target.frontFace == Face::CW ? Face::CCW : Face::CW;
}

BlockLayout RenderSessionBase::previewBlock(const Block &block)
{
    if (!mScriptSession)
        return evaluate(block, Singletons::defaultScriptEngine());
    auto result = BlockLayout{};
    dispatchToRenderThread(
        [&]() { result = evaluate(block, mScriptSession->engine()); });
    return result;
}

TextureLayout RenderSessionBase::previewTexture(const Texture &texture)
{
    if (!mScriptSession)
        return evaluate(texture, Singletons::defaultScriptEngine());
    auto result = TextureLayout{};
    dispatchToRenderThread(
        [&]() { result = evaluate(texture, mScriptSession->engine()); });
    return result;
}
