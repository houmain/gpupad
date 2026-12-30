#include "ScriptEngine.h"
#include "message/MessageCapture.h"
#include "FileDialog.h"
#include "FileCache.h"
#include "Singletons.h"
#include "ScriptTimeout.h"
#include "objects/ConsoleScriptObject.h"
#include "objects/AppScriptObject.h"
#include "session/SessionModel.h"
#include "render/RenderSessionBase.h"
#include <QScopedValueRollback>
#include <QRegularExpression>
#include <QTextStream>
#include <QThread>
#include <QMutex>
#include <QJsonArray>

#if defined(QMLVIEW_ENABLED)
#  include <QQmlEngine>
#endif

namespace {
    QMutex gFirstErrorMutex;
    QMap<ItemId, MessagePtr> gFirstError;

    struct SessionLibrary {
        QString library;
        QString name;

        explicit SessionLibrary(const QString &entry)
        {
            const auto split = entry.lastIndexOf(" as ");
            library = entry.left(split).trimmed();
            if (split >= 0) {
                name = entry.mid(split + 4).trimmed();
            } else {
                name = QDir::fromNativeSeparators(library).section('/', -1);
                if (FileDialog::getFileExtension(name) == "js")
                    name.chop(3);
                name.replace('-', '_');
            }
        }
    };

    QJsonValue cacheKeyValue(const QJSValue &value, int depth = 0)
    {
        if (value.isBool())
            return value.toBool();
        if (value.isString())
            return value.toString();
        if (value.isNumber() && std::isfinite(value.toNumber()))
            return value.toNumber();
        // Copy arrays by value and bound recursion for cyclic input.
        if (!value.isArray() || depth >= 64)
            return QJsonValue::Undefined;
        auto array = QJsonArray();
        const auto size = value.property("length").toUInt();
        for (auto i = 0u; i < size; ++i) {
            const auto element = cacheKeyValue(value.property(i), depth + 1);
            if (element.isUndefined())
                return QJsonValue::Undefined;
            array.append(element);
        }
        return array;
    }

    QString expressionFunction(const QString &source)
    {
        // An arrow keeps global this and looks up globals on every call.
        return QStringLiteral("$ => { return (%1) }").arg(source);
    }

    bool canBatchExpression(const QString &source)
    {
        // Keep the whole batch on line one for error reporting. Leave
        // blocks and comments to the individual compiler.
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

ScriptEnginePtr ScriptEngine::makeAction(const QString &id,
    const QString &fileName)
{
    auto engine = make();
    engine->mActionId = id;
    engine->mAppScriptObject->mActionDirectory = QFileInfo(fileName).absolutePath();
    return engine;
}

void ScriptEngine::evaluateAction(const QString &source, const QString &fileName)
{
    // callAction can run a different action in the caller's engine.
    const auto guard = QScopedValueRollback(mAppScriptObject->mActionDirectory,
        QFileInfo(fileName).absolutePath());
    evaluateScript(source, fileName);
}

ScriptEnginePtr ScriptEngine::make(QThread *thread, QObject *parent)
{
    auto engine = ScriptEnginePtr(new ScriptEngine(parent));
    if (thread && thread != QThread::currentThread()) {
        engine->moveToThread(thread);
        QMetaObject::invokeMethod(
            engine.get(),
            [engine]() { engine->initialize(engine); },
            Qt::BlockingQueuedConnection);
    } else {
        engine->initialize(engine);
    }
    return engine;
}

ScriptEngine::ScriptEngine(QObject *parent)
    : QObject(parent)
    , mConsoleScriptObject(new ConsoleScriptObject(&mMessages, this))
{
}

void ScriptEngine::initialize(const ScriptEnginePtr &self)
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
    QJSEngine::setObjectOwnership(this, QJSEngine::CppOwnership);
    const auto methods = mJsEngine->newQObject(this);
    setGlobal("getLocalSize", methods.property("getLocalSize"));

    auto file = QFile(":/scripting/ScriptEngine.js");
    [[maybe_unused]] const auto result =
        file.open(QFile::ReadOnly | QFile::Text);
    Q_ASSERT(result);
    const auto helpers = mJsEngine->evaluate(QTextStream(&file).readAll());
    mLoadSessionLibrary = helpers.property("loadSessionLibrary");
    mVectorPrototype = helpers.property("vectorPrototype");
    mMakeItemLookup =
        helpers.property("makeLookup").call({ methods.property("item") });
    mExpressionArguments = { mMakeItemLookup.call({ 0 }) };
    Q_ASSERT(mExpressionArguments.first().isCallable());

    mAppScriptObject = new AppScriptObject(self);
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

void ScriptEngine::pushUniformScope()
{
    mUniformScopes.emplaceBack();
}

void ScriptEngine::popUniformScope(const Bindings *exported)
{
    mUniformScopes.removeLast();
    // Inline bindings stay visible until reapplied, including at the
    // beginning of the next iteration. Call-local values stay private.
    if (exported)
        for (const auto &uniform : exported->uniforms)
            mUniformScopes.last().insert(uniform.bindingItemId,
                UniformValue{ uniform.values, exported->invalidBindings.contains(uniform.bindingItemId) });
}

const ScriptValueList &ScriptEngine::UniformValue::read() const
{
    if (failed)
        MessageCapture::recordFailure();
    return values;
}

const ScriptEngine::UniformValue *ScriptEngine::findUniform(ItemId id) const
{
    for (auto it = mUniformScopes.crbegin(); it != mUniformScopes.crend(); ++it)
        if (auto value = it->constFind(id); value != it->cend())
            return &*value;
    return nullptr;
}

ScriptValueList ScriptEngine::evaluateUniform(const Binding &binding)
{
    const auto id = binding.id;
    if (mEvaluatingUniforms.contains(id)) {
        mJsEngine->throwError(QStringLiteral("Circular uniform dependency: %1").arg(binding.name));
        return {};
    }
    // Scripts can change any input between reads. Start caching only once
    // configuration is complete, with a fresh scope for each iteration.
    if (!mUniformScopes.isEmpty()) {
        const auto &scope = mUniformScopes.constLast();
        const auto it = scope.constFind(id);
        if (it != scope.cend())
            return it->read();
    }
    const auto failures = MessageCapture::failures();
    mEvaluatingUniforms.insert(id);
    const auto values = evaluateValues(binding.values, id);
    mEvaluatingUniforms.remove(id);
    if (!mUniformScopes.isEmpty())
        mUniformScopes.last().insert(id, UniformValue{ values, failures != MessageCapture::failures() });
    return values;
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
    const QString &fileName, ItemId itemId, ScriptType type)
{
    Q_ASSERT(QThread::currentThread() == thread());
    Q_ASSERT(isNativeCanonicalFilePath(fileName));
    const auto guardRunning = registerRunning();
    const auto guardConsole =
        mConsoleScriptObject->setLocation(itemId, fileName);
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    auto result = QJSValue();
    if (itemId && type == ScriptType::Script) {
        // Keep source line numbers and bind $ to the defining Script even
        // when a function it exports is called later from another scope.
        const auto source = QStringLiteral(
            "(function ($) {\"use strict\";%1\n})").arg(script);
        result = mJsEngine->evaluate(source, fileName);
        if (result.isCallable())
            result = result.callWithInstance(mJsEngine->globalObject(),
                { mMakeItemLookup.call({ itemId }) });
    } else {
        result = mJsEngine->evaluate(script, fileName);
    }
    if (type == ScriptType::Script)
        outputError(result, itemId);
    return result;
}

void ScriptEngine::beginEvaluation()
{
    Q_ASSERT(QThread::currentThread() == thread());
    mUniformScopes.clear();
    mReferencedItems.clear();
    // Keep the entire working set. A fixed-size LRU can miss on every
    // expression when a session visits more entries than fit in the cache.
    ++mEvaluation;
    if (mEvaluation % 2 == 1)
        mSessionExpressions.removeIf([this](auto it) {
            return mEvaluation - it.value().lastUsed > 2;
        });
}

QMap<QString, QString> ScriptEngine::sessionLibrarySources(const QStringList &libraries)
{
    auto sources = QMap<QString, QString>();
    const auto dirs = getApplicationDirectories(LibrariesDir);
    for (const auto &entry : libraries) {
        const auto [library, name] = SessionLibrary(entry);
        const auto file = mAppScriptObject->resolveLibrary(library, dirs);
        auto source = QString();
        if (file && !file->isEmpty() && mAppScriptObject->isPathAccessible(*file)
            && Singletons::fileCache().getSource(*file, &source))
            sources.insert(name, source);
    }
    return sources;
}

void ScriptEngine::loadSessionLibraries(const QStringList &libraries, ItemId itemId)
{
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    for (const auto &entry : libraries) {
        const auto [library, name] = SessionLibrary(entry);
        call(mLoadSessionLibrary, { library, name }, itemId);
    }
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

QJSValue ScriptEngine::evaluateExpression(const QString &source)
{
    auto temporary = SessionExpression{};
    auto &entry = mEvaluation ? mSessionExpressions[source] : temporary;
    // Terminate trailing line comments without shifting source lines.
    if (!entry.lastUsed)
        entry.function = mJsEngine->evaluate(expressionFunction(source + '\n'));
    entry.lastUsed = mEvaluation;
    const auto function = entry.function;
    return function.isCallable() ? function.call(mExpressionArguments) : function;
}

QJSValue ScriptEngine::getLocalSize() const
{
    const auto [x, y, z] = mLocalSize;
    if (!x || !y || !z) {
        mJsEngine->throwError(QStringLiteral(
            "getLocalSize requires a workGroups expression with a known local size"));
        return {};
    }
    return makeVector(mLocalSize);
}

QJSValue ScriptEngine::item(const QString &name, int scriptId)
{
    auto &app = *mAppScriptObject;
    if (!app.isSessionAvailable()) {
        app.throwJsError("Session not available");
        return {};
    }
    const auto &model = app.threadSessionModel();
    const auto origin = model.findItem(scriptId ? scriptId : app.mCurrentItemId);
    const auto reference = [&](ItemId id) {
        mReferencedItems.insert(id);
        return app.makeItemObject(id);
    };
    if (mDispatchBindings && castItem<Call>(origin))
        if (const auto id = mDispatchBindings->findBindingId(name))
            return reference(id);

    if (const auto item = findItemInScope(origin,
            [&](const Item &item) { return item.name == name; }))
        return reference(item->id);

    app.throwJsError(QStringLiteral("No item named '%1' in scope").arg(name));
    return {};
}

std::optional<std::array<uint32_t, 3>> ScriptEngine::evaluateDispatch(
    const QString &expression, ItemId itemId, const Bindings &bindings,
    std::array<uint32_t, 3> localSize)
{
    Q_ASSERT(QThread::currentThread() == thread());
    const auto guardRunning = registerRunning();
    const auto guardConsole = mConsoleScriptObject->setItemId(itemId);
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    const auto guardBindings = QScopedValueRollback(mDispatchBindings, &bindings);
    const auto guardLocal = QScopedValueRollback(mLocalSize, localSize);
    const auto result = evaluateExpression(expression);
    if (result.isError()) {
        outputError(result, itemId);
        return {};
    }

    auto size = std::array<uint32_t, 3>{ 1, 1, 1 };
    const auto length = result.isObject() ? result.property("length") : QJSValue(1);
    const auto count = length.toUInt();
    if (length.isNumber() && length.toNumber() == count && count && count <= 3) {
        auto i = 0u;
        for (; i < count; ++i) {
            const auto value = result.isObject() ? result.property(i) : result;
            if (!value.isNumber() || value.toNumber() != value.toUInt())
                break;
            size[i] = value.toUInt();
        }
        if (i == count)
            return size;
    }
    mMessages.insert(itemId, MessageType::ScriptError,
        "Expected one to three unsigned 32-bit integer dispatch dimensions");
    return {};
}

std::optional<bool> ScriptEngine::evaluateCondition(const QString &expression,
    ItemId itemId)
{
    const auto guardRunning = registerRunning();
    const auto guardConsole = mConsoleScriptObject->setItemId(itemId);
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    const auto result = evaluateExpression(expression);
    if (result.isError()) {
        outputError(result, itemId);
        return {};
    }
    return result.toBool();
}

QJsonValue ScriptEngine::evaluateCacheKey(const QString &expression, ItemId itemId)
{
    const auto guardRunning = registerRunning();
    const auto guardConsole = mConsoleScriptObject->setItemId(itemId);
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    const auto result = evaluateExpression(expression);
    if (result.isError()) {
        outputError(result, itemId);
        return QJsonValue::Undefined;
    }
    const auto key = cacheKeyValue(result);
    if (key.isUndefined())
        mMessages.insert(itemId, MessageType::ScriptError,
            "Expected a cache key of finite numbers, strings, booleans or arrays of these");
    return key;
}

void ScriptEngine::evaluateStatements(const QString &code, ItemId itemId)
{
    const auto guardRunning = registerRunning();
    const auto guardConsole = mConsoleScriptObject->setItemId(itemId);
    const auto guardItem = mAppScriptObject->setCurrentItemId(itemId);
    // Keep declarations local and reuse the expression cache and scoped $.
    const auto expression = QStringLiteral("(() => {\"use strict\";%1\n})()").arg(code);
    outputError(evaluateExpression(expression), itemId);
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

int ScriptEngine::evaluateLayoutValue(const QString &property, ItemId itemId)
{
    // The render model is read-only from layout resolution through command
    // execution. Each member has a stable address, even when two properties
    // have identical expressions. A nested $() read may resolve it first.
    const auto it = mLayoutValues.constFind(&property);
    if (it != mLayoutValues.cend())
        return it.value();
    const auto value = evaluateInt(property, itemId);
    if (mResolvingLayout)
        mLayoutValues.insert(&property, value);
    return value;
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
