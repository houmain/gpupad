#include "ArchiveScriptObject.h"
#include "AppScriptObject.h"
#include <miniz.h>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJSEngine>
#include <QList>
#include <QMutex>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QUrl>
#include <QUuid>
#include <utility>
#if defined(QMLVIEW_ENABLED)
#  include <QQmlEngine>
#  include <QQuickImageProvider>
#endif

namespace {
    struct ArchiveEntry {
        mz_uint index;
        QString path;
        bool isDirectory;
    };

    void setError(QString *error, QString message)
    {
        if (error)
            *error = std::move(message);
    }

    size_t writeArchiveFile(void *opaque, mz_uint64 offset,
        const void *data, size_t size)
    {
        auto &file = *static_cast<QFileDevice *>(opaque);
        if (offset != static_cast<mz_uint64>(file.pos()))
            return 0;
        const auto written = file.write(static_cast<const char *>(data),
            static_cast<qint64>(size));
        return (written == static_cast<qint64>(size) ? size : 0);
    }

    bool extractZipArchive(mz_zip_archive &zipReader,
        const QString &destinationDirectory, QString *rootDirectory,
        QString *error)
    {
        if (rootDirectory)
            rootDirectory->clear();
        if (error)
            error->clear();

        auto entries = QList<ArchiveEntry>();
        auto archiveRoot = QString();
        auto hasFiles = false;
        auto uncompressedSize = mz_uint64{};
        constexpr auto MaximumUncompressedSize = mz_uint64(2) * 1024 * 1024 * 1024;
        const auto entryCount = mz_zip_reader_get_num_files(&zipReader);
        for (auto index = mz_uint{}; index < entryCount; ++index) {
            auto stat = mz_zip_archive_file_stat{};
            const auto fileNameSize =
                mz_zip_reader_get_filename(&zipReader, index, nullptr, 0);
            auto fileName = QByteArray(fileNameSize, Qt::Uninitialized);
            if (!fileNameSize
                || mz_zip_reader_get_filename(&zipReader, index, fileName.data(),
                       fileNameSize)
                    != fileNameSize
                || fileName.back() != '\0') {
                setError(error, "Reading ZIP archive entry failed");
                return false;
            }
            fileName.chop(1);
            if (fileName.isEmpty() || fileName.contains('\0')
                || !mz_zip_reader_file_stat(&zipReader, index, &stat)) {
                setError(error, "Reading ZIP archive entry failed");
                return false;
            }

            const auto path = QString::fromUtf8(fileName);
            if (path.toUtf8() != fileName) {
                setError(error, "Invalid UTF-8 path in ZIP archive");
                return false;
            }
            const auto isDirectory = static_cast<bool>(stat.m_is_directory);
            const auto canonicalPath =
                (isDirectory && path.endsWith('/') ? path.chopped(1) : path);
            const auto cleanPath = QDir::cleanPath(canonicalPath);
            const auto separator = cleanPath.indexOf('/');
            const auto entryRoot =
                (separator < 0 ? cleanPath : cleanPath.left(separator));
            const auto rootDirectoryEntry = separator < 0 && isDirectory;
            const auto creatorSystem = stat.m_version_made_by >> 8;
            const auto unixMode = stat.m_external_attr >> 16;
            constexpr auto UnixCreatorSystem = 3;
            constexpr auto UnixFileTypeMask = 0170000;
            constexpr auto UnixSymlink = 0120000;
            const auto isSymlink = creatorSystem == UnixCreatorSystem
                && (unixMode & UnixFileTypeMask) == UnixSymlink;
            if (path.contains('\\') || QDir::isAbsolutePath(path)
                || cleanPath != canonicalPath || entryRoot.isEmpty()
                || entryRoot == "." || entryRoot == ".."
                || (separator < 0 && !rootDirectoryEntry)
                || isSymlink) {
                setError(error, "Unsafe path in ZIP archive: " + path);
                return false;
            }
            if (archiveRoot.isEmpty()) {
                archiveRoot = entryRoot;
            } else if (archiveRoot != entryRoot) {
                setError(error, "ZIP archive has multiple root directories");
                return false;
            }
            if (!isDirectory) {
                if (!stat.m_is_supported) {
                    setError(error,
                        "Unsupported entry in ZIP archive: " + path);
                    return false;
                }
                hasFiles = true;
                if (stat.m_uncomp_size > MaximumUncompressedSize
                    || uncompressedSize
                        > MaximumUncompressedSize - stat.m_uncomp_size) {
                    setError(error, "ZIP archive is too large");
                    return false;
                }
                uncompressedSize += stat.m_uncomp_size;
            }
            entries.append({ index, cleanPath, isDirectory });
        }
        if (!hasFiles) {
            setError(error, "ZIP archive is empty");
            return false;
        }

        for (const auto &entry : entries) {
            const auto destination =
                QDir(destinationDirectory).filePath(entry.path);
            if (entry.isDirectory) {
                if (!QDir().mkpath(destination)) {
                    setError(error, "Extracting ZIP archive failed");
                    return false;
                }
                continue;
            }
            if (!QDir().mkpath(QFileInfo(destination).path())) {
                setError(error, "Extracting ZIP archive failed");
                return false;
            }
            auto file = QSaveFile(destination);
            if (!file.open(QIODevice::WriteOnly)) {
                setError(error,
                    "Creating extracted archive file failed: " + entry.path);
                return false;
            }
            if (!mz_zip_reader_extract_to_callback(&zipReader, entry.index,
                    &writeArchiveFile, &file, 0)) {
                const auto minizError = QString::fromLatin1(
                    mz_zip_get_error_string(mz_zip_get_last_error(&zipReader)));
                setError(error,
                    "Extracting ZIP archive failed: " + minizError);
                return false;
            }
            if (!file.commit()) {
                setError(error,
                    "Committing extracted archive file failed: " + entry.path);
                return false;
            }
        }

        const auto extractedRoot = QDir(destinationDirectory).filePath(archiveRoot);
        if (!QFileInfo(extractedRoot).isDir()) {
            setError(error, "ZIP archive has no root directory");
            return false;
        }
        if (rootDirectory)
            *rootDirectory = archiveRoot;
        return true;
    }
} // namespace

struct ArchiveScriptObject::Reader
{
    QByteArray data;
    mz_zip_archive zip{};
    QMutex mutex;

    ~Reader()
    {
        if (zip.m_pState)
            mz_zip_reader_end(&zip);
    }

    QByteArray readFile(const QString &path)
    {
        if (path.contains(QChar::Null))
            return {};
        // QML can request previews on a worker thread while JS reads text.
        const auto lock = QMutexLocker(&mutex);
        const auto index = mz_zip_reader_locate_file(&zip,
            path.toUtf8().constData(), nullptr, MZ_ZIP_FLAG_CASE_SENSITIVE);
        auto stat = mz_zip_archive_file_stat{};
        if (index < 0 || !mz_zip_reader_file_stat(&zip, index, &stat)
            || stat.m_is_directory || stat.m_uncomp_size > 16 * 1024 * 1024)
            return {};
        auto bytes = QByteArray(static_cast<qsizetype>(stat.m_uncomp_size),
            Qt::Uninitialized);
        if (!mz_zip_reader_extract_to_mem(&zip, index, bytes.data(),
                static_cast<size_t>(bytes.size()), 0))
            return {};
        return bytes;
    }
};

#if defined(QMLVIEW_ENABLED)
class ArchiveScriptObject::ImageProvider final : public QQuickImageProvider
{
public:
    explicit ImageProvider(std::shared_ptr<Reader> reader)
        : QQuickImageProvider(Image)
        , mReader(std::move(reader))
    {
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &) override
    {
        const auto image = QImage::fromData(mReader->readFile(id));
        if (size)
            *size = image.size();
        return image;
    }

private:
    std::shared_ptr<Reader> mReader;
};
#endif

ArchiveScriptObject::ArchiveScriptObject(AppScriptObject &app)
    : mApp(app)
    , mReader(std::make_shared<Reader>())
{
}

bool ArchiveScriptObject::open(QByteArray data, const QString &sha256)
{
    const auto digest = QString::fromLatin1(
        QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
    if (!sha256.isEmpty() && digest.compare(sha256, Qt::CaseInsensitive) != 0) {
        mApp.throwJsError("Archive checksum mismatch");
        return false;
    }

    mReader->data = std::move(data);
    if (!mz_zip_reader_init_mem(&mReader->zip, mReader->data.constData(),
            static_cast<size_t>(mReader->data.size()), 0)) {
        mApp.throwJsError("Reading ZIP archive failed");
        return false;
    }

    // Each label in the image provider's host name must fit in 63 bytes.
    mId = "zip-" + digest.left(32) + "." + digest.mid(32);
    return true;
}

QJSValue ArchiveScriptObject::readTextFile(const QString &path)
{
    const auto bytes = mReader->readFile(path);
    if (bytes.isNull())
        return {};
    return QString::fromUtf8(bytes);
}

QString ArchiveScriptObject::imageUrl(const QString &path) const
{
#if defined(QMLVIEW_ENABLED)
    // Only archives used for previews need to stay alive with the QML engine.
    auto &engine = static_cast<QQmlEngine &>(mApp.jsEngine());
    if (!engine.imageProvider(mId))
        engine.addImageProvider(mId, new ImageProvider(mReader));
#endif
    auto url = QUrl();
    url.setScheme("image");
    url.setHost(mId);
    url.setPath("/" + path);
    return url.toString(QUrl::FullyEncoded);
}

QString ArchiveScriptObject::extract(QString directory)
{
    directory = mApp.getAbsolutePath(directory);
    if (!mApp.verifyPathAccess(directory))
        return { };
    const auto targetInfo = QFileInfo(directory);
    if (directory.isEmpty() || FileDialog::isUntitled(directory)
        || QDir(directory).isRoot() || targetInfo.fileName().isEmpty()) {
        mApp.throwJsError("Invalid archive destination: " + directory);
        return { };
    }

    const auto parentDirectory = targetInfo.dir();
    if (!QDir().mkpath(parentDirectory.absolutePath())) {
        mApp.throwJsError("Creating the archive destination failed: "
            + parentDirectory.absolutePath());
        return { };
    }

    auto temporaryDirectory = QTemporaryDir(
        parentDirectory.filePath(QStringLiteral(".extract-XXXXXX")));
    if (!temporaryDirectory.isValid()) {
        mApp.throwJsError("Creating the archive extraction directory failed");
        return { };
    }
    auto rootDirectory = QString();
    auto error = QString();
    {
        const auto lock = QMutexLocker(&mReader->mutex);
        if (!extractZipArchive(mReader->zip, temporaryDirectory.path(),
                &rootDirectory, &error)) {
            mApp.throwJsError(error);
            return { };
        }
    }

    const auto extractedPath = temporaryDirectory.filePath(rootDirectory);
    const auto targetPath = targetInfo.absoluteFilePath();
    if (QFileInfo::exists(targetPath) && !QFileInfo(targetPath).isDir()) {
        mApp.throwJsError("Archive destination is not a directory: " + targetPath);
        return { };
    }

    auto backupPath = QString();
    if (QFileInfo::exists(targetPath)) {
        backupPath = parentDirectory.filePath(QStringLiteral(".%1-backup-%2")
                .arg(targetInfo.fileName(),
                    QUuid::createUuid().toString(QUuid::Id128)));
        if (!QDir().rename(targetPath, backupPath)) {
            mApp.throwJsError(
                "Replacing the archive destination failed: " + targetPath);
            return { };
        }
    }

    if (!QDir().rename(extractedPath, targetPath)) {
        if (!backupPath.isEmpty())
            QDir().rename(backupPath, targetPath);
        mApp.throwJsError("Moving the extracted archive failed: " + targetPath);
        return { };
    }

    if (!backupPath.isEmpty())
        QDir(backupPath).removeRecursively();
    return QDir::toNativeSeparators(targetPath);
}
