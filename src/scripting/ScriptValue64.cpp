#include "ScriptValue64.h"

#include <QJSEngine>
#include <cmath>
#include <limits>

namespace {
    QString scalarName(ScriptValue64Type type)
    {
        return type == ScriptValue64Type::Int64 ? QStringLiteral("Int64")
                                                : QStringLiteral("Uint64");
    }

    QString arrayName(ScriptValue64Type type)
    {
        return type == ScriptValue64Type::Int64 ? QStringLiteral("Int64Array")
                                                : QStringLiteral("Uint64Array");
    }

    bool getUInt32(const QJSValue &value, quint32 *result)
    {
        if (!value.isNumber())
            return false;
        const auto number = value.toNumber();
        if (!std::isfinite(number) || std::floor(number) != number
            || number < 0
            || number > std::numeric_limits<quint32>::max())
            return false;
        *result = static_cast<quint32>(number);
        return true;
    }

    bool getNonNegativeInteger(const QJSValue &value, qsizetype *result)
    {
        if (!value.isNumber())
            return false;
        const auto number = value.toNumber();
        if (!std::isfinite(number) || std::floor(number) != number
            || number < 0
            || number > static_cast<double>(std::numeric_limits<qsizetype>::max()))
            return false;
        *result = static_cast<qsizetype>(number);
        return true;
    }
} // namespace

QJSValue makeScriptValue64(
    QJSEngine &engine, quint64 bits, ScriptValue64Type type)
{
    const auto constructor = engine.globalObject().property(scalarName(type));
    Q_ASSERT(constructor.isCallable());
    return constructor.callAsConstructor(
        { QJSValue(static_cast<quint32>(bits)),
            QJSValue(static_cast<quint32>(bits >> 32)) });
}

QJSValue makeScriptValue64Array(QJSEngine &engine, const QByteArray &bytes,
    ScriptValue64Type type)
{
    const auto constructor = engine.globalObject().property(arrayName(type));
    Q_ASSERT(constructor.isCallable());
    return constructor.callAsConstructor(
        { QJSValue(engine.toManagedValue(bytes)) });
}

bool getScriptValue64Bits(const QJSValue &value,
    ScriptValue64Type type, quint64 *bits)
{
    if (value.property("_gpupad64Type").toString() != scalarName(type))
        return false;

    quint32 low{};
    quint32 high{};
    if (!getUInt32(value.property("low"), &low)
        || !getUInt32(value.property("high"), &high))
        return false;
    *bits = (static_cast<quint64>(high) << 32) | low;
    return true;
}

bool getScriptValue64ArrayBytes(const QJSValue &value,
    ScriptValue64Type type, QByteArray *bytes)
{
    if (value.property("_gpupad64ArrayType").toString() != arrayName(type))
        return false;

    const auto storageVariant = value.property("buffer").toVariant();
    if (storageVariant.metaType() != QMetaType::fromType<QByteArray>())
        return false;
    const auto storage = storageVariant.toByteArray();

    qsizetype offset{};
    qsizetype size{};
    qsizetype length{};
    if (!getNonNegativeInteger(value.property("byteOffset"), &offset)
        || !getNonNegativeInteger(value.property("byteLength"), &size)
        || !getNonNegativeInteger(value.property("length"), &length)
        || length > std::numeric_limits<qsizetype>::max() / 8
        || size != length * 8 || offset % 8 != 0 || offset > storage.size()
        || size > storage.size() - offset)
        return false;

    *bytes = storage.mid(offset, size);
    return true;
}
