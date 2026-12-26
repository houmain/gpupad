#pragma once

#include <QJSValue>
#include <QJsonArray>
#include <QJsonObject>
#include <memory>
#include <optional>

class AppScriptObject;
class InspectorState;
struct InspectorSnapshot;
struct InspectedCall;

class InspectorScriptObject final : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool outdated READ outdated NOTIFY changed)
    Q_PROPERTY(int frame READ frame NOTIFY changed)
    Q_PROPERTY(double time READ time NOTIFY changed)
    Q_PROPERTY(QJSValue duration READ duration NOTIFY changed)
    Q_PROPERTY(QJSValue calls READ calls NOTIFY changed)
public:
    explicit InspectorScriptObject(AppScriptObject &app);
    bool available() const { return bool(mSnapshot); }
    bool outdated() const { return mOutdated; }
    int frame() const;
    double time() const;
    QJSValue duration() const;
    QJSValue calls();
    Q_INVOKABLE QJSValue findCalls(int itemId);

Q_SIGNALS:
    void updated();
    void changed();

private:
    AppScriptObject &mApp;
    std::shared_ptr<InspectorState> mState;
    std::shared_ptr<const InspectorSnapshot> mSnapshot;
    bool mOutdated{};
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
    Q_PROPERTY(QJsonArray messages READ messages CONSTANT)
public:
    InspectedCallScriptObject(AppScriptObject &app,
        std::shared_ptr<const InspectedCall> call);
    int id() const;
    int callId() const;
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
    QJsonArray messages() const;

private:
    AppScriptObject &mApp;
    std::shared_ptr<const InspectedCall> mCall;
    mutable std::optional<QJsonObject> mProperties;
    mutable std::optional<QJsonArray> mBindings;
};
