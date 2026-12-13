
#include "LibraryScriptObject.h"
#include "scripting/ScriptValue64.h"
#include <QDir>
#include <QJSEngine>
#include <cmath>
#include <limits>

#define DLLREFLECT_IMPORT_IMPLEMENTATION
#include "dllreflect/include/dllreflect.h"

namespace {
    struct TypedArrayInfo
    {
        const char *name{};
        qsizetype elementSize{};
    };

    TypedArrayInfo getTypedArrayInfo(dllreflect::Type type)
    {
        switch (type) {
        case dllreflect::Type::Bool:   return { "Uint8Array", sizeof(bool) };
        case dllreflect::Type::Int8:   return { "Int8Array", sizeof(int8_t) };
        case dllreflect::Type::UInt8:  return { "Uint8Array", sizeof(uint8_t) };
        case dllreflect::Type::Int16:  return { "Int16Array", sizeof(int16_t) };
        case dllreflect::Type::UInt16: return { "Uint16Array", sizeof(uint16_t) };
        case dllreflect::Type::Int32:  return { "Int32Array", sizeof(int32_t) };
        case dllreflect::Type::UInt32: return { "Uint32Array", sizeof(uint32_t) };
        case dllreflect::Type::Float:  return { "Float32Array", sizeof(float) };
        case dllreflect::Type::Double: return { "Float64Array", sizeof(double) };
        default:                       return {};
        }
    }

    bool getNonNegativeInteger(const QJSValue &value, qsizetype *result)
    {
        if (!value.isNumber())
            return false;
        const auto number = value.toNumber();
        if (!std::isfinite(number) || std::floor(number) != number
            || number < 0
            || number
                > static_cast<double>(std::numeric_limits<qsizetype>::max()))
            return false;
        *result = static_cast<qsizetype>(number);
        return true;
    }

    bool getTypedArrayStorage(QJSEngine &engine, const QJSValue &value,
        dllreflect::Type type, QByteArray *storage, qsizetype *offset,
        uint64_t *count)
    {
        const auto info = getTypedArrayInfo(type);
        if (!info.name
            || !value.property("constructor")
                    .strictlyEquals(engine.globalObject().property(info.name)))
            return false;

        const auto storageVariant = value.property("buffer").toVariant();
        if (storageVariant.metaType() != QMetaType::fromType<QByteArray>())
            return false;
        *storage = storageVariant.toByteArray();

        auto byteLength = qsizetype{};
        auto length = qsizetype{};
        if (!getNonNegativeInteger(value.property("byteOffset"), offset)
            || !getNonNegativeInteger(
                value.property("byteLength"), &byteLength)
            || !getNonNegativeInteger(value.property("length"), &length)
            || length > std::numeric_limits<qsizetype>::max() / info.elementSize
            || byteLength != length * info.elementSize
            || *offset % info.elementSize != 0 || *offset > storage->size()
            || byteLength > storage->size() - *offset)
            return false;

        *count = static_cast<uint64_t>(length);
        return true;
    }

    QJSValue makeTypedArray(QJSEngine &engine, dllreflect::Type type,
        const dllreflect::Argument &argument)
    {
        const auto info = getTypedArrayInfo(type);
        if (!info.name || argument.count
                > static_cast<uint64_t>(
                    std::numeric_limits<qsizetype>::max() / info.elementSize))
            return QJSValue::UndefinedValue;

        const auto byteLength =
            static_cast<qsizetype>(argument.count) * info.elementSize;
        const auto bytes = QByteArray(
            static_cast<const char *>(argument.data), byteLength);
        const auto buffer = QJSValue(engine.toManagedValue(bytes));
        return engine.globalObject()
            .property(info.name)
            .callAsConstructor({ buffer });
    }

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

    auto borrowedArrayBuffers = QList<QByteArray>();
    borrowedArrayBuffers.reserve(function.argument_count);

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
                const auto allocate = [&](uint64_t count) {
                    argument.count = count;
                    argument.data = new quint64[count];
                    argument.free = [](void *data) {
                        delete[] static_cast<quint64 *>(data);
                    };
                };
                auto bytes = QByteArray{};
                if (getScriptValue64ArrayBytes(value, scriptType, &bytes)) {
                    allocate(static_cast<uint64_t>(bytes.size() / 8));
                    std::memcpy(
                        argument.data, bytes.constData(), bytes.size());
                    return true;
                }

                if (!value.isArray())
                    return conversionFailed();
                allocate(value.property("length").toUInt());
                auto data = static_cast<quint64 *>(argument.data);
                for (auto i = 0u; i < argument.count; ++i)
                    if (!getScriptValue64Bits(
                            value.property(static_cast<quint32>(i)),
                            scriptType, &data[i])) {
                        // call() frees the buffer via argument.free.
                        argument.count = 0;
                        return conversionFailed();
                    }
                return true;
            }

            auto storage = QByteArray();
            auto offset = qsizetype{};
            auto count = uint64_t{};
            if (getTypedArrayStorage(*mEngine, value, baseType, &storage,
                    &offset, &count)) {
                borrowedArrayBuffers.append(std::move(storage));
                argument.data = const_cast<char *>(
                    borrowedArrayBuffers.constLast().constData() + offset);
                argument.count = count;
                argument.free = nullptr;
                return true;
            }

            if (!value.isArray())
                return conversionFailed();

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
            case dllreflect::Type::Int64:
            case dllreflect::Type::UInt64:
            case dllreflect::Type::Void:   break;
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
            ADD(dllreflect::Type::Float, float, toFloat)
            ADD(dllreflect::Type::Double, double, toDouble)
#undef ADD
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
            result = makeTypedArray(*mEngine, baseType, argument);
            return !result.isUndefined() && !result.isError();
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
            ADD(dllreflect::Type::Float, float)
            ADD(dllreflect::Type::Double, double)
#undef ADD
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
        const auto absoluteFileName =
            QDir(searchPath).absoluteFilePath(fileName);
        if (library->load(qUtf16Printable(searchPath),
                qUtf16Printable(absoluteFileName)))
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
