#include "AppScriptObject.h"
#include "../ScriptTimeout.h"
#include "Singletons.h"
#include "ArchiveScriptObject.h"
#include <QApplication>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QJSEngine>
#include <QProcess>
#include <QProgressDialog>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>

namespace {
    std::optional<QString> getAssetDirectoryName(const QString &collection)
    {
        if (collection == QStringLiteral("sessions"))
            return SessionsDir;
        if (collection == QStringLiteral("scenes"))
            return ScenesDir;
        if (collection == QStringLiteral("actions"))
            return ActionsDir;
        if (collection == QStringLiteral("libs"))
            return LibrariesDir;
        return std::nullopt;
    }

    bool runCMake(const QString &cmake, const QStringList &arguments,
        const QString &directory, QProgressDialog &progress, QString &output)
    {
        auto process = QProcess();
        process.setWorkingDirectory(directory);
        process.setProcessChannelMode(QProcess::MergedChannels);
        auto loop = QEventLoop();
        QObject::connect(&process, &QProcess::finished, &loop, &QEventLoop::quit);
        QObject::connect(&process, &QProcess::errorOccurred, &loop,
            &QEventLoop::quit);
        QObject::connect(&progress, &QProgressDialog::canceled, &process,
            &QProcess::kill);
        process.start(cmake, arguments);
        if (process.state() != QProcess::NotRunning)
            loop.exec();
        output += QString::fromLocal8Bit(process.readAll());
        if (process.error() == QProcess::FailedToStart)
            output += process.errorString();
        return !progress.wasCanceled()
            && process.error() == QProcess::UnknownError
            && process.exitStatus() == QProcess::NormalExit
            && process.exitCode() == 0;
    }
} // namespace

QStringList AppScriptObject::assetDirectories(QString collection)
{
    const auto directoryName = getAssetDirectoryName(collection);
    if (!directoryName) {
        throwJsError("Invalid asset collection: " + collection);
        return { };
    }

    auto result = QStringList();
    for (const auto &directory : getApplicationDirectories(*directoryName))
        result.append(directory.absolutePath());
    return result;
}

QString AppScriptObject::userAssetDirectory(QString collection)
{
    const auto directoryName = getAssetDirectoryName(collection);
    if (!directoryName) {
        throwJsError("Invalid asset collection: " + collection);
        return { };
    }
    const auto directory = getUserDirectory(*directoryName);
    return directory ? directory->absolutePath() : QString();
}

QJSValue AppScriptObject::openArchive(QJSValue archive, QString sha256)
{
    auto data = QByteArray();
    if (!getBinaryData(archive, &data)) {
        throwJsError("Archive must be an ArrayBuffer");
        return {};
    }

    auto reader = std::make_unique<ArchiveScriptObject>(*this);
    if (!reader->open(std::move(data), sha256))
        return {};
    QJSEngine::setObjectOwnership(reader.get(), QJSEngine::JavaScriptOwnership);
    return jsEngine().newQObject(reader.release());
}

void AppScriptObject::buildNativeLibrary(QString directory)
{
    if (!onMainThread())
        return throwJsError("Building a native library requires the main thread");
    const auto source = QDir(getAbsolutePath(directory));
    const auto project = source.filePath("CMakeLists.txt");
    if (!verifyPathAccess(project))
        return;
    if (!QFileInfo(project).isFile())
        return throwJsError("Missing CMakeLists.txt in " + directory);

    auto includeDirectory = QDir(QCoreApplication::applicationDirPath());
    if (!includeDirectory.exists("include/dllreflect.h"))
        includeDirectory.cdUp();
    if (!includeDirectory.cd("include") || !includeDirectory.exists("dllreflect.h"))
        return throwJsError("Missing include/dllreflect.h in the GPUpad installation");

    const auto guard = suspendScriptEngineTimeout();
    const auto name = source.dirName();
    const auto cmake = QStandardPaths::findExecutable("cmake");
    if (cmake.isEmpty())
        return throwJsError("Install CMake and a compiler toolchain. "
                            "Make sure cmake is on PATH and restart GPUpad.");

    auto *parent = QApplication::activeWindow();
    const auto title = QStringLiteral("Build %1").arg(name);
    if (QMessageBox::question(parent, title,
            QStringLiteral("Build %1 with CMake?\n\n"
                           "Build scripts run with your user permissions. "
                           "Continue only if you trust the source.").arg(name),
            QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
        != QMessageBox::Yes)
        return throwJsError("Build canceled");

    auto build = QTemporaryDir();
    if (!build.isValid())
        return throwJsError("Creating the temporary build directory failed");

    auto progress = QProgressDialog("Configuring...", "Cancel", 0, 0, parent);
    progress.setWindowTitle(title);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.show();
    auto output = QString();
    const auto configured = runCMake(cmake,
        { "-S", source.absolutePath(), "-B", ".", "-DCMAKE_BUILD_TYPE=Release",
            "-DGPUPAD_INCLUDE_DIR=" + includeDirectory.absolutePath(),
            "-DCMAKE_LIBRARY_OUTPUT_DIRECTORY_RELEASE=" + build.filePath("out"),
            "-DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE=" + build.filePath("out") },
        build.path(), progress, output);
    if (configured)
        progress.setLabelText("Compiling " + name + "...");
    if (!configured || !runCMake(cmake,
            { "--build", ".", "--config", "Release" },
            build.path(), progress, output)) {
        if (progress.wasCanceled())
            return throwJsError("Build canceled");
        progress.hide();
        const auto error = configured ? QStringLiteral("Compilation failed")
            : QStringLiteral("Configuration failed. Check CMake and your "
                             "compiler toolchain.");
        auto dialog = QMessageBox(QMessageBox::Warning, title, error,
            QMessageBox::Ok, parent);
        dialog.setDetailedText(output);
        dialog.exec();
        return throwJsError(error);
    }

#ifdef Q_OS_WIN
    const QString fileName = name + QStringLiteral(".dll");
#else
    const QString fileName = name + QStringLiteral(".so");
#endif
    auto binary = QFile(build.filePath("out/" + fileName));
    if (!QFileInfo(binary).isFile())
        return throwJsError("The build did not produce " + fileName);
    auto target = QSaveFile(source.filePath(fileName));
    if (!binary.open(QFile::ReadOnly) || !target.open(QFile::WriteOnly)
        || target.write(binary.readAll()) != binary.size() || !target.commit())
        throwJsError("Replacing " + fileName + " failed. If it is in use, "
            "restart GPUpad and retry.");
}
