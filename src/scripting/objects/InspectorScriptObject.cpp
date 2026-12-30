#include "InspectorScriptObject.h"
#include "AppScriptObject.h"
#include "Singletons.h"
#include "SynchronizeLogic.h"
#include "render/Inspector.h"
#include "session/SessionModel.h"
#include <QJSEngine>

QObject *AppScriptObject::inspector()
{
    if (!mInspector)
        mInspector = new InspectorScriptObject(*this);
    return mInspector;
}

InspectorScriptObject::InspectorScriptObject(AppScriptObject &app)
    : QObject(&app)
    , mApp(app)
{
    app.dispatchToMainThread([&]() {
        mState = Singletons::synchronizeLogic().acquireInspector();
        mSnapshot = mState->snapshot;
        mOutdated = mState->outdated;
        connect(mState.get(), &InspectorState::changed, this,
            [this](std::shared_ptr<const InspectorSnapshot> snapshot,
                bool outdated) {
                mSnapshot = std::move(snapshot);
                mOutdated = outdated;
                Q_EMIT changed();
            });
        connect(mState.get(), &InspectorState::updated, this,
            &InspectorScriptObject::updated);
        connect(mState.get(), &InspectorState::callRevealRequested, this,
            &InspectorScriptObject::callRevealRequested);
    });
}

int InspectorScriptObject::frame() const
{
    return mSnapshot ? mSnapshot->frame : 0;
}
double InspectorScriptObject::time() const
{
    return mSnapshot ? mSnapshot->time : 0;
}

QJSValue InspectorScriptObject::duration() const
{
    return mSnapshot && mSnapshot->duration ? QJSValue(*mSnapshot->duration)
                                            : QJSValue();
}

QJSValue InspectorScriptObject::resources()
{
    auto &engine = mApp.jsEngine();
    auto result = engine.newArray();
    const auto snapshot = mSnapshot;
    if (snapshot) {
        auto i = 0u;
        for (const auto &[id, resource] : snapshot->resources) {
            auto object = new InspectedResourceScriptObject(mApp,
                std::shared_ptr<const InspectedResource>(snapshot, &resource));
            QJSEngine::setObjectOwnership(object, QJSEngine::JavaScriptOwnership);
            result.setProperty(i++, engine.newQObject(object));
        }
    }
    return result;
}

QJSValue InspectedResourceScriptObject::item() const
{
    if (!mApp.isSessionAvailable() || !mApp.threadSessionModel().findItem(itemId()))
        return QJSValue::UndefinedValue;
    return mApp.makeItemObject(itemId());
}

QJsonArray InspectedResourceScriptObject::accesses() const
{
    if (!mAccesses)
        mAccesses = mResource->accessList();
    return *mAccesses;
}

QJSValue InspectorScriptObject::calls()
{
    return findCalls(0);
}

QJSValue InspectorScriptObject::findCalls(int itemId)
{
    auto &engine = mApp.jsEngine();
    auto result = engine.newArray();
    const auto snapshot = mSnapshot;
    if (snapshot) {
        auto i = 0u;
        for (const auto &call : snapshot->calls) {
            if (itemId && call.callId != itemId)
                continue;
            auto object = new InspectedCallScriptObject(mApp,
                std::shared_ptr<const InspectedCall>(snapshot, &call));
            QJSEngine::setObjectOwnership(object,
                QJSEngine::JavaScriptOwnership);
            result.setProperty(i++, engine.newQObject(object));
        }
    }
    return result;
}

void InspectorScriptObject::revealCall(const InspectedCall &call)
{
    // Two views may display different snapshots during steady evaluation.
    Q_EMIT mState->callRevealRequested({ { "callId", call.callId },
        { "invocations", call.invocations }, { "iterations", call.iterations } });
}

void InspectedCallScriptObject::reveal()
{
    mApp.mInspector->revealCall(*mCall);
}

InspectedCallScriptObject::InspectedCallScriptObject(AppScriptObject &app,
    std::shared_ptr<const InspectedCall> call)
    : mApp(app)
    , mCall(std::move(call))
{
}

int InspectedCallScriptObject::id() const
{
    return mCall->id;
}

int InspectedCallScriptObject::callId() const
{
    return mCall->callId;
}

int InspectedCallScriptObject::parentId() const
{
    return mCall->parentId;
}

QString InspectedCallScriptObject::name() const
{
    return mCall->name;
}

QString InspectedCallScriptObject::callType() const
{
    return mCall->callType();
}

QString InspectedCallScriptObject::status() const
{
    return mCall->status;
}

QJsonArray InspectedCallScriptObject::invocations() const
{
    return mCall->invocations;
}

QJsonArray InspectedCallScriptObject::children() const
{
    return mCall->children;
}

QJsonArray InspectedCallScriptObject::iterations() const
{
    return mCall->iterations;
}

QJsonObject InspectedCallScriptObject::properties() const
{
    if (!mProperties)
        mProperties = mCall->properties();
    return *mProperties;
}

QJsonArray InspectedCallScriptObject::bindings() const
{
    // Qt can read the property repeatedly while iterating a single array.
    // Keep the cache local to this engine, leaving the shared snapshot immutable.
    if (!mBindings)
        mBindings = mCall->bindings();
    return *mBindings;
}

QJsonObject InspectedCallScriptObject::programInterface() const
{
    return mCall->programInterface;
}

QJSValue InspectedCallScriptObject::duration() const
{
    return mCall->duration ? QJSValue(*mCall->duration) : QJSValue();
}

QJSValue InspectedCallScriptObject::item() const
{
    if (!mApp.isSessionAvailable()
        || !mApp.threadSessionModel().findItem(callId()))
        return QJSValue::UndefinedValue;
    return mApp.makeItemObject(callId());
}
