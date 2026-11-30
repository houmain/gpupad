
#include "LibraryScriptObject.h"
#include "scripting/ScriptValue64.h"
#include <QJSEngine>
#include <limits>

#define DLLREFLECT_IMPORT_IMPLEMENTATION
#include "dllreflect/include/dllreflect.h"

namespace {
    template <typename T, typename S>
    void writeValue(void *data, const S &value)
    {
        *static_cast<T *>(data) = static_cast<T>(value);
    }

    void copyString(dllreflect::Argument &argument, const QString &string)
    {
        const auto utf8 = string.toUtf8();
        argument.count = utf8.size();
        argument.data = new char[argument.count];
        argument.free = [](void *data) { delete[] static_cast<char *>(data); };
        std::memcpy(argument.data, utf8.constData(), argument.count);
    }

    QJSValue copyString(const dllreflect::Argument &argument)
    {
        if (argument.count == 0)
            return {};
        return QString::fromUtf8(static_cast<const char *>(argument.data),
            argument.count);
    }
} // namespace

LibraryScriptObject_Opaque::LibraryScriptObject_Opaque(
    std::shared_ptr<void> library, dllreflect::Argument &&argument,
    QObject *parent)
    : QObject(parent)
    , mLibrary(std::move(library))
    , mArgument(std::move(argument))
{
    setObjectName(QStringLiteral("Opaque%1")
                      .arg(static_cast<int>(mArgument.type)
                          & ~static_cast<int>(dllreflect::TypeFlags::opaque)));
}

LibraryScriptObject_Opaque::~LibraryScriptObject_Opaque()
{
    if (mArgument.free)
        mArgument.free(mArgument.data);
}

bool LibraryScriptObject_Opaque::checkType(dllreflect::Type type) const
{
    return (type == mArgument.type);
}

//-------------------------------------------------------------------------

LibraryScriptObject_Array::LibraryScriptObject_Array(QJSEngine *jsEngine,
    std::shared_ptr<void> library, dllreflect::Argument &&argument,
    QObject *parent)
    : QObject(parent)
    , mJsEngine(jsEngine)
    , mLibrary(std::move(library))
    , mArgument(std::move(argument))
{
    setObjectName("Array");
}

LibraryScriptObject_Array::~LibraryScriptObject_Array()
{
    if (mArgument.free)
        mArgument.free(mArgument.data);
}

QJSValue LibraryScriptObject_Array::toArray() const
{
    auto result = mJsEngine->newArray();
    const auto baseType = base(mArgument.type);
    switch (baseType) {
#define ADD(TYPE, T)                                               \
    case TYPE: {                                                   \
        const auto begin = static_cast<const T *>(mArgument.data); \
        for (auto i = 0u; i < mArgument.count; ++i)                \
            result.setProperty(i, begin[i]);                       \
        break;                                                     \
    }

        ADD(dllreflect::Type::Bool, bool)
        ADD(dllreflect::Type::Char, char)
        ADD(dllreflect::Type::Int8, int8_t)
        ADD(dllreflect::Type::UInt8, uint8_t)
        ADD(dllreflect::Type::Int16, int16_t)
        ADD(dllreflect::Type::UInt16, uint16_t)
        ADD(dllreflect::Type::Int32, int32_t)
        ADD(dllreflect::Type::UInt32, uint32_t)
    case dllreflect::Type::Int64: {
        const auto begin = static_cast<const int64_t *>(mArgument.data);
        for (auto i = 0u; i < mArgument.count; ++i)
            result.setProperty(i, makeScriptValue64(*mJsEngine,
                static_cast<quint64>(begin[i]), ScriptValue64Type::Int64));
        break;
    }
    case dllreflect::Type::UInt64: {
        const auto begin = static_cast<const uint64_t *>(mArgument.data);
        for (auto i = 0u; i < mArgument.count; ++i)
            result.setProperty(i, makeScriptValue64(*mJsEngine, begin[i],
                ScriptValue64Type::Uint64));
        break;
    }
        ADD(dllreflect::Type::Float, float)
        ADD(dllreflect::Type::Double, double)
#undef ADD
    case dllreflect::Type::Void: break;
    }
    return result;
}

//-------------------------------------------------------------------------

LibraryScriptObject_Callable::LibraryScriptObject_Callable(QJSEngine *engine,
    std::shared_ptr<dllreflect::Library> library, QObject *parent)
    : QObject(parent)
    , mEngine(engine)
    , mLibrary(std::move(library))
{
}

LibraryScriptObject_Callable::~LibraryScriptObject_Callable() = default;

QJSValue LibraryScriptObject_Callable::call(int index, QJSValue arguments)
{
    const auto &interface = mLibrary->get_interface();
    if (index < 0 || index >= static_cast<int>(interface.function_count))
        return {};

    const auto &function = interface.functions[index];
    const auto argumentCount = arguments.property("length").toInt();
    if (!arguments.isArray()
        || argumentCount != static_cast<int>(function.argument_count)) {
        mEngine->throwError(QStringLiteral(
            "invalid argument count to '%1' (%2 provided, %3 expected)")
                                .arg(function.name)
                                .arg(argumentCount)
                                .arg(function.argument_count));
        return {};
    }

    const auto getArgument = [&](size_t index, dllreflect::Argument &argument) {
        const auto value = arguments.property(static_cast<quint32>(index));
        const auto conversionFailed = [&]() {
            mEngine->throwError(
                QStringLiteral("conversion of '%1' %2. argument failed")
                    .arg(function.name)
                    .arg(index + 1));
            return false;
        };
        if (argument.type & dllreflect::TypeFlags::array) {
            const auto baseType = base(argument.type);
            if (baseType == dllreflect::Type::Char) {
                copyString(argument, value.toString());
                return true;
            }

            if (baseType == dllreflect::Type::Int64
                || baseType == dllreflect::Type::UInt64) {
                const auto scriptType = baseType == dllreflect::Type::Int64
                    ? ScriptValue64Type::Int64
                    : ScriptValue64Type::Uint64;
                auto bytes = QByteArray{};
                if (getScriptValue64ArrayBytes(value, scriptType, &bytes)) {
                    argument.count = static_cast<uint64_t>(bytes.size() / 8);
                    if (scriptType == ScriptValue64Type::Int64) {
                        argument.data = new int64_t[argument.count];
                        argument.free = [](void *data) {
                            delete[] static_cast<int64_t *>(data);
                        };
                    } else {
                        argument.data = new uint64_t[argument.count];
                        argument.free = [](void *data) {
                            delete[] static_cast<uint64_t *>(data);
                        };
                    }
                    std::memcpy(
                        argument.data, bytes.constData(), bytes.size());
                    return true;
                }

                if (!value.isArray())
                    return conversionFailed();
                argument.count = value.property("length").toUInt();
                if (scriptType == ScriptValue64Type::Int64) {
                    auto data = new int64_t[argument.count];
                    for (auto i = 0u; i < argument.count; ++i) {
                        auto bits = quint64{};
                        if (!getScriptValue64Bits(
                                value.property(static_cast<quint32>(i)),
                                scriptType, &bits)) {
                            delete[] data;
                            argument.count = 0;
                            return conversionFailed();
                        }
                        std::memcpy(&data[i], &bits, sizeof(bits));
                    }
                    argument.data = data;
                    argument.free = [](void *data) {
                        delete[] static_cast<int64_t *>(data);
                    };
                } else {
                    auto data = new uint64_t[argument.count];
                    for (auto i = 0u; i < argument.count; ++i)
                        if (!getScriptValue64Bits(
                                value.property(static_cast<quint32>(i)),
                                scriptType, &data[i])) {
                            delete[] data;
                            argument.count = 0;
                            return conversionFailed();
                        }
                    argument.data = data;
                    argument.free = [](void *data) {
                        delete[] static_cast<uint64_t *>(data);
                    };
                }
                return true;
            }

            const auto list = value.toVariant().toList();
            argument.count = list.size();

            switch (baseType) {
#define ADD(TYPE, T, GET)                                                    \
    case TYPE: {                                                             \
        argument.data = new T[argument.count];                               \
        auto pos = static_cast<T *>(argument.data);                          \
        for (const auto &value : list)                                       \
            *pos++ = value.GET();                                            \
        argument.free = [](void *data) { delete[] static_cast<T *>(data); }; \
        break;                                                               \
    }
                ADD(dllreflect::Type::Bool, bool, toUInt)
                ADD(dllreflect::Type::Char, int8_t, toUInt)
                ADD(dllreflect::Type::Int8, int8_t, toInt)
                ADD(dllreflect::Type::UInt8, uint8_t, toUInt)
                ADD(dllreflect::Type::Int16, int16_t, toInt)
                ADD(dllreflect::Type::UInt16, uint16_t, toUInt)
                ADD(dllreflect::Type::Int32, int32_t, toInt)
                ADD(dllreflect::Type::UInt32, uint32_t, toUInt)
                ADD(dllreflect::Type::Float, float, toFloat)
                ADD(dllreflect::Type::Double, double, toDouble)
#undef ADD
            case dllreflect::Type::Void: break;
            }
            return true;
        }

        if (argument.type & dllreflect::TypeFlags::opaque) {
            auto opaque = qvariant_cast<Opaque *>(value.toVariant());
            if (opaque && opaque->checkType(argument.type)) {
                argument = opaque->argument();
                argument.free = nullptr;
                return true;
            }
            return conversionFailed();
        }

        auto ok = false;
        const auto variant = value.toVariant();
        switch (argument.type) {
#define ADD(TYPE, T, GET)                                        \
    case TYPE: {                                                 \
        writeValue<T>(argument.data, variant.GET(&ok));          \
        break;                                                   \
    }
            ADD(dllreflect::Type::Bool, bool, toUInt)
            ADD(dllreflect::Type::Char, int8_t, toUInt)
            ADD(dllreflect::Type::Int8, int8_t, toInt)
            ADD(dllreflect::Type::UInt8, uint8_t, toUInt)
            ADD(dllreflect::Type::Int16, int16_t, toInt)
            ADD(dllreflect::Type::UInt16, uint16_t, toUInt)
            ADD(dllreflect::Type::Int32, int32_t, toInt)
            ADD(dllreflect::Type::UInt32, uint32_t, toUInt)
        case dllreflect::Type::Int64:
        case dllreflect::Type::UInt64: {
            auto bits = quint64{};
            const auto scriptType = argument.type == dllreflect::Type::Int64
                ? ScriptValue64Type::Int64
                : ScriptValue64Type::Uint64;
            ok = getScriptValue64Bits(value, scriptType, &bits);
            if (ok)
                std::memcpy(argument.data, &bits, sizeof(bits));
            break;
        }
            ADD(dllreflect::Type::Float, float, toFloat)
            ADD(dllreflect::Type::Double, double, toDouble)
#undef ADD
        case dllreflect::Type::Void: break;
        }
        return ok ? true : conversionFailed();
    };

    auto result = QJSValue{};
    const auto writeResult = [&](dllreflect::Argument &argument) {
        if (argument.type & dllreflect::TypeFlags::array) {
            const auto baseType = base(argument.type);

            if (baseType == dllreflect::Type::Char) {
                result = copyString(argument);
                return result.isString();
            }
            if (baseType == dllreflect::Type::Int64
                || baseType == dllreflect::Type::UInt64) {
                if (argument.count
                    > static_cast<uint64_t>(
                        std::numeric_limits<qsizetype>::max() / 8))
                    return false;
                const auto bytes = QByteArray(
                    static_cast<const char *>(argument.data),
                    static_cast<qsizetype>(argument.count * 8));
                result = makeScriptValue64Array(*mEngine, bytes,
                    baseType == dllreflect::Type::Int64
                        ? ScriptValue64Type::Int64
                        : ScriptValue64Type::Uint64);
                return !result.isError();
            }
            result = mEngine->newQObject(
                new Array(mEngine, mLibrary, std::exchange(argument, {})));
            return true;
        }

        if (argument.type & dllreflect::TypeFlags::opaque) {
            result = mEngine->newQObject(
                new Opaque(mLibrary, std::exchange(argument, {})));
            return true;
        }

        auto ok = false;
        switch (argument.type) {

#define ADD(TYPE, T)                                               \
    case TYPE: {                                                   \
        result = QJSValue(*static_cast<const T *>(argument.data)); \
        ok = true;                                                 \
        break;                                                     \
    }

            ADD(dllreflect::Type::Bool, bool)
            ADD(dllreflect::Type::Char, char)
            ADD(dllreflect::Type::Int8, int8_t)
            ADD(dllreflect::Type::UInt8, uint8_t)
            ADD(dllreflect::Type::Int16, int16_t)
            ADD(dllreflect::Type::UInt16, uint16_t)
            ADD(dllreflect::Type::Int32, int32_t)
            ADD(dllreflect::Type::UInt32, uint32_t)
        case dllreflect::Type::Int64:
            result = makeScriptValue64(*mEngine,
                static_cast<quint64>(
                    *static_cast<const int64_t *>(argument.data)),
                ScriptValue64Type::Int64);
            ok = !result.isError();
            break;
        case dllreflect::Type::UInt64:
            result = makeScriptValue64(*mEngine,
                *static_cast<const uint64_t *>(argument.data),
                ScriptValue64Type::Uint64);
            ok = !result.isError();
            break;
            ADD(dllreflect::Type::Float, float)
            ADD(dllreflect::Type::Double, double)
#undef ADD

        case dllreflect::Type::Void: ok = true; break;
        }
        if (!ok)
            mEngine->throwError(QJSValue::GenericError,
                QStringLiteral("conversion of '%1' result failed")
                    .arg(function.name));
        return ok;
    };
    auto callBuffer = dllreflect::CallBuffer{};
    const auto succeeded =
        dllreflect::call(function, getArgument, writeResult, &callBuffer);
    for (auto &argument : callBuffer.args)
        if (argument.free)
            argument.free(argument.data);
    if (!succeeded)
        return {};
    return result;
}

//-------------------------------------------------------------------------

LibraryScriptObject::LibraryScriptObject(QObject *parent)
    : QQmlPropertyMap(this, parent)
{
}

bool LibraryScriptObject::load(QJSEngine *engine, const QString &fileName,
    const QStringList &searchPaths)
{
    setObjectName(fileName);
    auto library = std::make_unique<dllreflect::Library>();

    for (const auto &searchPath : searchPaths) {
#if !defined(_WIN32)
        if (library->load(qUtf8Printable(searchPath), qUtf8Printable(fileName)))
            break;
#else
        if (library->load(qUtf16Printable(searchPath),
                qUtf16Printable(fileName)))
            break;
#endif
    }
    if (!library->loaded())
        return false;

    // QQmlPropertyMap is needed for populating functions dynamically, which can
    // not have Q_INVOKABLE functions, therefore delegating to separate object
    const auto &interface = library->get_interface();
    engine->globalObject().setProperty("_lib",
        engine->newQObject(new LibraryScriptObject_Callable(engine,
            std::move(library), this)));

    // capture temporary global _lib in functions which all forward to
    // 'call' with corresponding index
    const auto callMethodScript =
        QStringLiteral("(lib => (...args) => lib.call(%1, [...args]))(_lib)");
    for (auto i = 0u; i < interface.function_count; ++i)
        insert(interface.functions[i].name,
            QVariant::fromValue(engine->evaluate(callMethodScript.arg(i))));

    engine->globalObject().deleteProperty("_lib");
    freeze();

    return true;
}
