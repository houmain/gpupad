#pragma once

#if defined(MULTIMEDIA_ENABLED)

#  include "MediaSource.h"
#  include <QObject>
#  include <QVideoFrame>
#  include <chrono>

class TextureData;

class MediaStream : public QObject
{
    Q_OBJECT
public:
    explicit MediaStream(MediaSource source, QObject *parent = nullptr);

    const MediaSource &source() const { return mSource; }
    const QString &fileName() const { return mSource.fileName; }
    bool isReady() const { return mReady; }
    virtual void seek(std::chrono::milliseconds targetTime) = 0;

Q_SIGNALS:
    void loadingFinished();

protected:
    bool hasFrame() const { return mCurrentFrame.isValid(); }
    void presentFrame(const QVideoFrame &frame);
    void presentTexture(TextureData texture);
    void finishLoading();
    void startLoading() { mReady = false; }

private:
    MediaSource mSource;
    QVideoFrame mCurrentFrame;
    QMetaObject::Connection mFirstFrame;
    bool mReady{ };
};

#endif // defined(MULTIMEDIA_ENABLED)
