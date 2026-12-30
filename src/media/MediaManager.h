#pragma once

#include "MediaSource.h"
#include <QByteArray>
#include <QObject>
#include <QSet>
#include <cstdint>
#include <map>
#include <chrono>
#include <memory>

class MediaStream;
class DecodedAudio;

class MediaManager : public QObject
{
    Q_OBJECT
public:
    explicit MediaManager(QObject *parent = nullptr);
    MediaManager(const MediaManager &) = delete;
    MediaManager &operator=(const MediaManager &) = delete;
    ~MediaManager();

    void unloadAll();
    void unloadFile(const QString &fileName);
    void seek(double time);
    void pause();
    void handleMediaRequested(MediaSource source);
    bool prepareMediaSources(bool itemsChanged);
    void prepareAudioFrame(uint64_t sampleBase);
    QByteArray audioSamples(const MediaSource &source, uint64_t sampleBase,
        int frameCount) const;
    bool hasAudio() const;

Q_SIGNALS:
    void mediaSourcesReady();

private:
    void handleStreamReady(MediaStream *stream);
    MediaStream *addMediaStreamOnce(MediaSource source);
    void seekToTargetTime();

    QSet<MediaStream *> mPendingSources;
    std::map<MediaSource, std::unique_ptr<MediaStream>> mMediaStreams;
    std::map<std::pair<QString, int>, std::shared_ptr<DecodedAudio>> mDecodedAudio;
    std::chrono::milliseconds mTargetTime{ };
    bool mHasAudio{};
};
