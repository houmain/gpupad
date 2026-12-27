#include "ScriptEngine.h"
#include "FileDialog.h"
#include "ScriptTimeout.h"
#include "objects/ConsoleScriptObject.h"
#include "objects/AppScriptObject.h"
#include "session/SessionModel.h"
#include <QRegularExpression>
#include <QTextStream>
#include <QThread>
#include <QMutex>

#if defined(QMLVIEW_ENABLED)
#  include <QQmlEngine>
#endif

namespace {
    QMutex gFirstErrorMutex;
    QMap<ItemId, MessagePtr> gFirstError;

    QString expressionFunction(const QString &source)
    {
        // An arrow keeps global this and looks up globals on every call.
        return QStringLiteral("() => { return (%1) }").arg(source);
    }

    bool canBatchExpression(const QString &source)
    {
        // Keep the whole batch on line one for error reporting. Leave
        // statements, blocks and comments to the individual compiler.
        return !source.contains('}') && !source.contains(';')
            && !source.contains("//") && !source.contains("/*")
            && !source.contains('\n') && !source.contains('\r')
            && !source.contains(QChar::LineSeparator)
            && !source.contains(QChar::ParagraphSeparator);
    }

    void getFlattenedValuesRec(const QJSValue &value, ScriptValueList *values)
    {
        if (value.isObject() || value.isArray()) {
            for (auto i = 0u;; ++i) {
                auto element = value.property(i);
                if (element.isUndefined())
                    break;
                getFlattenedValuesRec(element, values);
            }
        } else {
            values->append(value.toNumber());
        }
    }

    ScriptValueList getFlattenedValues(const QJSValue &value)
    {
        auto values = ScriptValueList();
        getFlattenedValuesRec(value, &values);
        return values;
    }

    void setFirstError(ItemId itemId, MessagePtr messagePtr)
    {
        const auto lock = QMutexLocker(&gFirstErrorMutex);
        auto &firstError = gFirstError[itemId];
        if (!firstError)
            firstError = messagePtr;
    }
} // namespace

void ScriptEngine::resetFirstError(ItemId itemId)
{
    const auto lock = QMutexLocker(&gFirstErrorMutex);
    gFirstError.remove(itemId);
}

ScriptEnginePtr ScriptEngine::make(const QString &actionId,
    const QString &mainScriptFileName, QThread *thread, QObject *parent)
{
    const auto basePath = QFileInfo(mainScriptFileName).absoluteDir();
    auto engine = make(basePath, thread, parent);
    engine->mActionId = actionId;
    engine->mMainScriptFileName = mainScriptFileName;
    return engine;
}

ScriptEnginePtr ScriptEngine::make(const QDir &basePath, QThread *thread,
    QObject *parent)
{
    auto engine = ScriptEnginePtr(new ScriptEngine(parent));
    if (thread && thread != QThread::currentThread()) {
        engine->moveToThread(thread);
        QMetaObject::invokeMethod(
            engine.get(),
            [engine, basePath]() { engine->initialize(engine, basePath); },
            Qt::BlockingQueuedConnection);
    } else {
        engine->initialize(engine, basePath);
    }
    return engine;
}

ScriptEngine::ScriptEngine(QObject *parent)
    : QObject(parent)
    , mConsoleScriptObject(new ConsoleScriptObject(&mMessages, this))
{
}

void ScriptEngine::initialize(const ScriptEnginePtr &self, const QDir &basePath)
{
#if defined(QMLVIEW_ENABLED)
    // make a QmlEngine which can be shared with QmlViews
    mJsEngine = new QQmlEngine(this);
#else
    mJsEngine = new QJSEngine(this);
#endif

    mJsEngine->installExtensions(QJSEngine::ConsoleExtension);
    setGlobal("console", mConsoleScriptObject);
    setGlobal("globalThis", mJsEngine->globalObject());

    auto file = QFile(":/scripting/ScriptEngine.js");
    [[maybe_unused]] const auto result =
        file.open(QFile::ReadOnly | QFile::Text);
    Q_ASSERT(result);
    mJsEngine->evaluate(QTextStream(&file).readAll());

    mAppScriptObject = new AppScriptObject(self, basePath);
    setGlobal("app", mAppScriptObject);
}

ScriptEngine::~ScriptEngine()
{
    Q_ASSERT(QThread::currentThread() == thread());
}

void ScriptEngine::interrupt()
{
    mJsEngine->setInterrupted(true);
}

std::shared_ptr<void> ScriptEngine::registerRunning()
{
    mJsEngine->setInterrupted(false);
    registerRunningScriptEngine(this);
    return std::shared_ptr<void>(nullptr,
        [&](void *) { deregisterRunningScriptEngine(this); });
}

std::shared_ptr<void> ScriptEngine::beginSettingFirstError(ItemId itemId)
{
    resetFirstError(itemId);
    mSettingFirstError = true;
    return std::shared_ptr<void>(nullptr,
        [this](void *) { mSettingFirstError = false; });
}

MessageList ScriptEngine::resetMessages()
{
    Q_ASSERT(QThread::currentThread() == thread());
    return std::exchange(mMessages, {});
}

void ScriptEngine::setGlobal(const QString &name, QJSValue value)
{
    Q_ASSERT(QThread::currentThread() == thread());
    mJsEngine->globalObject().setProperty(name, value);
}

void ScriptEngine::setGlobal(const QString &name, QObject *object)
{
    Q_ASSERT(QThread::currentThread() == thread());
    mJsEngine->globalObject().setProperty(name, mJsEngine->newQObject(object));
}

void ScriptEngine::setGlobal(const QString &name, const ScriptValueList &values)
{
    if (values.size() == 1) {
        setGlobal(name, values.at(0));
    } else {
        auto i = 0;
        auto array = mJsEngine->newArray(values.size());
        for (const auto &value : values)
            array.setProperty(i++, value);
        setGlobal(name, array);
    }
}

QJSValue ScriptEngine::getGlobal(const QString &name)
{
    Q_ASSERT(QThread::currentThread() == thread());
    return mJsEngine->globalObject().property(name);
}

QJSValue ScriptEngine::call(QJSValue &callable, const QJSValueList &args,
    ItemId itemId, bool reportError)
{
    Q_ASSERT(QThread::currentThread() == thread());
    const auto guardRunning = registerRunning();
    const auto guardConsole = mConsoleScriptObject->setItemId(itemId);
    const auto result = callable.call(args);
    if (reportError)
        outputError(result, itemId);
    return result;
}

void ScriptEngine::validateScript(const QString &script,
    const QString &fileName)
{
    if (script.trimmed().startsWith('{'))
        evaluateScript("json = " + script, fileName);
    else
        evaluateScript("if (false) {" + script + "}", fileName);
}

QJSValue ScriptEngine::evaluateScript(const QString &script,
    const QString &fileName, ItemId itemId, bool reportError)
{
    Q_ASSERT(QThread::currentThread() == thread());
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    const auto guardRunning = registerRunning();
    const auto guardConsole =
        mConsoleScriptObject->setLocation(itemId, fileName);
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    const auto result = mJsEngine->evaluate(script, fileName);
    if (reportError)
        outputError(result, itemId);
    return result;
}

QJSValue ScriptEngine::evaluateSessionScript(const QString &script,
    const QString &fileName, ItemId itemId, bool reportError)
{
    // Keep the source's line numbers unchanged by placing the wrapper prefix
    // on the first source line. Calling with globalThis preserves the useful
    // explicit `this.name = value` form despite the strict function body.
    const auto scopedScript = QStringLiteral(
        "(function () {\"use strict\";%1\n}).call(globalThis)").arg(script);
    return evaluateScript(scopedScript, fileName, itemId, reportError);
}

void ScriptEngine::beginEvaluation()
{
    Q_ASSERT(QThread::currentThread() == thread());
    // Keep the entire working set. A fixed-size LRU can miss on every
    // expression when a session visits more entries than fit in the cache.
    ++mEvaluation;
    if (mEvaluation % 2 == 1)
        mSessionExpressions.removeIf([this](auto it) {
            return mEvaluation - it.value().lastUsed > 2;
        });
}

void ScriptEngine::prepareExpressions(const QStringList &sources)
{
    Q_ASSERT(QThread::currentThread() == thread());
    Q_ASSERT(mEvaluation);
    constexpr auto batchSize = 32;
    auto batch = QStringList();
    const auto compile = [&] {
        auto functions = QStringList();
        for (const auto &source : std::as_const(batch))
            functions.append(expressionFunction(source));

        const auto guardRunning = registerRunning();
        const auto result = mJsEngine->evaluate("[" + functions.join(',') + "]");
        // On a syntax error, compile individually at the point of use so
        // diagnostics are attributed to the correct item.
        if (!result.isArray() || result.property("length").toInt() != batch.size())
            return;
        for (auto i = 0; i < batch.size(); ++i)
            mSessionExpressions.insert(batch.at(i),
                SessionExpression{ result.property(i), mEvaluation });
    };

    for (const auto &source : sources) {
        if (source.isEmpty() || mSessionExpressions.contains(source))
            continue;
        auto isNumber = false;
        source.toDouble(&isNumber);
        if (isNumber || !canBatchExpression(source) || batch.contains(source))
            continue;
        batch.append(source);
        if (batch.size() == batchSize) {
            compile();
            batch.clear();
        }
    }
    if (batch.size() > 1)
        compile();
}

QJSValue ScriptEngine::compileExpression(const QString &source)
{
    if (source.contains('}'))
        return {};
    // Terminate trailing line comments without shifting source lines.
    const auto function = mJsEngine->evaluate(expressionFunction(source + '\n'));
    return function.isCallable() ? function : QJSValue();
}

QJSValue ScriptEngine::evaluateExpression(const QString &source)
{
    if (!mEvaluation)
        return mJsEngine->evaluate(source);

    auto &entry = mSessionExpressions[source];
    if (!entry.lastUsed)
        entry.function = compileExpression(source);
    entry.lastUsed = mEvaluation;

    // Statement lists need script completion values and original diagnostics.
    const auto function = entry.function;
    return function.isCallable() ? function.call() : mJsEngine->evaluate(source);
}

ScriptValueList ScriptEngine::evaluateValues(const QString &valueExpression,
    ItemId itemId)
{
    Q_ASSERT(QThread::currentThread() == thread());
    const auto guardRunning = registerRunning();
    const auto guardConsole = mConsoleScriptObject->setItemId(itemId);
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    const auto result = evaluateExpression(valueExpression);
    outputError(result, itemId);
    return getFlattenedValues(result);
}

void ScriptEngine::outputError(const QJSValue &result, ItemId itemId)
{
    if (!result.isError())
        return;

    // clean up message
    auto message = result.property("message").toString();
    if (message.isEmpty())
        message = result.toString();
    message.replace("ScriptObject(", "(");
    static const auto sRemoveAddressRegex =
        QRegularExpression("of object ([^(]+)\\([^)]+\\)");
    message.replace(sRemoveAddressRegex, "of object \\1");

    // a stack trace would also be available
    //const auto stack = result.property("stack").toString();

    const auto fileName = result.property("fileName").toString();
    const auto lineNumber = result.property("lineNumber").toInt();
    const auto messagePtr = MessageList::makeMessage(itemId,
        MessageType::ScriptError, message,
        toNativeCanonicalFilePath(QUrl(fileName).toLocalFile()), lineNumber);
    if (mSettingFirstError) {
        setFirstError(itemId, messagePtr);
    } else {
        mMessages += messagePtr;
    }
}

ScriptValueList ScriptEngine::evaluateValues(
    const QStringList &valueExpressions, ItemId itemId)
{
    auto values = QList<double>();
    for (const QString &valueExpression : valueExpressions) {

        // fast path, when expression is empty or a number
        if (valueExpression.isEmpty()) {
            values.append(0.0);
            continue;
        }
        auto ok = false;
        auto value = valueExpression.toDouble(&ok);
        if (ok) {
            values.append(value);
            continue;
        }
        values += evaluateValues(valueExpression, itemId);
    }
    return values;
}

ScriptValue ScriptEngine::evaluateValue(const QString &valueExpression,
    ItemId itemId)
{
    // fast path, when expression is empty or a number
    if (valueExpression.isEmpty())
        return 0.0;
    auto ok = false;
    auto value = valueExpression.toDouble(&ok);
    if (ok)
        return value;

    const auto values = evaluateValues(valueExpression, itemId);
    return (values.isEmpty() ? 0.0 : values.first());
}

int32_t ScriptEngine::evaluateInt(const QString &valueExpression, ItemId itemId)
{
    const auto value = evaluateValue(valueExpression, itemId);
    if (!std::isfinite(value))
        return 0;
    return static_cast<int32_t>(std::clamp(std::round(value),
        static_cast<ScriptValue>(std::numeric_limits<int32_t>::lowest()),
        static_cast<ScriptValue>(std::numeric_limits<int32_t>::max())));
}

uint32_t ScriptEngine::evaluateUInt(const QString &valueExpression,
    ItemId itemId)
{
    return static_cast<uint32_t>(
        std::max(evaluateInt(valueExpression, itemId), 0));
}

std::optional<uint32_t> ScriptEngine::evaluateUInt(
    const QString &valueExpression, ItemId itemId, uint32_t minimum,
    uint32_t maximum, const QString &name)
{
    Q_ASSERT(minimum <= maximum);
    const auto value = evaluateValue(valueExpression, itemId);
    if (!std::isfinite(value) || value < minimum || value > maximum
        || std::floor(value) != value) {
        mMessages.insert(itemId, MessageType::ScriptError,
            QStringLiteral("%1 must be an integer in [%2, %3]")
                .arg(name)
                .arg(minimum)
                .arg(maximum));
        return std::nullopt;
    }
    return static_cast<uint32_t>(value);
}

QJSEngine &ScriptEngine::jsEngine()
{
    Q_ASSERT(QThread::currentThread() == thread());
    return *mJsEngine;
}

void checkValueCount(int valueCount, int offset, int count, ItemId itemId,
    MessageList &messages)
{
    const auto allowSubset = (offset >= 0);
    if (!allowSubset) {
        // check that value counts match
        if (valueCount != count) {
            // allow setting 4 components of vec3
            if (valueCount != 4 || count != 3)
                messages.insert(itemId, MessageType::UniformComponentMismatch,
                    QString("(%1/%2)").arg(valueCount).arg(count));
        }
    } else {
        // check that there are enough values
        if (valueCount < count + offset)
            messages.insert(itemId, MessageType::UniformComponentMismatch,
                QString("(%1 < %2)").arg(valueCount).arg(count + offset));
    }
}
