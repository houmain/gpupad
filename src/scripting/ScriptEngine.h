#pragma once

#include "message/MessageList.h"
#include <QHash>
#include <QObject>
#include <QJSEngine>
#include <QDir>
#include <QJSValue>
#include <optional>
#include <vector>

using ScriptEnginePtr = std::shared_ptr<class ScriptEngine>;
using ScriptValue = double;
using ScriptValueList = QList<ScriptValue>;
class ConsoleScriptObject;
class AppScriptObject;
class QTimer;

class ScriptEngine final : public QObject
{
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
    void prepareExpressions(const QStringList &sources);
    void interrupt();
    void setGlobal(const QString &name, QObject *object);
    void setGlobal(const QString &name, const ScriptValueList &values);
    void validateScript(const QString &script, const QString &fileName);
    QJSValue evaluateScript(const QString &script, const QString &fileName,
        ItemId itemId = {}, bool reportError = true);
    QJSValue evaluateSessionScript(const QString &script,
        const QString &fileName, ItemId itemId = {}, bool reportError = true);
    ScriptValueList evaluateValues(const QString &valueExpression,
        ItemId itemId);
    ScriptValueList evaluateValues(const QStringList &valueExpressions,
        ItemId itemId);
    ScriptValue evaluateValue(const QString &valueExpression, ItemId itemId);
    int32_t evaluateInt(const QString &valueExpression, ItemId itemId);
    uint32_t evaluateUInt(const QString &valueExpression, ItemId itemId);
    std::optional<uint32_t> evaluateUInt(const QString &valueExpression,
        ItemId itemId, uint32_t minimum, uint32_t maximum,
        const QString &name);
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

private:
    struct SessionExpression
    {
        QJSValue function;
        quint64 lastUsed{};
    };

    ScriptEngine(QObject *parent);
    void initialize(const ScriptEnginePtr &self, const QDir &basePath);
    [[nodiscard]] std::shared_ptr<void> registerRunning();
    QJSValue compileExpression(const QString &source);
    QJSValue evaluateExpression(const QString &source);
    void outputError(const QJSValue &result, ItemId itemId);

    QString mActionId;
    QString mMainScriptFileName;
    MessageList mMessages;
    QJSEngine *mJsEngine{};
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
