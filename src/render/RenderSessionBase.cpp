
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

    if (mScriptSession) {
        mScriptSession->update();
    } else {
        mEvaluationType = EvaluationType::Reset;
    }
    if (mItemsChanged || mEvaluationType == EvaluationType::Reset) {
        mUsedItems.clear();
        mSessionModelCopy = Singletons::sessionModel();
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

            auto width = 0, height = 0, depth = 0, layers = 0;
            evaluateTextureProperties(texture, &width, &height, &depth,
                &layers);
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
        BufferBinding{ callItemId, name, &buffer, 0, "", "", 0 };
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

            auto width = 0, height = 0, depth = 0, layers = 0;
            evaluateTextureProperties(texture, &width, &height, &depth,
                &layers);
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

    mScriptSession->beginSessionUpdate(mModifiedItems);
    const auto endSessionUpdate = qScopeGuard(
        [this]() { mScriptSession->endSessionUpdate(); });
    auto &scriptEngine = mScriptSession->engine();
    scriptEngine.beginEvaluation();
    scriptEngine.setGlobal(QStringLiteral("iteration"), QJSValue(0));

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
    auto size = 1;
    for (const Item *item : buffer.items) {
        const auto &block = *static_cast<const Block *>(item);
        auto offset = 0, rowCount = 0;
        evaluateBlockProperties(block, &offset, &rowCount);
        size = std::max(size, offset + rowCount * getBlockStride(block));
    }
    return size;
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

void RenderSessionBase::evaluateBlockProperties(const Block &block, int *offset,
    int *rowCount)
{
    const auto evaluate = [&](ScriptEngine &engine) {
        Q_ASSERT(offset && rowCount);
        const auto guard = engine.beginSettingFirstError(block.id);
        *offset = engine.evaluateInt(block.offset, block.id);
        *rowCount = engine.evaluateInt(block.rowCount, block.id);
    };
    if (mScriptSession)
        dispatchToRenderThread([&]() { evaluate(mScriptSession->engine()); });
    else
        evaluate(Singletons::defaultScriptEngine());
}

int RenderSessionBase::evaluateLevels(const Texture &texture)
{
    if (texture.levels.trimmed().isEmpty())
        return -1;
    return mScriptSession->engine().evaluateInt(texture.levels, texture.id);
}

void RenderSessionBase::evaluateTextureProperties(const Texture &texture,
    int *width, int *height, int *depth, int *layers)
{
    const auto evaluate = [&](ScriptEngine &engine) {
        Q_ASSERT(width && height && depth && layers);
        const auto guard = engine.beginSettingFirstError(texture.id);
        *width = engine.evaluateInt(texture.width, texture.id);
        *height = engine.evaluateInt(texture.height, texture.id);
        *depth = engine.evaluateInt(texture.depth, texture.id);
        *layers = engine.evaluateInt(texture.layers, texture.id);
    };
    if (mScriptSession)
        dispatchToRenderThread([&]() { evaluate(mScriptSession->engine()); });
    else
        evaluate(Singletons::defaultScriptEngine());
}

void RenderSessionBase::evaluateTargetProperties(const Target &target,
    int *width, int *height, int *layers)
{
    const auto evaluate = [&](ScriptEngine &engine) {
        Q_ASSERT(width && height && layers);
        const auto guard = engine.beginSettingFirstError(target.id);
        *width = engine.evaluateInt(target.defaultWidth, target.id);
        *height = engine.evaluateInt(target.defaultHeight, target.id);
        *layers = engine.evaluateInt(target.defaultLayers, target.id);
    };
    if (mScriptSession)
        dispatchToRenderThread([&]() { evaluate(mScriptSession->engine()); });
    else
        evaluate(Singletons::defaultScriptEngine());
}
