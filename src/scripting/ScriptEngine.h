#pragma once

#include "message/MessageList.h"
#include <QHash>
#include <QObject>
#include <QJSEngine>
#include <QDir>
#include <QJSValue>
#include <QMap>
#include <QSet>
#include <array>
#include <optional>
#include <vector>

using ScriptEnginePtr = std::shared_ptr<class ScriptEngine>;
using ScriptValue = double;
using ScriptValueList = QList<ScriptValue>;
class ConsoleScriptObject;
class AppScriptObject;
class QTimer;
struct Bindings;
struct Binding;

class ScriptEngine final : public QObject
{
    Q_OBJECT
public:
    static void resetFirstError(ItemId itemId);
    static ScriptEnginePtr make(const QString &actionId,
        const QString &mainScriptFileName, QThread *thread = nullptr,
        QObject *parent = nullptr);
    static ScriptEnginePtr make(const QDir &basePath, QThread *thread = nullptr,
        QObject *parent = nullptr);
    static ScriptEnginePtr make(const QString &basePath) = delete;
    ~ScriptEngine();

    [[nodiscard]] std::shared_ptr<void> beginSettingFirstError(ItemId itemId);
    MessageList resetMessages();
    MessageList &messages() { return mMessages; }
    void beginEvaluation();
    const QSet<ItemId> &referencedItems() const { return mReferencedItems; }
    void prepareExpressions(const QStringList &sources);
    void interrupt();
    void setGlobal(const QString &name, QObject *object);
    void pushUniformScope();
    void popUniformScope(const Bindings *exported);
    const ScriptValueList *findUniform(ItemId id) const;
    ScriptValueList evaluateUniform(const Binding &binding);
    void validateScript(const QString &script, const QString &fileName);
    void evaluateStatements(const QString &code, ItemId itemId);
    enum class ScriptType { Script, Library };
    QJSValue evaluateScript(const QString &script, const QString &fileName,
        ItemId itemId = {}, ScriptType type = ScriptType::Script);
    ScriptValueList evaluateValues(const QString &valueExpression,
        ItemId itemId);
    ScriptValueList evaluateValues(const QStringList &valueExpressions,
        ItemId itemId);
    ScriptValue evaluateValue(const QString &valueExpression, ItemId itemId);
    int32_t evaluateInt(const QString &valueExpression, ItemId itemId);

    void beginResourceLayout() { mResolvingLayout = true; }
    void freezeResourceLayout() { mResolvingLayout = false; }
    void clearResourceLayout() { mLayoutValues.clear(); }
    int evaluateLayoutValue(const QString &property, ItemId itemId);

    uint32_t evaluateUInt(const QString &valueExpression, ItemId itemId);
    std::optional<uint32_t> evaluateUInt(const QString &valueExpression,
        ItemId itemId, uint32_t minimum, uint32_t maximum,
        const QString &name);
    std::optional<std::array<uint32_t, 3>> evaluateDispatch(
        const QString &expression, ItemId itemId, const Bindings &bindings,
        std::array<uint32_t, 3> localSize);
    Q_INVOKABLE QJSValue getLocalSize() const;
    Q_INVOKABLE QJSValue item(const QString &name, int scriptId);
    const Bindings *dispatchBindings() const { return mDispatchBindings; }

    QJSEngine &jsEngine();

    const QString &actionId() const { return mActionId; }
    const QString &mainScriptFileName() const { return mMainScriptFileName; }
    AppScriptObject &appScriptObject() { return *mAppScriptObject; }

    void setGlobal(const QString &name, QJSValue value);
    QJSValue getGlobal(const QString &name);
    QJSValue call(QJSValue &callable, const QJSValueList &args, ItemId itemId,
        bool reportError = true);

    template <typename T>
    QJSValue toJsValue(const T &value)
    {
        return jsEngine().toScriptValue(value);
    }

    template <typename T>
    QJSValue makeVector(const T &values) const
    {
        auto array = mJsEngine->newArray(static_cast<uint>(values.size()));
        array.setPrototype(mVectorPrototype);
        auto index = 0u;
        for (const auto value : values)
            array.setProperty(index++, value);
        return array;
    }

private:
    struct SessionExpression
    {
        QJSValue function;
        quint64 lastUsed{};
    };

    ScriptEngine(QObject *parent);
    void initialize(const ScriptEnginePtr &self, const QDir &basePath);
    [[nodiscard]] std::shared_ptr<void> registerRunning();
    QJSValue evaluateExpression(const QString &source);
    void outputError(const QJSValue &result, ItemId itemId);

    const Bindings *mDispatchBindings{};
    std::array<uint32_t, 3> mLocalSize{};
    QString mActionId;
    QString mMainScriptFileName;
    MessageList mMessages;
    QJSEngine *mJsEngine{};
    QJSValue mMakeItemLookup;
    QJSValue mVectorPrototype;
    QJSValueList mExpressionArguments;
    QList<QHash<ItemId, ScriptValueList>> mUniformScopes;
    QSet<ItemId> mEvaluatingUniforms;
    QHash<const QString *, int> mLayoutValues;
    bool mResolvingLayout{};
    QSet<ItemId> mReferencedItems;
    quint64 mEvaluation{};
    QHash<QString, SessionExpression> mSessionExpressions;
    ConsoleScriptObject *mConsoleScriptObject{};
    AppScriptObject *mAppScriptObject{};
    bool mSettingFirstError{};
};

void checkValueCount(int valueCount, int offset, int count, ItemId itemId,
    MessageList &messages);

template <typename T>
std::vector<T> getValues(ScriptEngine &scriptEngine,
    const ScriptValueList &values, int offset, int count, ItemId itemId)
{
    checkValueCount(values.size(), offset, count, itemId,
        scriptEngine.messages());

    auto results = std::vector<T>();
    results.reserve(count);
    for (const auto &value : values)
        if (offset-- <= 0)
            results.push_back(static_cast<T>(value));
    results.resize(count);
    return results;
}

template <typename T>
std::vector<T> getValues(ScriptEngine &scriptEngine,
    const QStringList &expressions, int offset, int count, ItemId itemId)
{
    const auto values = scriptEngine.evaluateValues(expressions, itemId);
    return getValues<T>(scriptEngine, values, offset, count, itemId);
}
