#include "ItemScriptObject.h"
#include "AppScriptObject.h"
#include "FileCache.h"
#include "Singletons.h"
#include "SynchronizeLogic.h"
#include "scripting/IScriptRenderSession.h"
#include "scripting/ScriptEngine.h"
#include "scripting/ScriptValue64.h"
#include "session/SessionModel.h"
#include "render/EvaluatedProperties.h"
#include <QJSValueIterator>
#include <QMetaEnum>
#include <QtEndian>
#include <cmath>
#include <cstring>
#include <limits>

QJSValue FileItemScriptObject::openEditor()
{
    return mAppScriptObject.openItemEditor(mItemId);
}

QJSValue SourceScriptObject::getSource()
{
    const auto item = model().findItem<FileItem>(mItemId);
    if (!item || item->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(item->fileName))
        return { };
    auto source = QString();
    if (!Singletons::fileCache().getSource(item->fileName, &source))
        return { };
    return source;
}

void SourceScriptObject::setSource(QString source)
{
    const auto item = model().findItem<FileItem>(mItemId);
    if (!item)
        return mAppScriptObject.throwJsError("Invalid Shader or Script item");
    if (!item->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(item->fileName))
        return;
    mAppScriptObject.withSessionModel([id = mItemId, source,
                                          fileName = QString()](
                                          SessionModel &session) mutable {
        if (auto item = session.findItem<FileItem>(id)) {
            fileName = session.ensureFileName(*item, fileName);
            if (onMainThread())
                Singletons::fileCache().updateSource(item->fileName, source);
        }
    });
}

QJSValue ShaderScriptObject::processShader(QString processType)
{
    const auto shader = model().findItem<Shader>(mItemId);
    if (!shader || shader->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(shader->fileName))
        return { };
    const auto result = mAppScriptObject.processShader(shader->fileName,
        getSourceType(*shader), processType);
    return result.isValid()
        ? QJSValue(mAppScriptObject.jsEngine().toManagedValue(result))
        : QJSValue::UndefinedValue;
}

QJSValue BufferScriptObject::getDeviceHandle()
{
    const auto session = mAppScriptObject.mRenderSession;
    const auto handle = session && model().findItem<Buffer>(mItemId)
        ? session->getBufferHandle(mItemId)
        : 0;
    return makeScriptValue64(mAppScriptObject.jsEngine(), handle,
        ScriptValue64Type::Uint64);
}

QJSValue BufferScriptObject::getData()
{
    const auto buffer = model().findItem<Buffer>(mItemId);
    if (!buffer || buffer->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(buffer->fileName))
        return { };
    auto bytes = QByteArray{ };
    if (!Singletons::fileCache().getBinary(buffer->fileName, &bytes))
        return { };
    return mAppScriptObject.makeBinaryData(bytes);
}

// Only metadata is replayed on the main thread. The caller updates the
// shared file cache once, immediately after the first model update.
QString AppScriptObject::prepareDataWrite(ItemId fileId, ItemId blockId, int rowCount)
{
    const auto updated = withSessionModel(
        [fileId, blockId, rowCount, hint = QString()](SessionModel &session) mutable {
            if (auto file = session.findItem<FileItem>(fileId)) {
                if (auto block = session.findItem<Block>(blockId))
                    session.setField(block, SessionModel::BlockRowCount, rowCount);
                hint = session.ensureFileName(*file, hint);
            }
        });
    const auto file = updated ? threadSessionModel().findItem<FileItem>(fileId) : nullptr;
    return file ? file->fileName : QString();
}

void BufferScriptObject::setData(QJSValue data)
{
    const auto buffer = model().findItem<Buffer>(mItemId);
    if (!buffer)
        return mAppScriptObject.throwJsError("Invalid Buffer item");
    if (!buffer->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(buffer->fileName))
        return;

    auto bufferData = QByteArray();
    if (!mAppScriptObject.getBinaryData(data, &bufferData))
        return mAppScriptObject.throwJsError(
            "ArrayBuffer or typed array expected");

    auto blockId = ItemId{};
    auto rowCount = 0;
    if (buffer->items.size() == 1) {
        const auto block = castItem<Block>(buffer->items[0]);
        const auto stride = getBlockStride(*block);
        if (stride <= 0)
            return mAppScriptObject.throwJsError(
                "Buffer structure not defined");
        if (bufferData.size() % stride)
            return mAppScriptObject.throwJsError(
                "Data size is not a multiple of Buffer stride");
        blockId = block->id;
        rowCount = bufferData.size() / stride;
    }

    const auto fileName = mAppScriptObject.prepareDataWrite(mItemId, blockId, rowCount);
    if (!fileName.isEmpty())
        Singletons::fileCache().updateBinary(fileName, bufferData);
}

QJSValue TextureScriptObject::getDeviceHandle()
{
    const auto session = mAppScriptObject.mRenderSession;
    const auto handle = session && model().findItem<Texture>(mItemId)
        ? session->getTextureHandle(mItemId)
        : 0;
    return makeScriptValue64(mAppScriptObject.jsEngine(), handle,
        ScriptValue64Type::Uint64);
}

QJSValue TextureScriptObject::getData()
{
    const auto texture = model().findItem<Texture>(mItemId);
    if (!texture || texture->fileName.isEmpty()
        || !mAppScriptObject.verifyPathAccess(texture->fileName))
        return { };
    auto data = TextureData{ };
    const auto source = MediaSource{ texture->fileName, texture->sourceType,
        texture->target,
        QSize(texture->width.toInt(), texture->height.toInt()) };
    if (!Singletons::fileCache().getTexture(source, &data))
        return { };
    const auto dataSize = data.getLevelSize(0);
    const auto textureBytes = data.getData(0, 0, 0);
    if (!textureBytes || dataSize < 0)
        return { };
    return mAppScriptObject.makeBinaryData(
        QByteArray(reinterpret_cast<const char *>(textureBytes), dataSize));
}

void TextureScriptObject::setData(QJSValue data)
{
    const auto texture = model().findItem<Texture>(mItemId);
    if (!texture)
        return mAppScriptObject.throwJsError("Invalid Texture item");
    if (!texture->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(texture->fileName))
        return;

    auto bytes = QByteArray();
    if (!mAppScriptObject.getBinaryData(data, &bytes))
        return mAppScriptObject.throwJsError(
            "ArrayBuffer or typed array expected");

    auto textureData = TextureData();
    if (!textureData.create(texture->target, texture->format,
            texture->width.toInt(), texture->height.toInt(),
            texture->depth.toInt(), texture->layers.toInt()))
        return mAppScriptObject.throwJsError("Cannot create Texture data");

    const auto dataSize = textureData.getLevelSize(0);
    if (bytes.size() != dataSize)
        return mAppScriptObject.throwJsError(
            QString("Texture data size is %1 bytes; expected %2")
                .arg(bytes.size())
                .arg(dataSize));
    auto destination = textureData.getWriteonlyData(0, 0, 0);
    if (!destination)
        return mAppScriptObject.throwJsError("Cannot access Texture data");
    std::memcpy(destination, bytes.constData(), static_cast<size_t>(dataSize));

    const auto fileName = mAppScriptObject.prepareDataWrite(mItemId);
    if (!fileName.isEmpty())
        Singletons::fileCache().updateTexture(fileName, textureData);
}

void BlockScriptObject::setData(QJSValue data)
{
    auto bytes = QByteArray();
    if (!mAppScriptObject.getBinaryData(data, &bytes))
        return mAppScriptObject.throwJsError(
            "ArrayBuffer or typed array expected");
    writeData(bytes);
}

struct BlockScriptObject::RowLayout
{
    struct RowField
    {
        QString name;
        Field::DataType type;
        int offset;
        int count;
        bool operator==(const RowField &) const = default;
    };

    ItemId bufferId{};
    QString offset;
    QList<RowField> fields;
    QHash<QString, int> indices;
    int stride{};

    QString initialize(const Block *block)
    {
        if (!block || block->items.empty())
            return "Block structure not defined";
        bufferId = block->parent->id;
        offset = block->offset;
        for (const auto *item : block->items) {
            const auto &field = *castItem<Field>(item);
            if (indices.contains(field.name))
                return "Duplicate Field name: " + field.name;
            const auto end = getFieldEndOffset(field, stride);
            if (!end)
                return "Invalid layout for Field " + field.name;
            indices.insert(field.name, fields.size());
            fields.append({ field.name, field.dataType, stride, field.count });
            stride = end;
        }
        return {};
    }

    bool operator==(const RowLayout &) const = default;
};

void BlockScriptObject::writeData(const QByteArray &bufferData, const RowLayout *layout)
{
    const auto block = model().findItem<Block>(mItemId);
    if (!block)
        return mAppScriptObject.throwJsError("Invalid Block item");
    const auto buffer = castItem<Buffer>(block->parent);
    if (!buffer)
        return mAppScriptObject.throwJsError("Invalid Block parent");
    if (!buffer->fileName.isEmpty()
        && !mAppScriptObject.verifyPathAccess(buffer->fileName))
        return;

    // Reading row properties can run JavaScript that edits the destination.
    if (layout) {
        auto current = RowLayout();
        if (!current.initialize(block).isEmpty() || current != *layout)
            return mAppScriptObject.throwJsError("Block layout changed while reading rows");
    }
    const auto stride = layout ? layout->stride : getBlockStride(*block);
    if (stride <= 0)
        return mAppScriptObject.throwJsError("Block structure not defined");
    if (bufferData.size() % stride)
        return mAppScriptObject.throwJsError(
            "Data size is not a multiple of Block stride");
    const auto rowCount = bufferData.size() / stride;

    // A Script writes at the current offset, before the next layout exists.
    const auto offset = onMainThread()
        ? Singletons::synchronizeLogic().evaluateBlockProperties(*block).offset
        : this->offset();
    if (offset < 0
        || bufferData.size() > std::numeric_limits<int>::max() - offset)
        return mAppScriptObject.throwJsError(
            "Block data exceeds the supported size");
    const auto fileName = mAppScriptObject.prepareDataWrite(buffer->id, mItemId, rowCount);
    if (!fileName.isEmpty())
        Singletons::fileCache().updateBinaryRange(fileName, offset, bufferData);
}

namespace {
    template <typename F>
    auto withFieldType(Field::DataType type, F f)
    {
        using Type = Field::DataType;
        switch (type) {
        case Type::Int8:   return f.template operator()<qint8>();
        case Type::Int16:  return f.template operator()<qint16>();
        case Type::Int32:  return f.template operator()<qint32>();
        case Type::Int64:  return f.template operator()<qint64>();
        case Type::Uint8:  return f.template operator()<quint8>();
        case Type::Uint16: return f.template operator()<quint16>();
        case Type::Uint32: return f.template operator()<quint32>();
        case Type::Uint64: return f.template operator()<quint64>();
        case Type::Float:  return f.template operator()<float>();
        case Type::Double: return f.template operator()<double>();
        }
        Q_UNREACHABLE();
    }

    template <typename T>
    constexpr auto scalarType64 = std::is_signed_v<T>
        ? ScriptValue64Type::Int64
        : ScriptValue64Type::Uint64;

    template <typename T>
    bool writeScalar(char *dest, const QJSValue &value)
    {
        if constexpr (std::is_integral_v<T> && sizeof(T) == 8) {
            auto bits = quint64{ };
            if (!getScriptValue64Bits(value, scalarType64<T>, &bits))
                return false;
            qToUnaligned(bits, dest);
        } else {
            if (!value.isNumber())
                return false;
            const auto v = value.toNumber();
            if constexpr (std::is_integral_v<T>)
                if (std::trunc(v) != v || v < std::numeric_limits<T>::min()
                    || v > std::numeric_limits<T>::max())
                    return false;
            qToUnaligned(static_cast<T>(v), dest);
        }
        return true;
    }

    template <typename T>
    QJSValue readScalar(QJSEngine &engine, const char *src)
    {
        if constexpr (std::is_integral_v<T> && sizeof(T) == 8)
            return makeScriptValue64(engine, qFromUnaligned<quint64>(src),
                scalarType64<T>);
        else
            return QJSValue(qFromUnaligned<T>(src));
    }
} // namespace

void BlockScriptObject::setRows(QJSValue rows)
{
    if (!rows.isArray())
        return mAppScriptObject.throwJsError("Expected an array of rows");
    auto layout = RowLayout();
    if (const auto error = layout.initialize(model().findItem<Block>(mItemId));
        !error.isEmpty())
        return mAppScriptObject.throwJsError(error);
    const auto count = rows.property("length").toUInt();
    const auto size = qint64(count) * layout.stride;
    if (size > std::numeric_limits<int>::max())
        return mAppScriptObject.throwJsError(
            "Block data exceeds the supported size");
    auto bytes = QByteArray(size, '\0');
    for (auto i = 0u; i < count; ++i) {
        const auto row = rows.property(i);
        if (!row.isObject() || row.isArray() || row.isCallable())
            return mAppScriptObject.throwJsError(
                QString("Expected an object at row %1").arg(i));
        auto it = QJSValueIterator(row);
        while (it.hasNext()) {
            it.next();
            const auto index = layout.indices.value(it.name(), -1);
            if (index < 0)
                return mAppScriptObject.throwJsError(
                    QString("Unknown Field '%1' at row %2")
                        .arg(it.name())
                        .arg(i));
            const auto &field = layout.fields[index];
            const auto value = it.value();
            auto *dest = bytes.data() + i * layout.stride + field.offset;
            const auto ok = withFieldType(field.type, [&]<typename T>() {
                if (field.count == 1)
                    return writeScalar<T>(dest, value);
                if (!value.isObject()
                    || !value.property("length").strictlyEquals(field.count))
                    return false;
                for (auto j = 0; j < field.count; ++j)
                    if (!writeScalar<T>(dest + j * sizeof(T),
                            value.property(j)))
                        return false;
                return true;
            });
            if (!ok) {
                auto expected = QString::fromLatin1(
                    QMetaEnum::fromType<Field::DataType>().valueToKey(
                        field.type));
                if (field.count > 1)
                    expected += QString("[%1]").arg(field.count);
                return mAppScriptObject.throwJsError(
                    QString("Expected %1 for Field '%2' at row %3")
                        .arg(expected, field.name)
                        .arg(i));
            }
        }
    }
    writeData(bytes, &layout);
}

QJSValue BlockScriptObject::getRows(QJSValue first, QJSValue count)
{
    auto &engine = mAppScriptObject.jsEngine();
    const auto fail = [&](const QString &message) {
        engine.throwError(message);
        return QJSValue();
    };
    const auto block = model().findItem<Block>(mItemId);
    auto layout = RowLayout();
    if (const auto error = layout.initialize(block); !error.isEmpty())
        return fail(error);
    const auto fileName = castItem<Buffer>(block->parent)->fileName;
    const auto range = onMainThread()
        ? Singletons::synchronizeLogic().evaluateBlockProperties(*block)
        : BlockLayout{ offset(), rowCount() };
    const auto start = first.isUndefined() ? 0 : first.toInt();
    if (start < 0 || start > range.rowCount
        || (!first.isUndefined() && !first.strictlyEquals(start)))
        return fail("Invalid Block row range");
    const auto n = count.isUndefined() ? range.rowCount - start : count.toInt();
    if (n < 0 || n > range.rowCount - start
        || (!count.isUndefined() && !count.strictlyEquals(n)))
        return fail("Invalid Block row range");
    if (!n)
        return engine.newArray();
    auto bytes = QByteArray();
    if (fileName.isEmpty() || !mAppScriptObject.verifyPathAccess(fileName)
        || !Singletons::fileCache().getBinary(fileName, &bytes))
        return { };
    if (range.offset < 0
        || range.offset + qint64(start + n) * layout.stride > bytes.size())
        return fail("Block rows exceed available Buffer data");

    auto rows = engine.newArray(n);
    for (auto i = 0; i < n; ++i) {
        auto row = engine.newObject();
        const auto *data = bytes.constData() + range.offset
            + qsizetype(start + i) * layout.stride;
        for (const auto &field : layout.fields) {
            const auto *src = data + field.offset;
            row.setProperty(field.name,
                withFieldType(field.type, [&]<typename T>() {
                    if (field.count == 1)
                        return readScalar<T>(engine, src);
                    auto values = QJSValueList();
                    values.reserve(field.count);
                    for (auto j = 0; j < field.count; ++j)
                        values.append(
                            readScalar<T>(engine, src + j * sizeof(T)));
                    return mAppScriptObject.engine().makeVector(values);
                }));
        }
        rows.setProperty(i, row);
    }
    return rows;
}
