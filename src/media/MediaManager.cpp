
#include "MediaManager.h"
#include "FileCache.h"
#include "Singletons.h"
#include "VideoPlayer.h"
#include "Camera.h"
#include "AudioSamples.h"
#include "AudioSpectrum.h"
#include "AudioStream.h"
#include "DecodedAudio.h"
#include "FileDialog.h"
#include "editors/EditorManager.h"
#include "scripting/ScriptEngine.h"
#include "session/SessionModel.h"
#include <algorithm>
#include <set>

namespace {
    std::optional<MediaSource> getMediaSource(const Texture &texture)
    {
        if (texture.sourceType == Texture::SourceType::NoSource
            || FileDialog::isEmptyOrUntitled(texture.fileName))
            return std::nullopt;

        if (texture.sourceType == Texture::SourceType::Video)
            return MediaSource{ texture.fileName, texture.sourceType };

        const auto width = std::max(1,
            Singletons::defaultScriptEngine().evaluateInt(texture.width,
                texture.id));
        return MediaSource{
            texture.fileName,
            texture.sourceType,
            texture.target,
            QSize(width, 1),
        };
    }
} // namespace

MediaManager::MediaManager(QObject *parent) : QObject(parent) { }

MediaManager::~MediaManager() = default;

#if defined(MULTIMEDIA_ENABLED)

void MediaManager::unloadAll()
{
    Q_ASSERT(onMainThread());
    mMediaStreams.clear();
    mDecodedAudio.clear();
    mHasAudio = false;
}

void MediaManager::unloadFile(const QString &fileName)
{
    Q_ASSERT(onMainThread());
    std::erase_if(mMediaStreams,
        [&](const auto &entry) { return entry.first.fileName == fileName; });
    std::erase_if(mDecodedAudio,
        [&](const auto &entry) { return entry.first.first == fileName; });
}

MediaStream *MediaManager::addMediaStreamOnce(MediaSource source)
{
    Q_ASSERT(onMainThread());
    auto it = mMediaStreams.find(source);
    if (it != mMediaStreams.end())
        return it->second.get();

    auto mediaStream = std::unique_ptr<MediaStream>{ };
    if (source.type == Texture::SourceType::AudioSpectrum) {
        mediaStream = std::make_unique<AudioSpectrum>(source);
    } else if (source.type == Texture::SourceType::AudioSamples) {
        mediaStream = std::make_unique<AudioSamples>(source);
    } else if (FileDialog::isCameraFileName(source.fileName)) {
        mediaStream = std::make_unique<Camera>(source);
    } else {
        mediaStream = std::make_unique<VideoPlayer>(source);
    }
    auto stream = mediaStream.get();
    const auto finished = [this, stream] { handleStreamReady(stream); };
    connect(stream, &MediaStream::loadingFinished, this, finished);
    connect(stream, &QObject::destroyed, this, finished);

    mediaStream->seek(mTargetTime);

    it = mMediaStreams.emplace(std::move(source), std::move(mediaStream)).first;
    return it->second.get();
}

void MediaManager::handleMediaRequested(MediaSource source)
{
    addMediaStreamOnce(source);
}

bool MediaManager::prepareMediaSources(bool itemsChanged)
{
    Q_ASSERT(onMainThread());
    const auto &session = Singletons::sessionModel();
    const auto sampleRate = std::max(1, session.sessionItem().audioSampleRate);
    auto used = std::set<MediaSource>();
    mHasAudio = false;
    session.forEachItem<Texture>([&](const Texture &texture) {
        const auto source = getMediaSource(texture);
        if (!source)
            return;
        if (itemsChanged && !used.insert(*source).second)
            return;
        if (source->type == Texture::SourceType::Video
            && FileDialog::isCameraFileName(source->fileName))
            return;

        auto stream = addMediaStreamOnce(*source);
        if (auto audioStream = qobject_cast<AudioStream *>(stream)) {
            mHasAudio = true;
            auto &audio = mDecodedAudio[{ source->fileName, sampleRate }];
            if (!audio)
                audio = std::make_shared<DecodedAudio>(source->fileName, sampleRate);
            audioStream->setDecodedAudio(audio);
        }
        if (!stream->isReady())
            mPendingSources.insert(stream);
    });
    if (itemsChanged) {
        std::erase_if(mMediaStreams, [&](const auto &entry) {
            const auto &source = entry.first;
            if (used.contains(source) || (source.type == Texture::SourceType::Video
                    && Singletons::editorManager().getTextureEditor(source.fileName)))
                return false;
            Singletons::fileCache().invalidateMedia(source);
            return true;
        });
        std::erase_if(mDecodedAudio,
            [](const auto &entry) { return entry.second.use_count() == 1; });
    }
    return mPendingSources.isEmpty();
}

void MediaManager::prepareAudioFrame(uint64_t sampleBase)
{
    Q_ASSERT(onMainThread());
    for (const auto &entry : mMediaStreams) {
        const auto &mediaStream = entry.second;
        if (!mediaStream->isReady())
            continue;
        if (auto audioStream = qobject_cast<AudioStream *>(mediaStream.get()))
            audioStream->publishFrame(sampleBase);
    }
}

void MediaManager::handleStreamReady(MediaStream *stream)
{
    Q_ASSERT(onMainThread());
    if (mPendingSources.remove(stream) && mPendingSources.isEmpty())
        Q_EMIT mediaSourcesReady();
}

void MediaManager::seekToTargetTime()
{
    for (const auto &[source, mediaStream] : mMediaStreams)
        mediaStream->seek(mTargetTime);
}

void MediaManager::seek(double time)
{
    Q_ASSERT(onMainThread());
    const auto targetTime =
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::duration<double>(time));
    if (mTargetTime == targetTime)
        return;
    mTargetTime = targetTime;
    seekToTargetTime();
}

void MediaManager::pause()
{
    Q_ASSERT(onMainThread());
    seekToTargetTime();
}

QByteArray MediaManager::audioSamples(const MediaSource &source,
    uint64_t sampleBase, int frameCount) const
{
    Q_ASSERT(onMainThread());
    const auto it = mMediaStreams.find(source);
    if (it == mMediaStreams.end() || !it->second->isReady())
        return { };
    const auto audioStream = qobject_cast<AudioStream *>(it->second.get());
    return (audioStream ? audioStream->samples(sampleBase, frameCount)
                        : QByteArray{ });
}

bool MediaManager::hasAudio() const
{
    Q_ASSERT(onMainThread());
    return mHasAudio;
}

#else // !defined(MULTIMEDIA_ENABLED)

class MediaStream
{
};

void MediaManager::unloadAll() { }
void MediaManager::unloadFile(const QString &fileName) { }
void MediaManager::handleMediaRequested(MediaSource) { }
bool MediaManager::prepareMediaSources(bool itemsChanged)
{
    return true;
}
void MediaManager::prepareAudioFrame(uint64_t) { }
void MediaManager::seek(double time) { }
void MediaManager::pause() { }
QByteArray MediaManager::audioSamples(const MediaSource &, uint64_t, int) const
{
    return { };
}
bool MediaManager::hasAudio() const
{
    return false;
}
#endif // !defined(MULTIMEDIA_ENABLED)
