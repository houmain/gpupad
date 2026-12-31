#include "FileCache.h"
#include "Singletons.h"
#include "editors/EditorManager.h"
#include "editors/binary/BinaryEditor.h"
#include "editors/source/SourceEditor.h"
#include "editors/texture/TextureEditor.h"
#include "session/SessionModel.h"
#include "media/MediaManager.h"
#include <QTextStream>
#include <QThread>
#include <QThreadPool>

#if defined(MULTIMEDIA_ENABLED)
#  include <QVideoFrame>
#endif

namespace {
    const auto textureUpdateInterval = 5;
    const auto nonTextureUpdateInterval = 1000;

    void setUtf8Encoding(QTextStream &stream)
    {
        stream.setEncoding(QStringConverter::Utf8);
    }

    void setSystemEncoding(QTextStream &stream)
    {
        stream.setEncoding(QStringConverter::System);
    }

    qsizetype countUnprintable(const QString &string)
    {
        return std::count_if(string.constBegin(), string.constEnd(),
            [](QChar c) {
                const auto code = c.unicode();
                if (code == 0xFFFD
                    || (code < 31 && code != '\n' && code != '\r'
                        && code != '\t'))
                    return true;
                return false;
            });
    }

    bool loadSource(const QString &fileName, QString *source)
    {
        const auto detectEncodingSize = 1024 * 10;
        if (!source)
            return false;

        if (FileDialog::isEmptyOrUntitled(fileName)) {
            *source = "";
            return true;
        }
        QFile file(fileName);
        if (!file.open(QFile::ReadOnly | QFile::Text))
            return false;

        QTextStream stream(&file);
        setUtf8Encoding(stream);
        auto string = stream.read(detectEncodingSize);

        const auto unprintableUtf8 = countUnprintable(string);
        if (unprintableUtf8 > 0) {
            setSystemEncoding(stream);
            stream.seek(0);
            string = stream.read(detectEncodingSize);

            if (countUnprintable(string) > 0) {
                // allow up to 5 percent mojibake
                if (unprintableUtf8 * 20 > string.length())
                    return false;
                setUtf8Encoding(stream);
                stream.seek(0);
                string = stream.read(detectEncodingSize);
            }
        }

        *source = string + stream.readAll();
        return true;
    }

    bool loadTexture(const QString &fileName, TextureData *texture)
    {
        if (!texture || FileDialog::isEmptyOrUntitled(fileName))
            return false;

        auto file = TextureData();
        if (!file.load(fileName))
            return false;

        *texture = file;
        return true;
    }

    bool loadBinary(const QString &fileName, QByteArray *binary)
    {
        if (!binary || FileDialog::isEmptyOrUntitled(fileName))
            return false;

        QFile file(fileName);
        if (!file.open(QFile::ReadOnly))
            return false;
        *binary = file.readAll();
        return true;
    }
} // namespace

class FileCache::BackgroundLoader final : public QObject
{
    Q_OBJECT

public Q_SLOTS:
    void loadSource(const QString &fileName)
    {
        auto source = QString();
        if (::loadSource(fileName, &source))
            Q_EMIT sourceLoaded(fileName, std::move(source));
        else
            Q_EMIT loadingFailed(fileName);
    }

    void loadTexture(const QString &fileName)
    {
        auto texture = TextureData();
        if (::loadTexture(fileName, &texture))
            Q_EMIT textureLoaded(fileName, std::move(texture));
        else
            Q_EMIT loadingFailed(fileName);
    }

    void loadBinary(const QString &fileName)
    {
        auto binary = QByteArray();
        if (::loadBinary(fileName, &binary))
            Q_EMIT binaryLoaded(fileName, std::move(binary));
        else
            Q_EMIT loadingFailed(fileName);
    }

    void convertVideoFrame(MediaSource source, const QVideoFrame &frame)
    {
#if defined(MULTIMEDIA_ENABLED)
        mPendingVideoFrames[std::move(source)] = frame;
        QMetaObject::invokeMethod(
            this, [this]() { convertNextVideoFrame(); }, Qt::QueuedConnection);
#endif
    }

Q_SIGNALS:
    void sourceLoaded(const QString &fileName, QString source);
    void textureLoaded(const QString &fileName, TextureData texture);
    void binaryLoaded(const QString &fileName, QByteArray binary);
    void mediaTextureLoaded(MediaSource source, TextureData texture);
    void loadingFailed(const QString &fileName);

private:
#if defined(MULTIMEDIA_ENABLED)
    void convertNextVideoFrame()
    {
        if (mPendingVideoFrames.empty())
            return;

        const auto it = mPendingVideoFrames.begin();
        const auto source = it->first;
        const auto frame = it->second;
        mPendingVideoFrames.erase(it);

        auto texture = TextureData();
        if (texture.loadQImage(frame.toImage()))
            Q_EMIT mediaTextureLoaded(source, std::move(texture));

        QMetaObject::invokeMethod(
            this, [this]() { convertNextVideoFrame(); }, Qt::QueuedConnection);
    }

    std::map<MediaSource, QVideoFrame> mPendingVideoFrames;
#endif // defined(MULTIMEDIA_ENABLED)
};

FileCache::FileCache(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<TextureData>();
    qRegisterMetaType<MediaSource>();

    connect(&mFileSystemWatcher, &QFileSystemWatcher::fileChanged, this,
        &FileCache::handleFileSystemFileChanged);
    connect(&mUpdateFileSystemWatchesTimer, &QTimer::timeout, this,
        &FileCache::updateFileSystemWatches);
    mSynchronizeEditorsTimer.setSingleShot(true);
    connect(&mSynchronizeEditorsTimer, &QTimer::timeout, this,
        &FileCache::synchronizeEditors);

    auto backgroundLoader = new BackgroundLoader();
    connect(this, &FileCache::reloadSource, backgroundLoader,
        &BackgroundLoader::loadSource);
    connect(this, &FileCache::reloadTexture, backgroundLoader,
        &BackgroundLoader::loadTexture);
    connect(this, &FileCache::reloadBinary, backgroundLoader,
        &BackgroundLoader::loadBinary);
    connect(this, &FileCache::convertVideoFrame, backgroundLoader,
        &BackgroundLoader::convertVideoFrame);

    connect(backgroundLoader, &BackgroundLoader::sourceLoaded, this,
        &FileCache::handleSourceReloaded);
    connect(backgroundLoader, &BackgroundLoader::textureLoaded, this,
        &FileCache::handleTextureReloaded);
    connect(backgroundLoader, &BackgroundLoader::mediaTextureLoaded, this,
        &FileCache::handleMediaTextureLoaded);
    connect(backgroundLoader, &BackgroundLoader::binaryLoaded, this,
        &FileCache::handleBinaryReloaded);
    connect(backgroundLoader, &BackgroundLoader::loadingFailed, this,
        &FileCache::handleReloadingFailed);

    connect(&mBackgroundLoaderThread, &QThread::finished, backgroundLoader,
        &QObject::deleteLater);

    mBackgroundLoaderThread.start();
    backgroundLoader->moveToThread(&mBackgroundLoaderThread);

    mUpdateFileSystemWatchesTimer.setInterval(textureUpdateInterval);
    mUpdateFileSystemWatchesTimer.setSingleShot(false);
    mUpdateFileSystemWatchesTimer.start();
}

FileCache::~FileCache()
{
    mBackgroundLoaderThread.quit();
    mBackgroundLoaderThread.wait();
}

void FileCache::unloadAll()
{
    QMutexLocker lock(&mMutex);
    ++mInvalidation;
    mSources.clear();
    mTextures.clear();
    mBinaries.clear();
    mFileSystemWatchesToAdd.clear();
    mEditorFilesChanged.clear();
    mCachedFilesChanged.clear();
}

void FileCache::invalidateFile(const QString &fileName)
{
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    QMutexLocker lock(&mMutex);
    purgeFile(fileName);
}

void FileCache::invalidateMedia(const MediaSource &source)
{
    Q_ASSERT(onMainThread());
    QMutexLocker lock(&mMutex);
    ++mInvalidation;
    mTextures.erase(source);
}

void FileCache::handleEditorFileChanged(const QString &fileName,
    bool emitFileChanged)
{
    Q_ASSERT(onMainThread());
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    if (mUpdatingEditorFile == fileName)
        return;

    QMutexLocker lock(&mMutex);
    mCachedFilesChanged.remove(fileName);
    mEditorFilesChanged.insert(fileName);
    lock.unlock();
    if (emitFileChanged)
        Q_EMIT fileChanged(fileName);
}

void FileCache::handleEditorSave(const QString &fileName)
{
    Q_ASSERT(onMainThread());
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    QMutexLocker lock(&mMutex);
    updateFromEditor(fileName);
    mCachedFilesChanged.remove(fileName);
    mEditorFilesChanged.remove(fileName);
    mEditorSaveAdvertised.insert(fileName);
}

void FileCache::setSessionFileWatch(const QString &fileName)
{
    Q_ASSERT(onMainThread());
    Q_ASSERT(isNativeCanonicalFilePath(fileName));

    QMutexLocker lock(&mMutex);
    if (mSessionFileWatch == fileName)
        return;

    if (!mSessionFileWatch.isEmpty()) {
        mFileSystemWatchesToAdd.remove(mSessionFileWatch);
        mFileSystemWatcher.removePath(mSessionFileWatch);
    }

    mSessionFileWatch = fileName;
    addFileSystemWatch(mSessionFileWatch);
}

bool FileCache::updateFromEditor(const QString &fileName)
{
    auto &editorManager = Singletons::editorManager();
    if (auto editor = editorManager.getSourceEditor(fileName)) {
        mSources[fileName] = editor->source();
        return true;
    }
    if (auto editor = editorManager.getBinaryEditor(fileName)) {
        mBinaries[fileName] = editor->data();
        return true;
    }
    if (auto editor = editorManager.getTextureEditor(fileName)) {
        // do not update with empty texture
        if (FileDialog::isUntitled(fileName) && editor->isRaw())
            return false;

        const auto &texture = editor->texture();
        mTextures[fileName] = texture;
        return true;
    }
    return false;
}

void FileCache::markCachedFileChanged(const QString &fileName,
    CachedDataType dataType)
{
    mEditorFilesChanged.remove(fileName);
    mCachedFilesChanged[fileName] = dataType;

    // UI scripts can change only file contents, leaving no evaluation pending.
    // Batch their writes until control returns to the event loop.
    if (onMainThread())
        mSynchronizeEditorsTimer.start(0);
}

void FileCache::synchronizeEditors()
{
    Q_ASSERT(onMainThread());
    mSynchronizeEditorsTimer.stop();

    auto cachedFilesChanged = QMap<QString, CachedDataType>{ };
    {
        QMutexLocker lock(&mMutex);
        for (const auto &fileName : std::as_const(mEditorFilesChanged))
            if (!updateFromEditor(fileName))
                purgeFile(fileName);
        mEditorFilesChanged.clear();
        cachedFilesChanged.swap(mCachedFilesChanged);
    }

    for (auto it = cachedFilesChanged.cbegin(); it != cachedFilesChanged.cend();
        ++it)
        updateEditorFromCache(it.key(), it.value());
}

void FileCache::updateEditorFromCache(const QString &fileName,
    CachedDataType dataType)
{
    Q_ASSERT(onMainThread());

    auto source = QString{ };
    auto texture = TextureData{ };
    auto binary = QByteArray{ };
    {
        QMutexLocker lock(&mMutex);
        switch (dataType) {
        case CachedDataType::Source:
            if (!mSources.contains(fileName))
                return;
            source = mSources.value(fileName);
            break;
        case CachedDataType::Texture: {
            const auto it = mTextures.find(fileName);
            if (it == mTextures.end())
                return;
            texture = it->second;
            break;
        }
        case CachedDataType::Binary:
            if (!mBinaries.contains(fileName))
                return;
            binary = mBinaries.value(fileName);
            break;
        }
    }

    Q_ASSERT(mUpdatingEditorFile.isEmpty());
    mUpdatingEditorFile = fileName;
    auto &editorManager = Singletons::editorManager();
    switch (dataType) {
    case CachedDataType::Source:
        if (auto editor = (FileDialog::isUntitled(fileName)
                    ? editorManager.getSourceEditor(fileName)
                    : editorManager.openSourceEditor(fileName, true))) {
            editor->replace(std::move(source), false);
            editor->setModified();
        }
        break;
    case CachedDataType::Texture:
        if (auto editor = (FileDialog::isUntitled(fileName)
                    ? editorManager.getTextureEditor(fileName)
                    : editorManager.openTextureEditor(fileName, true))) {
            editor->replace(std::move(texture), false);
            editor->setModified();
        }
        break;
    case CachedDataType::Binary:
        if (auto editor = (FileDialog::isUntitled(fileName)
                    ? editorManager.getBinaryEditor(fileName)
                    : editorManager.openBinaryEditor(fileName, true))) {
            editor->replace(std::move(binary), false);
            editor->setModified();
        }
        break;
    }
    mUpdatingEditorFile.clear();

    Q_EMIT fileChanged(fileName);
}

bool FileCache::getSource(const QString &fileName, QString *source) const
{
    Q_ASSERT(source);
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    QMutexLocker lock(&mMutex);

    if (mSources.contains(fileName)) {
        *source = mSources[fileName];
        return true;
    }

    addFileSystemWatch(fileName);
    if (!loadSource(fileName, source))
        return false;
    mSources[fileName] = *source;
    return true;
}

bool FileCache::getTexture(const QString &fileName, TextureData *texture) const
{
    const auto type = (FileDialog::isMediaFileName(fileName)
            ? Texture::SourceType::Video
            : Texture::SourceType::NoSource);
    return getTexture(MediaSource{ fileName, type }, texture);
}

bool FileCache::getTexture(const MediaSource &source,
    TextureData *texture) const
{
    Q_ASSERT(texture);
    Q_ASSERT(isNativeCanonicalFilePath(source.fileName));
    QMutexLocker lock(&mMutex);

    const auto &fileName = source.fileName;
    auto it = mTextures.find(source);
    if (it == mTextures.end()) {
        addFileSystemWatch(fileName);
        auto data = TextureData{};
        if (source.type != Texture::SourceType::NoSource
            && !FileDialog::isEmptyOrUntitled(fileName)) {
            // Video dimensions are unknown until the first decoded frame.
            if (isAudioSource(source.type)) {
                auto item = Texture();
                item.sourceType = source.type;
                initializeTextureSource(item);
                data.create(source.target, item.format, source.width,
                    source.height, 1, 1);
                data.clear();
            }
            Q_EMIT mediaRequested(source);
        } else if (!loadTexture(fileName, &data)) {
            return false;
        }
        it = mTextures.emplace(source, std::move(data)).first;
    }

    // A decoded frame can arrive between GenerateMipmaps and a draw.
    // Keep the first frame read by the renderer until the evaluation ends.
    if (source.type == Texture::SourceType::Video && !onMainThread())
        *texture = mRenderVideoFrames.try_emplace(fileName, it->second)
                       .first->second;
    else
        *texture = it->second;
    return true;
}

void FileCache::releaseVideoFrames()
{
    QMutexLocker lock(&mMutex);
    mRenderVideoFrames.clear();
}

void FileCache::updateSource(const QString &fileName, QString source)
{
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    QMutexLocker lock(&mMutex);
    addFileSystemWatch(fileName);
    if (mSources.contains(fileName) && mSources.value(fileName) == source
        && !mEditorFilesChanged.contains(fileName))
        return;

    mSources[fileName] = std::move(source);
    markCachedFileChanged(fileName, CachedDataType::Source);
}

void FileCache::updateTexture(const QString &fileName, TextureData texture)
{
    Q_ASSERT(!texture.isNull());
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    QMutexLocker lock(&mMutex);
    addFileSystemWatch(fileName);
    const auto it = mTextures.find(fileName);
    if (it != mTextures.end() && it->second == texture
        && !mEditorFilesChanged.contains(fileName))
        return;

    mTextures[fileName] = std::move(texture);
    markCachedFileChanged(fileName, CachedDataType::Texture);
}

void FileCache::updateMediaTexture(const MediaSource &source,
    const QVideoFrame &frame)
{
    Q_EMIT convertVideoFrame(source, frame, QPrivateSignal());
}

void FileCache::updateMediaTexture(const MediaSource &source,
    TextureData texture)
{
    handleMediaTextureLoaded(source, std::move(texture));
}

void FileCache::updateBinary(const QString &fileName, QByteArray binary)
{
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    QMutexLocker lock(&mMutex);
    addFileSystemWatch(fileName);
    if (mBinaries.contains(fileName) && mBinaries.value(fileName) == binary
        && !mEditorFilesChanged.contains(fileName))
        return;

    mBinaries[fileName] = std::move(binary);
    markCachedFileChanged(fileName, CachedDataType::Binary);
}

void FileCache::updateBinaryRange(const QString &fileName, int offset,
    const QByteArray &range)
{
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    Q_ASSERT(offset >= 0);
    if (offset < 0)
        return;

    if (range.isEmpty())
        return;

    auto data = QByteArray();
    getBinary(fileName, &data);

    QMutexLocker lock(&mMutex);
    if (const auto it = mBinaries.constFind(fileName); it != mBinaries.cend())
        data = *it;

    if (offset == 0 && range.size() >= data.size()) {
        if (data == range)
            return;
        data = range;
    } else {
        if (data.size() >= range.size() + offset
            && !std::memcmp(data.constData() + offset, range.constData(),
                range.size()))
            return;

        if (offset + range.size() > data.size())
            data.resize(offset + range.size(), '\0');
        std::memcpy(data.data() + offset, range.constData(), range.size());
    }

    mBinaries[fileName] = std::move(data);
    markCachedFileChanged(fileName, CachedDataType::Binary);
}

bool FileCache::getBinary(const QString &fileName, QByteArray *binary) const
{
    Q_ASSERT(binary);
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    QMutexLocker lock(&mMutex);

    if (mBinaries.contains(fileName)) {
        *binary = mBinaries[fileName];
        return true;
    }

    addFileSystemWatch(fileName);
    if (!loadBinary(fileName, binary))
        return false;
    mBinaries[fileName] = *binary;
    return true;
}

void FileCache::prefetch(const QSet<QString> &textures,
    const QSet<QString> &binaries)
{
    // Bound the number of simultaneous decodes and their temporary storage.
    auto pool = QThreadPool();
    pool.setMaxThreadCount(std::min(pool.maxThreadCount(), 8));
    QMutexLocker lock(&mMutex);
    const auto schedule = [&]<typename T>(const QSet<QString> &files,
                              auto &cache, bool (*load)(const QString &, T *)) {
        for (const auto &fileName : files) {
            if (FileDialog::isEmptyOrUntitled(fileName)
                || cache.contains(fileName) || mEditorFilesChanged.contains(fileName))
                continue;

            addFileSystemWatch(fileName);
            pool.start([this, &cache, fileName, load, revision = mInvalidation] {
                auto data = T();
                if (!load(fileName, &data))
                    return; // Normal access reports errors in the item's context.

                QMutexLocker lock(&mMutex);
                // Edits, reloads and invalidations during I/O take precedence.
                if (revision == mInvalidation && !cache.contains(fileName)
                    && !mEditorFilesChanged.contains(fileName))
                    cache[fileName] = std::move(data);
            });
        }
    };
    schedule(textures, mTextures, loadTexture);
    schedule(binaries, mBinaries, loadBinary);
    lock.unlock();
    pool.waitForDone();
}

void FileCache::handleFileSystemFileChanged(const QString &fileName)
{
    Q_ASSERT(onMainThread());
    QMutexLocker lock(&mMutex);
    addFileSystemWatch(fileName, true);
}

void FileCache::addFileSystemWatch(const QString &fileName, bool changed) const
{
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    if (!FileDialog::isEmptyOrUntitled(fileName)
        && !FileDialog::isSequenceFileName(fileName))
        mFileSystemWatchesToAdd[fileName] |= changed;
}

void FileCache::updateFileSystemWatches()
{
    Q_ASSERT(onMainThread());
    QMutexLocker lock(&mMutex);

    const auto updatingNonTextures =
        ((mFileSystemWatcherUpdate++
             % (nonTextureUpdateInterval / textureUpdateInterval))
            == 0);

    for (auto it = mFileSystemWatchesToAdd.begin();
        it != mFileSystemWatchesToAdd.end();) {
        const auto &fileName = it.key();
        const auto &changed = it.value();

        auto deferUpdate = (!updatingNonTextures
            && (mSources.contains(fileName) || mBinaries.contains(fileName)));

        if (!deferUpdate) {
            if (!mFileSystemWatcher.files().contains(fileName)) {
                if (!mFileSystemWatcher.addPath(fileName)) {
                    deferUpdate = true;

                    // inform editor that file does no longer exist
                    if (auto editor =
                            Singletons::editorManager().getEditor(fileName))
                        editor->setModified();
                }
            } else if (!QFileInfo::exists(fileName)) {
                mFileSystemWatcher.removePath(fileName);
            }
        }

        if (!deferUpdate) {
            if (changed && !mEditorSaveAdvertised.remove(fileName)) {
                if (!reloadFileInBackground(fileName)) {
                    purgeFile(fileName);
                    Q_EMIT fileChanged(fileName);
                }
            }
            it = mFileSystemWatchesToAdd.erase(it);
        } else {
            ++it;
        }
    }
}

bool FileCache::reloadFileInBackground(const QString &fileName)
{
    if (mSources.contains(fileName)) {
        Q_EMIT reloadSource(fileName, QPrivateSignal());
    } else if (mTextures.contains(fileName)) {
        Q_EMIT reloadTexture(fileName, QPrivateSignal());
    } else if (
        std::any_of(mTextures.begin(), mTextures.end(), [&](const auto &entry) {
            return entry.first.fileName == fileName;
        })) {
        return false;
    } else if (mBinaries.contains(fileName)) {
        Q_EMIT reloadBinary(fileName, QPrivateSignal());
    } else {
        return false;
    }
    mUpdateFileSystemWatchesTimer.stop();
    return true;
}

void FileCache::purgeFile(const QString &fileName)
{
    ++mInvalidation;
    mSources.remove(fileName);
    mBinaries.remove(fileName);
    std::erase_if(mTextures,
        [&](const auto &entry) { return entry.first.fileName == fileName; });
    mEditorFilesChanged.remove(fileName);
    mCachedFilesChanged.remove(fileName);
    Singletons::mediaManager().unloadFile(fileName);
}

void FileCache::handleSourceReloaded(const QString &fileName, QString source)
{
    Q_ASSERT(onMainThread());
    QMutexLocker lock(&mMutex);
    mSources[fileName] = source;
    lock.unlock();

    if (auto editor = Singletons::editorManager().getEditor(fileName))
        editor->load();

    Q_EMIT fileChanged(fileName);
    mUpdateFileSystemWatchesTimer.start();
}

void FileCache::handleTextureReloaded(const QString &fileName,
    TextureData texture)
{
    Q_ASSERT(onMainThread());
    Q_ASSERT(!texture.isNull());
    QMutexLocker lock(&mMutex);
    mTextures[fileName] = std::move(texture);
    lock.unlock();

    if (auto editor = Singletons::editorManager().getEditor(fileName))
        editor->load();

    Q_EMIT fileChanged(fileName);
    mUpdateFileSystemWatchesTimer.start();
}

void FileCache::handleMediaTextureLoaded(MediaSource source,
    TextureData texture)
{
    Q_ASSERT(onMainThread());
    Q_ASSERT(!texture.isNull());
    const auto fileName = source.fileName;
    const auto video = source.type == Texture::SourceType::Video;
    QMutexLocker lock(&mMutex);
    if (mTextures.insert_or_assign(std::move(source), std::move(texture)).second)
        addFileSystemWatch(fileName);
    lock.unlock();

    if (auto editor = Singletons::editorManager().getEditor(fileName))
        editor->load();

    if (video)
        Q_EMIT videoFrameChanged(fileName);
}

void FileCache::handleBinaryReloaded(const QString &fileName, QByteArray binary)
{
    Q_ASSERT(onMainThread());
    QMutexLocker lock(&mMutex);
    mBinaries[fileName] = binary;
    lock.unlock();

    if (auto editor = Singletons::editorManager().getEditor(fileName))
        editor->load();

    Q_EMIT fileChanged(fileName);
    mUpdateFileSystemWatchesTimer.start();
}

void FileCache::handleReloadingFailed(const QString &fileName)
{
    Q_ASSERT(onMainThread());
    mUpdateFileSystemWatchesTimer.start();
}

#include "FileCache.moc"
