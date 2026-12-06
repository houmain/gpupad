#include "extractZipArchive.h"
#include <miniz.h>
#include <QDir>
#include <QFileInfo>
#include <QList>
#include <QSaveFile>
#include <QScopeGuard>
#include <utility>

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
} // namespace

bool extractZipArchive(const QByteArray &data,
    const QString &destinationDirectory, const QString &rootDirectory,
    QString *error)
{
    if (error)
        error->clear();

    auto zipReader = mz_zip_archive{};
    if (!mz_zip_reader_init_mem(&zipReader, data.constData(),
            static_cast<size_t>(data.size()), 0)) {
        setError(error, "Reading asset archive failed");
        return false;
    }
    const auto archiveGuard = qScopeGuard(
        [&zipReader]() { mz_zip_reader_end(&zipReader); });

    auto entries = QList<ArchiveEntry>();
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
            setError(error, "Reading asset archive entry failed");
            return false;
        }
        fileName.chop(1);
        if (fileName.isEmpty() || fileName.contains('\0')
            || !mz_zip_reader_file_stat(&zipReader, index, &stat)) {
            setError(error, "Reading asset archive entry failed");
            return false;
        }

        const auto path = QString::fromUtf8(fileName);
        if (path.toUtf8() != fileName) {
            setError(error, "Invalid UTF-8 path in asset archive");
            return false;
        }
        const auto cleanPath = QDir::cleanPath(path);
        const auto isDirectory = static_cast<bool>(stat.m_is_directory);
        const auto rootDirectoryEntry =
            (cleanPath == rootDirectory && isDirectory);
        const auto creatorSystem = stat.m_version_made_by >> 8;
        const auto unixMode = stat.m_external_attr >> 16;
        constexpr auto UnixCreatorSystem = 3;
        constexpr auto UnixFileTypeMask = 0170000;
        constexpr auto UnixSymlink = 0120000;
        const auto isSymlink = creatorSystem == UnixCreatorSystem
            && (unixMode & UnixFileTypeMask) == UnixSymlink;
        if (path.contains('\\') || QDir::isAbsolutePath(path)
            || (!rootDirectoryEntry && cleanPath != path)
            || (!rootDirectoryEntry
                && !path.startsWith(rootDirectory + '/'))
            || isSymlink) {
            setError(error, "Unsafe path in asset archive: " + path);
            return false;
        }
        if (!isDirectory) {
            if (!stat.m_is_supported) {
                setError(error,
                    "Unsupported entry in asset archive: " + path);
                return false;
            }
            hasFiles = true;
            if (stat.m_uncomp_size > MaximumUncompressedSize
                || uncompressedSize
                    > MaximumUncompressedSize - stat.m_uncomp_size) {
                setError(error, "Asset archive is too large");
                return false;
            }
            uncompressedSize += stat.m_uncomp_size;
        }
        entries.append({ index, cleanPath, isDirectory });
    }
    if (!hasFiles) {
        setError(error, "Asset archive is empty");
        return false;
    }

    for (const auto &entry : entries) {
        const auto destination =
            QDir(destinationDirectory).filePath(entry.path);
        if (entry.isDirectory) {
            if (!QDir().mkpath(destination)) {
                setError(error, "Extracting asset archive failed");
                return false;
            }
            continue;
        }
        if (!QDir().mkpath(QFileInfo(destination).path())) {
            setError(error, "Extracting asset archive failed");
            return false;
        }
        auto file = QSaveFile(destination);
        if (!file.open(QIODevice::WriteOnly)) {
            setError(error,
                "Creating extracted asset file failed: " + entry.path);
            return false;
        }
        if (!mz_zip_reader_extract_to_callback(&zipReader, entry.index,
                &writeArchiveFile, &file, 0)) {
            const auto minizError = QString::fromLatin1(
                mz_zip_get_error_string(mz_zip_get_last_error(&zipReader)));
            setError(error,
                "Extracting asset archive failed: " + minizError);
            return false;
        }
        if (!file.commit()) {
            setError(error,
                "Committing extracted asset file failed: " + entry.path);
            return false;
        }
    }

    const auto extractedRoot =
        QDir(destinationDirectory).filePath(rootDirectory);
    if (!QFileInfo(extractedRoot).isDir()) {
        setError(error, "Asset archive has no matching root directory");
        return false;
    }
    return true;
}
