#include "WebScriptObject.h"
#include "../ScriptTimeout.h"
#include <QEventLoop>
#include <QJSEngine>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

WebScriptObject::WebScriptObject(QJSEngine *engine, QObject *parent)
    : QObject(parent)
    , mEngine(engine)
    , mNetworkAccessManager(new QNetworkAccessManager(this))
{
}

WebScriptObject::~WebScriptObject() = default;

void WebScriptObject::fail(const QString &message)
{
    mEngine->throwError(QJSValue::GenericError, message);
}

QByteArray WebScriptObject::get(const QString &urlString, bool *ok)
{
    const auto timeoutGuard = suspendScriptEngineTimeout();
    *ok = false;
    const auto url = QUrl(urlString);
    if (!url.isValid()
        || (url.scheme() != QStringLiteral("https")
            && url.scheme() != QStringLiteral("http"))) {
        fail(QStringLiteral("Invalid web URL: %1").arg(urlString));
        return {};
    }

    auto request = QNetworkRequest(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
        QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(60000);
    request.setRawHeader("User-Agent", "GPUpad Asset Browser");

    auto *reply = mNetworkAccessManager->get(request);
    auto eventLoop = QEventLoop();
    connect(reply, &QNetworkReply::finished, &eventLoop, &QEventLoop::quit);
    eventLoop.exec();

    if (reply->error() != QNetworkReply::NoError) {
        const auto error = reply->errorString();
        reply->deleteLater();
        fail(QStringLiteral("Downloading %1 failed: %2")
                 .arg(urlString, error));
        return {};
    }

    const auto status = reply->attribute(
        QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status < 200 || status >= 300) {
        reply->deleteLater();
        fail(QStringLiteral("Downloading %1 failed with HTTP status %2")
                 .arg(urlString)
                 .arg(status));
        return {};
    }

    const auto data = reply->readAll();
    reply->deleteLater();
    *ok = true;
    return data;
}

QJSValue WebScriptObject::getText(QString url)
{
    auto ok = false;
    const auto data = get(url, &ok);
    return ok ? QJSValue(QString::fromUtf8(data)) : QJSValue();
}

QJSValue WebScriptObject::getBinary(QString url)
{
    auto ok = false;
    const auto data = get(url, &ok);
    return ok ? QJSValue(mEngine->toManagedValue(data)) : QJSValue();
}
