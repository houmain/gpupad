#pragma once

#include <QJSValue>
#include <QObject>
#include <memory>

class AppScriptObject;

class ArchiveScriptObject final : public QObject
{
    Q_OBJECT
public:
    explicit ArchiveScriptObject(AppScriptObject &app);
    bool open(QByteArray data, const QString &sha256);

    Q_INVOKABLE QJSValue readTextFile(const QString &path);
    Q_INVOKABLE QString imageUrl(const QString &path) const;
    Q_INVOKABLE QString extract(QString directory);

private:
    struct Reader;
    class ImageProvider;

    AppScriptObject &mApp;
    std::shared_ptr<Reader> mReader;
    QString mId;
};
