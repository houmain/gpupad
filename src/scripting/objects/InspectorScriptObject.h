#pragma once

#include "render/Inspector.h"
#include <QJSValue>
#include <QJsonArray>
#include <QJsonObject>
#include <memory>
#include <optional>

class AppScriptObject;
class InspectorState;

class InspectorScriptObject final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool outdated READ outdated NOTIFY changed)
    Q_PROPERTY(int frame READ frame NOTIFY changed)
    Q_PROPERTY(double time READ time NOTIFY changed)
    Q_PROPERTY(QJSValue duration READ duration NOTIFY changed)
    Q_PROPERTY(QJSValue calls READ calls NOTIFY changed)
    Q_PROPERTY(QJSValue resources READ resources NOTIFY changed)
public:
    explicit InspectorScriptObject(AppScriptObject &app);
    bool available() const { return bool(mSnapshot); }
    bool outdated() const { return mOutdated; }
    int frame() const;
    double time() const;
    QJSValue duration() const;
    QJSValue calls();
    QJSValue resources();
    Q_INVOKABLE QJSValue findCalls(int itemId);
    void revealCall(const InspectedCall &call);

Q_SIGNALS:
    void updated();
    void changed();
    void callRevealRequested(const QJsonObject &invocation);

private:
    AppScriptObject &mApp;
    std::shared_ptr<InspectorState> mState;
    std::shared_ptr<const InspectorSnapshot> mSnapshot;
    bool mOutdated{};
};

class InspectedResourceScriptObject final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int itemId READ itemId CONSTANT)
    Q_PROPERTY(QJSValue item READ item)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString type READ type CONSTANT)
    Q_PROPERTY(qint64 byteSize READ byteSize CONSTANT)
    Q_PROPERTY(int historyLength READ historyLength CONSTANT)
    Q_PROPERTY(QString target READ target CONSTANT)
    Q_PROPERTY(QString format READ format CONSTANT)
    Q_PROPERTY(int width READ width CONSTANT)
    Q_PROPERTY(int height READ height CONSTANT)
    Q_PROPERTY(int depth READ depth CONSTANT)
    Q_PROPERTY(int levels READ levels CONSTANT)
    Q_PROPERTY(int layers READ layers CONSTANT)
    Q_PROPERTY(int samples READ samples CONSTANT)
    Q_PROPERTY(QJsonArray accesses READ accesses CONSTANT)
public:
    InspectedResourceScriptObject(AppScriptObject &app, std::shared_ptr<const InspectedResource> resource)
        : mApp(app), mResource(std::move(resource)) { }
    int itemId() const { return mResource->itemId; }
    QJSValue item() const;
    QString name() const { return mResource->name; }
    QString type() const { return target().isEmpty() ? "Buffer" : "Texture"; }
    int historyLength() const { return mResource->historyLength; }
    qint64 byteSize() const { return mResource->byteSize; }
    QString target() const { return mResource->target; }
    QString format() const { return mResource->format; }
    int width() const { return mResource->width; }
    int height() const { return mResource->height; }
    int depth() const { return mResource->depth; }
    int levels() const { return mResource->levels; }
    int layers() const { return mResource->layers; }
    int samples() const { return mResource->samples; }
    QJsonArray accesses() const;

private:
    AppScriptObject &mApp;
    std::shared_ptr<const InspectedResource> mResource;
    mutable std::optional<QJsonArray> mAccesses;
};

// The shared snapshot keeps an invocation valid even across updates. Large
// arrays are converted for the script engine only when a property is read.
class InspectedCallScriptObject final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int id READ id CONSTANT)
    Q_PROPERTY(int callId READ callId CONSTANT)
    Q_PROPERTY(int parentId READ parentId CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString callType READ callType CONSTANT)
    Q_PROPERTY(QString status READ status CONSTANT)
    Q_PROPERTY(QJSValue item READ item)
    Q_PROPERTY(QJSValue duration READ duration CONSTANT)
    Q_PROPERTY(QJsonArray invocations READ invocations CONSTANT)
    Q_PROPERTY(QJsonArray children READ children CONSTANT)
    Q_PROPERTY(QJsonArray iterations READ iterations CONSTANT)
    Q_PROPERTY(QJsonObject properties READ properties CONSTANT)
    Q_PROPERTY(QJsonArray bindings READ bindings CONSTANT)
    Q_PROPERTY(QJsonObject interface READ programInterface CONSTANT)
public:
    InspectedCallScriptObject(AppScriptObject &app,
        std::shared_ptr<const InspectedCall> call);
    int id() const;
    int callId() const;
    Q_INVOKABLE void reveal();
    int parentId() const;
    QString name() const;
    QString callType() const;
    QString status() const;
    QJSValue item() const;
    QJSValue duration() const;
    QJsonArray invocations() const;
    QJsonArray children() const;
    QJsonArray iterations() const;
    QJsonObject properties() const;
    QJsonArray bindings() const;
    QJsonObject programInterface() const;

private:
    AppScriptObject &mApp;
    std::shared_ptr<const InspectedCall> mCall;
    mutable std::optional<QJsonObject> mProperties;
    mutable std::optional<QJsonArray> mBindings;
};
