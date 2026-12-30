#include "MediaStream.h"

#if defined(MULTIMEDIA_ENABLED)

#  include "FileCache.h"
#  include "Singletons.h"
#  include "TextureData.h"
#  include <utility>

MediaStream::MediaStream(MediaSource source, QObject *parent)
    : QObject(parent)
    , mSource(std::move(source))
{
}

void MediaStream::presentFrame(const QVideoFrame &frame)
{
    Q_ASSERT(onMainThread());
    if (!frame.isValid() || mCurrentFrame == frame)
        return;
    if (!hasFrame() && !isReady()) {
        // The decoder delivers a frame before the background loader has
        // converted it into a texture that can be sampled.
        mFirstFrame = connect(&Singletons::fileCache(),
            &FileCache::videoFrameChanged, this, [this](const QString &fileName) {
                if (fileName == mSource.fileName)
                    finishLoading();
            });
    }
    mCurrentFrame = frame;
    Singletons::fileCache().updateMediaTexture(mSource, frame);
}

void MediaStream::presentTexture(TextureData texture)
{
    Q_ASSERT(onMainThread());
    Q_ASSERT(!texture.isNull());
    Singletons::fileCache().updateMediaTexture(mSource, std::move(texture));
    finishLoading();
}

void MediaStream::finishLoading()
{
    if (std::exchange(mReady, true))
        return;
    disconnect(mFirstFrame);
    Q_EMIT loadingFinished();
}

#endif // defined(MULTIMEDIA_ENABLED)
