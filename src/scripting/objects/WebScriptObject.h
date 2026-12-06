#pragma once

#include <QObject>
#include <QJSValue>

class QJSEngine;
class QNetworkAccessManager;

class WebScriptObject final : public QObject
{
    Q_OBJECT
public:
    explicit WebScriptObject(QJSEngine *engine, QObject *parent = nullptr);
    ~WebScriptObject();

    Q_INVOKABLE QJSValue getText(QString url);
    Q_INVOKABLE QJSValue getBinary(QString url);

private:
    QByteArray get(const QString &url, bool *ok);
    void fail(const QString &message);

    QJSEngine *mEngine{};
    QNetworkAccessManager *mNetworkAccessManager{};
};
