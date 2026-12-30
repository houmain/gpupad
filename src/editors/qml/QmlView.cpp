
#include "QmlView.h"
#include "scripting/ScriptEngine.h"
#include "widgets/WindowWidget.h"
#include <QAction>

#if !defined(QMLVIEW_ENABLED)

QmlView::QmlView(QString fileName, QScriptEnginePtr enginePtr, QWidget *parent)
    : QFrame(parent)
    , mFileName(fileName)
    , mSourceFileName(fileName)
    , mEnginePtr(std::move(enginePtr))
{
}

void QmlView::reset() { }

#else // defined(QMLVIEW_ENABLED)

#  include "FileCache.h"
#  include "FileDialog.h"
#  include "Singletons.h"
#  include "Settings.h"
#  include <QBoxLayout>
#  include <QDir>
#  include <QNetworkAccessManager>
#  include <QNetworkReply>
#  include <QQmlAbstractUrlInterceptor>
#  include <QQmlNetworkAccessManagerFactory>
#  include <QQmlEngine>
#  include <QQuickItem>
#  include <QQuickStyle>
#  include <QApplication>
#  include <QQuickView>
#  include <QtMath>
#  include <cstring>

namespace {
    QString getViewSourceFileName(const QString &fileName)
    {
        if (!fileName.endsWith(".md", Qt::CaseInsensitive))
            return fileName;
        for (const auto &directory : getApplicationDirectories(QmlDir)) {
            const auto path = directory.filePath("MarkdownView.qml");
            if (QFileInfo::exists(path))
                return path;
        }
        return { };
    }

    QString toAbsolutePath(const QUrl &url)
    {
        auto fileName = url.toString(QUrl::RemoveScheme);
        if (fileName.startsWith("//"))
            fileName = fileName.mid(2);
#  if defined(_WIN32)
        if (fileName.startsWith("/"))
            fileName = fileName.mid(1);
#  endif
        return QDir::toNativeSeparators(fileName);
    }

    class UrlInterceptor : public QQmlAbstractUrlInterceptor
    {
        QUrl intercept(const QUrl &path, DataType type) override
        {
            // redirect file requests to custom NetworkAccessManager
            if (path.isLocalFile()
                && (type == DataType::QmlFile
                    || type == DataType::JavaScriptFile)) {
                auto cachePath = path;
                cachePath.setScheme("cache");
                return cachePath;
            }
            return path;
        }
    };

    class NetworkReply : public QNetworkReply
    {
        const QByteArray mData;
        qint64 mReadPosition{ };

    public:
        NetworkReply(QByteArray data, QObject *parent = nullptr)
            : QNetworkReply(parent)
            , mData(data)
        {
            open(ReadOnly | Unbuffered);
            setFinished(true);
        }

        qint64 size() const override { return mData.size(); }

        qint64 readData(char *data, qint64 maxlen) override
        {
            const auto len = qMin(mData.size() - mReadPosition, maxlen);
            std::memcpy(data, mData.data() + mReadPosition, len);
            mReadPosition += len;
            return len;
        }

        void abort() override { Q_ASSERT(false); }
    };

    class NetworkAccessManager : public QNetworkAccessManager
    {
    private:
        QmlView &mView;

    public:
        NetworkAccessManager(QmlView *view, QObject *parent)
            : QNetworkAccessManager(parent)
            , mView(*view)
        {
        }

        QNetworkReply *createRequest(Operation op,
            const QNetworkRequest &request, QIODevice *outgoingData) override
        {
            if (request.url().scheme() == "cache") {
                const auto fileName = toAbsolutePath(request.url());
                mView.addDependency(fileName);
                auto source = QString();
                if (Singletons::fileCache().getSource(fileName, &source))
                    return new NetworkReply(source.toUtf8(), this);
            }
            return QNetworkAccessManager::createRequest(op, request,
                outgoingData);
        }
    };

    class NetworkAccessManagerFactory : public QQmlNetworkAccessManagerFactory
    {
    private:
        QmlView &mView;

    public:
        NetworkAccessManagerFactory(QmlView *view) : mView(*view) { }

        QNetworkAccessManager *create(QObject *parent) override
        {
            return new NetworkAccessManager(&mView, parent);
        }
    };
} // namespace

QmlView::QmlView(QString fileName, QScriptEnginePtr enginePtr, QWidget *parent)
    : QFrame(parent)
    , mFileName(fileName)
    , mSourceFileName(getViewSourceFileName(fileName))
    , mEnginePtr(std::move(enginePtr))
    , mQuickWidget(new WindowWidget(false, this))
{
    Q_ASSERT(onMainThread());
    setFocusPolicy(Qt::StrongFocus);
    mQuickWidget->setFocusPolicy(Qt::StrongFocus);
    setFocusProxy(mQuickWidget);

    [[maybe_unused]] static const auto once = []() {
        QQuickStyle::setStyle("Fusion");
        return true;
    }();

    if (!mEnginePtr)
        mEnginePtr = ScriptEngine::make(thread(), this);
    if (fileName.endsWith(".md", Qt::CaseInsensitive)) {
        mEnginePtr->jsEngine().globalObject().setProperty("markdownFileName",
            fileName);
        addDependency(fileName);
    }

    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    const auto qmlEngine = qobject_cast<QQmlEngine *>(&mEnginePtr->jsEngine());
    Q_ASSERT(qmlEngine);
    mNetworkAccessManagerFactory =
        std::make_unique<NetworkAccessManagerFactory>(this);
    qmlEngine->setNetworkAccessManagerFactory(
        mNetworkAccessManagerFactory.get());

    static UrlInterceptor sUrlInterceptor;
    qmlEngine->addUrlInterceptor(&sUrlInterceptor);

    auto qmlDirs = getApplicationDirectories(QmlDir);
    std::reverse(qmlDirs.begin(), qmlDirs.end());
    for (const auto &dir : std::as_const(qmlDirs))
        qmlEngine->addImportPath(dir.path());

    qmlEngine->addImportPath(QFileInfo(mFileName).dir().path());

    connect(qmlEngine, &QQmlEngine::warnings, this,
        [this](const QList<QQmlError> &warnings) {
            for (const auto &warning : warnings) {
                auto fileName = toAbsolutePath(warning.url());
                auto line = warning.line();
                if (fileName.isEmpty()) {
                    fileName = mFileName;
                    line = 0;
                }
                mMessages.insert(fileName, line, MessageType::ScriptWarning,
                    warning.description());
            }
        });
    connect(&Singletons::settings(), &Settings::windowThemeChanged, this,
        &QmlView::windowThemeChanged);
}

void QmlView::windowThemeChanged(const Theme &theme)
{
    mQuickView->setColor(backgroundColor());
}

QColor QmlView::backgroundColor() const
{
    return qApp->palette().alternateBase().color();
}

void QmlView::releaseUnparentedView()
{
    // WindowWidget only transfers ownership to a container when shown.
    if (mQuickView && !mQuickView->parent()) {
        mQuickWidget->setWidgetWindow(nullptr);
        delete mQuickView;
        mQuickView = nullptr;
    }
}

void QmlView::reset()
{
    releaseUnparentedView();
    mMessages.clear();
    updateGeometry();

    const auto qmlEngine = qobject_cast<QQmlEngine *>(&mEnginePtr->jsEngine());
    Q_ASSERT(qmlEngine);
    qmlEngine->clearComponentCache();

    mQuickView = new QQuickView(qmlEngine, nullptr);
    mQuickView->setResizeMode(QQuickView::SizeRootObjectToView);
    mQuickView->setColor(backgroundColor());
    mQuickView->setFormat(QSurfaceFormat::defaultFormat());

    connect(mQuickView, &QQuickView::statusChanged, this,
        [this, quickView = mQuickView](QQuickView::Status status) {
            if (quickView != mQuickView)
                return;
            if (status == QQuickView::Ready) {
                if (auto rootItem = quickView->rootObject()) {
                    connect(rootItem, &QQuickItem::implicitWidthChanged, this,
                        &QmlView::updateMinimumSizeHint, Qt::UniqueConnection);
                    connect(rootItem, &QQuickItem::implicitHeightChanged, this,
                        &QmlView::updateMinimumSizeHint, Qt::UniqueConnection);
                    updateMinimumSizeHint();
                }
            }
            if (status == QQuickView::Error) {
                const auto errors = quickView->errors();
                for (const QQmlError &error : errors) {
                    const auto fileName = toAbsolutePath(error.url());
                    if (!QFileInfo(fileName).isFile() && error.line() < 0) {
                        mMessages.insert(0, 0, MessageType::LoadingFileFailed,
                            fileName);
                    } else {
                        mMessages.insert(fileName, error.line(),
                            MessageType::ScriptError, error.description());
                    }
                }
            }
        });

    connect(mQuickView, &QQuickView::sceneGraphError, this,
        [this](QQuickWindow::SceneGraphError error, const QString &message) {
            mMessages.insert(mFileName, 0, MessageType::ScriptError, message);
        });

    Singletons::fileCache().synchronizeEditors();

    mQuickView->setSource(QUrl::fromLocalFile(mSourceFileName));
    mQuickWidget->setWidgetWindow(mQuickView);
    layout()->addWidget(mQuickWidget);
}

void QmlView::updateMinimumSizeHint()
{
    if (!mQuickView)
        return;
    const auto rootItem = mQuickView->rootObject();
    if (!rootItem)
        return;

    const auto size = QSize(qCeil(rootItem->implicitWidth()),
        qCeil(rootItem->implicitHeight()));
    if (size.isEmpty() || mMinimumSizeHint == size)
        return;
    mMinimumSizeHint = size;
    updateGeometry();
}

#endif // defined(QMLVIEW_ENABLED)

QmlView::~QmlView()
{
#if defined(QMLVIEW_ENABLED)
    releaseUnparentedView();
#endif
}

bool QmlView::supportsFileName(const QString &fileName)
{
    return fileName.endsWith(".qml", Qt::CaseInsensitive)
        || fileName.endsWith(".md", Qt::CaseInsensitive);
}

QList<QMetaObject::Connection> QmlView::connectEditActions(
    const EditActions &actions)
{
    if (std::exchange(mResetOnFocus, false))
        reset();

    actions.windowFileName->setText(fileName());
    actions.windowFileName->setEnabled(false);
    actions.undo->setEnabled(false);
    actions.redo->setEnabled(false);
    actions.cut->setEnabled(false);
    actions.copy->setEnabled(false);
    actions.paste->setEnabled(false);
    actions.delete_->setEnabled(false);
    actions.selectAll->setEnabled(false);
    actions.rename->setEnabled(false);
    actions.findReplace->setEnabled(false);

    return { };
}

QString QmlView::fileName() const
{
    return mFileName;
}

void QmlView::setFileName(QString fileName) { }

bool QmlView::load()
{
    reset();
    return true;
}

bool QmlView::save()
{
    return false;
}

bool QmlView::exportTo(const QString &fileName)
{
    Q_UNUSED(fileName)
    return false;
}

void QmlView::setModified() { }

QString QmlView::actionId() const
{
    return mEnginePtr->actionId();
}

void QmlView::addDependency(const QString &fileName)
{
    mDependencies.insert(fileName);
}

bool QmlView::dependsOn(const QString &fileName) const
{
    return mDependencies.contains(fileName);
}

void QmlView::resetOnFocus()
{
    mResetOnFocus = true;
}
