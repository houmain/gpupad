#include "AppScriptObject.h"
#include "ItemScriptObject.h"
#include "SynchronizeLogic.h"
#include "FileCache.h"
#include "Singletons.h"
#include "editors/EditorManager.h"
#include "editors/source/SourceEditor.h"
#include "session/SessionModel.h"
#include "LibraryScriptObject.h"
#include "../IScriptRenderSession.h"
#include "render/ProcessSource.h"
#include <QApplication>
#include <QFloat16>
#include <QJSEngine>
#include <QTextStream>
#include <limits>
#include <cstring>
#include <type_traits>
#include <utility>

namespace {
    struct Int64
    {
        int64_t v;
        Int64(const QString &string) { v = string.toLongLong(); }
    };

    struct Uint64
    {
        uint64_t v;
        Uint64(const QString &string) { v = string.toULongLong(); }
    };

    QByteArray toByteArray(const QJSValue &data, const Block &block)
    {
        auto elementTypes = std::vector<Field::DataType>();
        auto padding = std::vector<int>();
        for (auto item : block.items) {
            auto column = static_cast<const Field *>(item);
            for (auto i = 0; i < column->count; ++i) {
                elementTypes.push_back(column->dataType);
                padding.push_back(0);
            }
            if (column->padding) {
                if (padding.empty())
                    return { };
                padding.back() += column->padding;
            }
        }
        if (elementTypes.empty())
            return { };

        auto bytes = QByteArray();
        if (auto array = qobject_cast<const LibraryScriptObject_Array *>(
                data.toQObject())) {

            const auto rowCount = array->length() / elementTypes.size();
            bytes.resize(getBlockStride(block) * rowCount);

            const auto writeRows = [&](const auto *values) {
                auto pos = bytes.data();
                const auto write = [&](auto v) {
                    std::memcpy(pos, &v, sizeof(v));
                    pos += sizeof(v);
                };
                auto index = 0u;
                for (auto i = 0u; i < rowCount; ++i) {
                    for (auto j = 0u; j < elementTypes.size(); ++j, ++index) {
                        const auto value = values[index];
                        switch (elementTypes[j]) {
#define ADD(TYPE, T)                  \
    case TYPE: {                      \
        write(static_cast<T>(value)); \
    } break;
                            ADD(Field::DataType::Int8, int8_t)
                            ADD(Field::DataType::Uint8, uint8_t)
                            ADD(Field::DataType::Int16, int16_t)
                            ADD(Field::DataType::Uint16, uint16_t)
                            ADD(Field::DataType::Int32, int32_t)
                            ADD(Field::DataType::Uint32, uint32_t)
                            ADD(Field::DataType::Int64, int64_t)
                            ADD(Field::DataType::Uint64, uint64_t)
                            ADD(Field::DataType::Float, float)
                            ADD(Field::DataType::Double, double)
#undef ADD
                        }
                        for (auto i = 0; i < padding[j]; ++i)
                            write(uint8_t{ 0 });
                    }
                }
            };

            switch (array->type()) {
#define ADD(TYPE, T)                 \
    case TYPE: {                     \
        writeRows(array->data<T>()); \
    } break;
                ADD(dllreflect::Type::Bool, bool)
                ADD(dllreflect::Type::Char, char)
                ADD(dllreflect::Type::Int8, int8_t)
                ADD(dllreflect::Type::UInt8, uint8_t)
                ADD(dllreflect::Type::Int16, int16_t)
                ADD(dllreflect::Type::UInt16, uint16_t)
                ADD(dllreflect::Type::Int32, int32_t)
                ADD(dllreflect::Type::UInt32, uint32_t)
                ADD(dllreflect::Type::Int64, int64_t)
                ADD(dllreflect::Type::UInt64, uint64_t)
                ADD(dllreflect::Type::Float, float)
                ADD(dllreflect::Type::Double, double)
#undef ADD
            case dllreflect::Type::Void: break;
            }
        } else if (data.isArray()) {
            // there does not seems to be a way to access e.g. Float32Array directly...
            const auto rowCount = data.property("length").toInt()
                / elementTypes.size();
            bytes.resize(getBlockStride(block) * rowCount);

            auto pos = bytes.data();
            const auto write = [&](auto v) {
                std::memcpy(pos, &v, sizeof(v));
                pos += sizeof(v);
            };

            auto index = 0u;
            for (auto i = 0u; i < rowCount; ++i) {
                for (auto j = 0u; j < elementTypes.size(); ++j, ++index) {
                    const auto value = data.property(index);
                    switch (elementTypes[j]) {
#define ADD(TYPE, T, GET)                   \
    case TYPE: {                            \
        write(static_cast<T>(value.GET())); \
    } break;
                        ADD(Field::DataType::Int8, int8_t, toInt)
                        ADD(Field::DataType::Uint8, uint8_t, toUInt)
                        ADD(Field::DataType::Int16, int16_t, toInt)
                        ADD(Field::DataType::Uint16, uint16_t, toUInt)
                        ADD(Field::DataType::Int32, int32_t, toInt)
                        ADD(Field::DataType::Uint32, uint32_t, toUInt)
                        ADD(Field::DataType::Int64, Int64, toString)
                        ADD(Field::DataType::Uint64, Uint64, toString)
                        ADD(Field::DataType::Float, float, toNumber)
                        ADD(Field::DataType::Double, double, toNumber)
#undef ADD
                    }
                    for (auto i = 0; i < padding[j]; ++i)
                        write(uint8_t{ 0 });
                }
            }
        }
        return bytes;
    } // namespace

    template <typename T>
    T readValue(const char *data)
    {
        auto value = T{ };
        std::memcpy(&value, data, sizeof(value));
        return value;
    }

    QJSValue fromByteArray(
        QJSEngine &engine, const QByteArray &bytes, const Block &block)
    {
        const auto stride = getBlockStride(block);
        if (stride <= 0)
            return QJSValue::UndefinedValue;

        auto componentCount = 0;
        for (const auto item : block.items)
            componentCount += static_cast<const Field *>(item)->count;
        const auto rowCount = bytes.size() / stride;
        const auto valueCount = static_cast<quint64>(rowCount)
            * static_cast<quint64>(componentCount);
        if (valueCount > std::numeric_limits<quint32>::max())
            return QJSValue::UndefinedValue;

        auto result = engine.newArray(static_cast<quint32>(valueCount));
        auto resultIndex = quint32{ };
        for (auto row = 0; row < rowCount; ++row) {
            const auto *pos = bytes.constData() + row * stride;
            for (const auto item : block.items) {
                const auto &field = *static_cast<const Field *>(item);
                for (auto component = 0; component < field.count;
                     ++component) {
                    switch (field.dataType) {
#define ADD(TYPE, T)                                                   \
    case TYPE:                                                         \
        result.setProperty(resultIndex++,                              \
            static_cast<double>(readValue<T>(pos)));                   \
        pos += sizeof(T);                                              \
        break
                        ADD(Field::DataType::Int8, int8_t);
                        ADD(Field::DataType::Uint8, uint8_t);
                        ADD(Field::DataType::Int16, int16_t);
                        ADD(Field::DataType::Uint16, uint16_t);
                        ADD(Field::DataType::Int32, int32_t);
                        ADD(Field::DataType::Uint32, uint32_t);
                        ADD(Field::DataType::Float, float);
                        ADD(Field::DataType::Double, double);
#undef ADD
                    case Field::DataType::Int64:
                        result.setProperty(resultIndex++,
                            QString::number(readValue<int64_t>(pos)));
                        pos += sizeof(int64_t);
                        break;
                    case Field::DataType::Uint64:
                        result.setProperty(resultIndex++,
                            QString::number(readValue<uint64_t>(pos)));
                        pos += sizeof(uint64_t);
                        break;
                    }
                }
                pos += field.padding;
            }
        }
        return result;
    }

    template <typename T>
    double normalize(T value)
    {
        if constexpr (std::is_signed_v<T>) {
            return std::max(static_cast<double>(value)
                    / static_cast<double>(std::numeric_limits<T>::max()),
                -1.0);
        } else {
            return static_cast<double>(value)
                / static_cast<double>(std::numeric_limits<T>::max());
        }
    }

    QJSValue fromTextureData(QJSEngine &engine, const TextureData &texture)
    {
        const auto dataType = getTextureDataType(texture.format());
        if (dataType == TextureDataType::Packed
            || dataType == TextureDataType::Compressed)
            return QJSValue::UndefinedValue;

        const auto componentCount = getTextureComponentCount(texture.format());
        const auto valueCount = static_cast<quint64>(texture.width())
            * static_cast<quint64>(texture.height())
            * static_cast<quint64>(texture.depth())
            * static_cast<quint64>(componentCount);
        if (valueCount > std::numeric_limits<quint32>::max())
            return QJSValue::UndefinedValue;

        const auto normalized =
            (getTextureSampleType(texture.format())
                == TextureSampleType::Normalized
                || getTextureSampleType(texture.format())
                    == TextureSampleType::Normalized_sRGB);
        const auto *base = reinterpret_cast<const char *>(
            texture.getData(0, 0, 0));
        if (!base)
            return QJSValue::UndefinedValue;

        auto result = engine.newArray(static_cast<quint32>(valueCount));
        auto resultIndex = quint32{ };
        for (auto z = 0; z < texture.depth(); ++z)
            for (auto y = 0; y < texture.height(); ++y) {
                auto pos = base
                    + (z * texture.height() + y)
                        * texture.getLevelStride(0);
                for (auto x = 0;
                     x < texture.width() * componentCount; ++x) {
                    switch (dataType) {
#define ADD(TYPE, T)                                                   \
    case TYPE: {                                                       \
        const auto value = readValue<T>(pos);                          \
        result.setProperty(resultIndex++,                              \
            normalized ? normalize(value) : static_cast<double>(value)); \
        pos += sizeof(T);                                              \
    } break
                        ADD(TextureDataType::Int8, int8_t);
                        ADD(TextureDataType::Int16, int16_t);
                        ADD(TextureDataType::Int32, int32_t);
                        ADD(TextureDataType::Uint8, uint8_t);
                        ADD(TextureDataType::Uint16, uint16_t);
                        ADD(TextureDataType::Uint32, uint32_t);
#undef ADD
                    case TextureDataType::Float16: {
                        const auto value = readValue<qfloat16>(pos);
                        result.setProperty(
                            resultIndex++, static_cast<double>(value));
                        pos += sizeof(qfloat16);
                    } break;
                    case TextureDataType::Float32: {
                        const auto value = readValue<float>(pos);
                        result.setProperty(
                            resultIndex++, static_cast<double>(value));
                        pos += sizeof(float);
                    } break;
                    case TextureDataType::Packed:
                    case TextureDataType::Compressed: Q_UNREACHABLE();
                    }
                }
            }
        return result;
    }

    template <typename T>
    T denormalize(double number)
    {
        if (number < 0)
            return static_cast<T>(
                std::min(-number, 1.0) * std::numeric_limits<T>::min());
        return static_cast<T>(
            std::min(number, 1.0) * std::numeric_limits<T>::max());
    }

    TextureData toTextureData(const QJSValue &data, const Texture &texture)
    {
        auto textureData = TextureData();
        if (!textureData.create(texture.target, texture.format,
                texture.width.toInt(), texture.height.toInt(),
                texture.depth.toInt(), texture.layers.toInt()))
            return { };

        const auto components = getTextureComponentCount(texture.format);
        auto base = textureData.getWriteonlyData(0, 0, 0);
        if (!base)
            return { };
        auto dataIndex = 0;
        for (auto z = 0; z < textureData.depth(); ++z)
            for (auto y = 0; y < textureData.height(); ++y) {
                auto pos = base
                    + (z * textureData.height() + y)
                        * textureData.getLevelStride(0);
                const auto write = [&](auto v) {
                    std::memcpy(pos, &v, sizeof(v));
                    pos += sizeof(v);
                };
                for (auto x = 0;
                     x < textureData.width() * components;
                     ++x, ++dataIndex) {
                    const auto value = data.property(dataIndex);
                    switch (textureData.format()) {
            case Texture::Format::R8_UNorm:
            case Texture::Format::RG8_UNorm:
            case Texture::Format::RGB8_UNorm:
            case Texture::Format::RGBA8_UNorm:
                write(denormalize<uint8_t>(value.toNumber()));
                break;

            case Texture::Format::R8U:
            case Texture::Format::RG8U:
            case Texture::Format::RGB8U:
            case Texture::Format::RGBA8U:
                write(static_cast<uint8_t>(value.toUInt()));
                break;

            case Texture::Format::R16_UNorm:
            case Texture::Format::RG16_UNorm:
            case Texture::Format::RGB16_UNorm:
            case Texture::Format::RGBA16_UNorm:
                write(denormalize<uint16_t>(value.toNumber()));
                break;

            case Texture::Format::R16U:
            case Texture::Format::RG16U:
            case Texture::Format::RGB16U:
            case Texture::Format::RGBA16U:
                write(static_cast<uint16_t>(value.toUInt()));
                break;

            case Texture::Format::R32U:
            case Texture::Format::RG32U:
            case Texture::Format::RGB32U:
            case Texture::Format::RGBA32U:
                write(static_cast<uint32_t>(value.toUInt()));
                break;

            case Texture::Format::R8_SNorm:
            case Texture::Format::RG8_SNorm:
            case Texture::Format::RGB8_SNorm:
            case Texture::Format::RGBA8_SNorm:
                write(denormalize<uint8_t>(value.toNumber()));
                break;

            case Texture::Format::R8I:
            case Texture::Format::RG8I:
            case Texture::Format::RGB8I:
            case Texture::Format::RGBA8I:
                write(static_cast<int8_t>(value.toInt()));
                break;

            case Texture::Format::R16_SNorm:
            case Texture::Format::RG16_SNorm:
            case Texture::Format::RGB16_SNorm:
            case Texture::Format::RGBA16_SNorm:
                write(denormalize<int16_t>(value.toNumber()));
                break;

            case Texture::Format::R16I:
            case Texture::Format::RG16I:
            case Texture::Format::RGB16I:
            case Texture::Format::RGBA16I:
                write(static_cast<int16_t>(value.toInt()));
                break;

            case Texture::Format::R32I:
            case Texture::Format::RG32I:
            case Texture::Format::RGB32I:
            case Texture::Format::RGBA32I:
                write(static_cast<int32_t>(value.toInt()));
                break;

            case Texture::Format::R16F:
            case Texture::Format::RG16F:
            case Texture::Format::RGB16F:
            case Texture::Format::RGBA16F:
                write(static_cast<qfloat16>(value.toNumber()));
                break;

            case Texture::Format::R32F:
            case Texture::Format::RG32F:
            case Texture::Format::RGB32F:
            case Texture::Format::RGBA32F:
                write(static_cast<float>(value.toNumber()));
                break;

                    default: return { };
                    }
                }
            }
        return textureData;
    }

} // namespace

bool AppScriptObject::isSessionAvailable() const
{
    return (onMainThread() || mRenderSession);
}

SessionModel &AppScriptObject::threadSessionModel()
{
    if (onMainThread()) {
        return Singletons::sessionModel();
    } else {
        Q_ASSERT(mRenderSession);
        return mRenderSession->sessionModelCopy();
    }
}

void AppScriptObject::setSelection(const QModelIndexList &selectedIndices)
{
    auto itemIds = QList<ItemId>();
    for (const auto &index : selectedIndices)
        itemIds.append(threadSessionModel().getItem(index).id);
    mSelectionProperty = makeItemArray(itemIds);
}

void AppScriptObject::withSessionModel(UpdateSessionFunction &&updateFunction)
{
    if (onMainThread()) {
        updateFunction(Singletons::sessionModel());
    } else {
        Q_ASSERT(mRenderSession);
        updateFunction(mRenderSession->sessionModelCopy());
        mPendingSessionUpdates.push_back(std::move(updateFunction));
    }
}

void AppScriptObject::beginBackgroundUpdate(IScriptRenderSession *renderSession)
{
    Q_ASSERT(!onMainThread());
    mRenderSession = renderSession;
}

void AppScriptObject::endBackgroundUpdate()
{
    Q_ASSERT(!onMainThread());
    mRenderSession = nullptr;
}

void AppScriptObject::applyBackgroundUpdates()
{
    Q_ASSERT(onMainThread());

    auto &session = Singletons::sessionModel();
    if (!mPendingSessionUpdates.empty()) {
        session.beginUndoMacro("Script");
        for (const auto &update : mPendingSessionUpdates)
            update(session);
        mPendingSessionUpdates.clear();
        session.endUndoMacro();
    }

    Singletons::fileCache().synchronizeEditors();
}

QJSValue AppScriptObject::session()
{
    if (!isSessionAvailable()) {
        throwJsError("Session not available");
        return QJSValue::UndefinedValue;
    }

    return makeItemObject(sessionRootItem().id);
}

const Item &AppScriptObject::sessionRootItem()
{
    const auto &session = threadSessionModel();
    for (auto item = session.findItem(mCurrentItemId); item;
        item = item->parent) {
        if (item->type == Item::Type::Component)
            return *item;
    }
    return session.sessionItem();
}

std::shared_ptr<void> AppScriptObject::setCurrentItemId(ItemId itemId)
{
    const auto previousItemId = std::exchange(mCurrentItemId, itemId);
    return std::shared_ptr<void>(nullptr,
        [this, previousItemId](void *) { mCurrentItemId = previousItemId; });
}

JsonObject AppScriptObject::toJsonObject(const QJSValue &value)
{
    if (auto object = value.toQObject()) {
        // create JSON object from ItemObject
        if (const auto item = qobject_cast<const QQmlPropertyMap *>(object)) {
            auto jsonObject = JsonObject();
            const auto keys = item->keys();
            for (const auto &key : keys)
                jsonObject[jsonKey(key)] = jsonFromVariant(item->value(key));
            return jsonObject;
        }
        return { };
    }
    const auto json = jsonFromVariant(value.toVariant());
    const auto object = jsonObject(json);
    return (object ? *object : JsonObject());
}

QJSValue AppScriptObject::insertItemAt(const Item *parent, int row,
    QJSValue object)
{
    auto id = object.property("id").toInt();
    if (!id) {
        // update ID inplace
        id = threadSessionModel().getNextItemId();
        object.setProperty("id", id);
    }

    const auto update = toJsonObject(object);
    if (update.empty()) {
        throwJsError("Invalid object");
        return QJSValue::UndefinedValue;
    }

    withSessionModel(
        [parentId = parent->id, row, update](SessionModel &session) {
            const auto parent = session.getIndex(session.findItem(parentId));
            session.dropJson({ update }, row, parent);
        });
    updateItemProperties(parent);

    return makeItemObject(id);
}

QJSValue AppScriptObject::insertItem(QJSValue parentIdent, QJSValue object)
{
    const auto parent = (parentIdent.isUndefined()
            ? &sessionRootItem()
            : findSessionItem(parentIdent));
    if (!parent) {
        throwJsError("Invalid parent");
        return QJSValue::UndefinedValue;
    }
    return insertItemAt(parent, parent->items.size(), object);
}

QJSValue AppScriptObject::insertBeforeItem(QJSValue siblingIdent,
    QJSValue object)
{
    const auto sibling = findSessionItem(siblingIdent);
    if (!sibling || !sibling->parent) {
        throwJsError("Invalid sibling");
        return QJSValue::UndefinedValue;
    }
    const auto parent = sibling->parent;
    const auto row = parent->items.indexOf(sibling);
    return insertItemAt(parent, row, object);
}

QJSValue AppScriptObject::insertAfterItem(QJSValue siblingIdent,
    QJSValue object)
{
    const auto sibling = findSessionItem(siblingIdent);
    if (!sibling || !sibling->parent) {
        throwJsError("Invalid sibling");
        return QJSValue::UndefinedValue;
    }
    const auto parent = sibling->parent;
    const auto row = parent->items.indexOf(sibling) + 1;
    return insertItemAt(parent, row, object);
}

void AppScriptObject::replaceItems(QJSValue parentIdent, QJSValue array)
{
    const auto count = array.property("length").toInt();
    auto update = JsonArray();
    for (auto i = 0; i < count; ++i)
        if (!array.property(i).isUndefined()) {
            const auto object = toJsonObject(array.property(i));
            if (object.empty()) {
                throwJsError("Invalid object");
                return;
            }
            update.push_back(object);
        }

    const auto parent = findSessionItem(parentIdent);
    if (!parent)
        return;

    // collect Items in current list
    struct ItemInfo
    {
        ItemId id;
        Item::Type type;
        bool hasItems;
    };
    auto unusedItems = std::vector<ItemInfo>();
    for (const auto &item : parent->items)
        unusedItems.push_back(
            ItemInfo{ item->id, item->type, !item->items.empty() });

    // remove Items contained in new list
    for (auto i = 0u; i < update.size(); ++i) {
        const auto &object = update[i].get_ref<const JsonObject &>();
        if (const auto id = jsonValue<int>(object, "id")) {
            const auto it = std::find_if(unusedItems.begin(), unusedItems.end(),
                [&](const ItemInfo &item) { return item.id == id; });
            if (it != unusedItems.end())
                unusedItems.erase(it);
        }
    }

    // reuse Items with same type and no sub items
    for (auto i = 0u; i < update.size(); ++i) {
        auto object = update[i].get_ref<const JsonObject &>();
        if (!jsonValue<int>(object, "id")) {
            const auto type =
                getItemTypeByName(jsonValue<QString>(object, "type"));
            const auto it = std::find_if(unusedItems.begin(), unusedItems.end(),
                [&](const ItemInfo &item) {
                    return item.type == type && !item.hasItems;
                });
            if (it != unusedItems.end()) {
                object["id"] = it->id;
                update[i] = object;
                unusedItems.erase(it);
            }
        }
    }

    withSessionModel(
        [parentId = parent->id, update, unusedItems](SessionModel &session) {
            for (const auto &item : unusedItems)
                session.deleteItem(session.getIndex(session.findItem(item.id)));
            const auto parent = session.getIndex(session.findItem(parentId));
            session.dropJson(update, session.rowCount(parent), parent);
        });

    updateItemProperties(parent);

    // update id in place
    Q_ASSERT(parent->items.size() == static_cast<int>(update.size()));
    for (auto i = 0; i < parent->items.size(); ++i)
        array.property(i).setProperty("id", parent->items[i]->id);
}

QModelIndex AppScriptObject::getOriginIndex(QJSValue originIdent)
{
    const auto &session = threadSessionModel();
    if (originIdent.isUndefined())
        return session.getIndex(&sessionRootItem());

    const auto origin = findSessionItem(originIdent);
    if (!origin) {
        throwJsError("Invalid origin");
        return { };
    }
    return session.getIndex(origin);
}

const Item *AppScriptObject::findSessionItem(QJSValue itemIdent,
    const QModelIndex &originIndex, bool searchSubItems)
{
    const auto &session = threadSessionModel();
    if (itemIdent.isString())
        return session.findItemByPath(originIndex, itemIdent.toString());

    if (itemIdent.isCallable()) {
        auto result = std::add_pointer_t<const Item>{ };
        const auto callback = [&](const Item &item) {
            if (!result && item.type != Item::Type::Root)
                if (callFunction(itemIdent, makeItemObject(item.id)).toBool())
                    result = session.findItem(item.id);
        };
        if (searchSubItems) {
            session.forEachItem(originIndex, callback);
        } else {
            session.forEachItemDirect(originIndex, callback);
        }
        return result;
    }

    const auto itemId = (itemIdent.isNumber()
            ? static_cast<ItemId>(itemIdent.toNumber())
            : itemIdent.property("id").toInt());
    if (!itemId || !session.findItem(itemId))
        return nullptr;
    return session.findItem(itemId);
}

const Item *AppScriptObject::findSessionItem(QJSValue itemIdent)
{
    const auto &session = threadSessionModel();
    return findSessionItem(itemIdent, session.getIndex(&sessionRootItem()),
        true);
}

QList<const Item *> AppScriptObject::findSessionItems(QJSValue itemIdent,
    const QModelIndex &originIndex, bool searchSubItems)
{
    auto items = QList<const Item *>();
    if (itemIdent.isCallable()) {
        const auto callback = [&](const Item &item) {
            if (item.type != Item::Type::Root) {
                auto itemObject = makeItemObject(item.id);
                if (callFunction(itemIdent, itemObject).toBool())
                    items.append(&item);
            }
        };
        if (searchSubItems) {
            threadSessionModel().forEachItem(originIndex, callback);
        } else {
            threadSessionModel().forEachItemDirect(originIndex, callback);
        }
    } else {
        if (auto item = findSessionItem(itemIdent, originIndex, searchSubItems))
            items.append(item);
    }
    return items;
}

QJSValue AppScriptObject::makeItemObject(ItemId itemId)
{
    Q_ASSERT(itemId);
    auto &[object, jsValue] = mItemObjects[itemId];
    if (!object) {
        object = new ItemScriptObject(this, itemId);
        jsValue = jsEngine().newQObject(object);
    }
    return jsValue;
}

QJSValue AppScriptObject::makeItemArray(const QList<ItemId> &itemIds)
{
    auto array = jsEngine().newArray(itemIds.size());
    auto i = 0u;
    for (auto id : itemIds)
        array.setProperty(i++, makeItemObject(id));
    return array;
}

QJSValue AppScriptObject::makeItemArray(const QList<const Item *> &items)
{
    auto array = jsEngine().newArray(items.size());
    auto i = 0u;
    for (auto item : items)
        array.setProperty(i++, makeItemObject(item->id));
    return array;
}

QJSValue AppScriptObject::makeItemArray(const QList<Item *> &items)
{
    auto array = jsEngine().newArray(items.size());
    auto i = 0u;
    for (auto item : items)
        array.setProperty(i++, makeItemObject(item->id));
    return array;
}

void AppScriptObject::handleItemAdded(const Item *item)
{
    updateItemTracking(item, false);
}

void AppScriptObject::handleItemModified(const Item *item)
{
    if (isSessionAvailable())
        updateItemProperties(item);

    updateItemTracking(item, false);
}

void AppScriptObject::handleItemRemoved(const Item *item)
{
    updateItemTracking(item, true);
}

bool AppScriptObject::itemMatchesFilter(const Item *item,
    const ItemTracking &tracking)
{
    auto parent = item->parent;
    if (!parent || parent->id != tracking.originId) {
        if (!tracking.searchSubItems)
            return false;

        for (;;) {
            parent = parent->parent;
            if (!parent)
                return false;
            if (parent->id == tracking.originId)
                break;
        }
    }

    const auto &itemIdent = tracking.itemIdent;
    if (itemIdent.isCallable())
        return callFunction(itemIdent, makeItemObject(item->id)).toBool();

    const auto itemId = (itemIdent.isNumber()
            ? static_cast<ItemId>(itemIdent.toNumber())
            : itemIdent.property("id").toInt());
    return (item->id == itemId);
}

void AppScriptObject::updateItemTracking(const Item *item, bool removed)
{
    for (auto &[id, tracking] : mItemTrackings) {
        const auto matches = itemMatchesFilter(item, tracking);
        const auto added = tracking.addedItemIds.contains(item->id);
        auto action = "modified";
        if ((removed && !added) || (!matches && !added)) {
            continue;
        } else if ((removed && added) || (!matches && added)) {
            tracking.addedItemIds.remove(item->id);
            action = "removed";
        } else if (matches && !added) {
            tracking.addedItemIds.insert(item->id);
            action = "added";
        }
        auto itemObject = makeItemObject(item->id);
        callFunction(tracking.callback, itemObject, action);
    }
}

void AppScriptObject::updateItemProperties(const Item *item)
{
    if (!item)
        return;

    const auto it = mItemObjects.find(item->id);
    if (it != mItemObjects.end())
        if (!it->second.object->updateProperties())
            mItemObjects.erase(it);
}

QJSValue AppScriptObject::getParentItem(QJSValue itemIdent)
{
    const auto item = findSessionItem(itemIdent);
    if (!item || !item->parent || !item->parent->id)
        return QJSValue::UndefinedValue;

    return makeItemObject(item->parent->id);
}

QJSValue AppScriptObject::findItem(QJSValue itemIdent, QJSValue originIdent,
    bool searchSubItems)
{
    const auto originIndex = getOriginIndex(originIdent);
    if (!originIndex.isValid())
        return QJSValue::UndefinedValue;

    if (auto item = findSessionItem(itemIdent, originIndex, searchSubItems))
        return makeItemObject(item->id);

    return QJSValue::UndefinedValue;
}

QJSValue AppScriptObject::findItems(QJSValue itemIdent, QJSValue originIdent,
    bool searchSubItems)
{
    const auto originIndex = getOriginIndex(originIdent);
    if (!originIndex.isValid())
        return QJSValue::UndefinedValue;

    return makeItemArray(
        findSessionItems(itemIdent, originIndex, searchSubItems));
}

QJSValue AppScriptObject::trackItems(QJSValue itemIdent, QJSValue originIdent,
    bool searchSubItems, QJSValue callback)
{
    if (!callback.isCallable()) {
        throwJsError("Callable expected");
        return QJSValue::UndefinedValue;
    }

    const auto originIndex = getOriginIndex(originIdent);
    if (!originIndex.isValid())
        return QJSValue::UndefinedValue;

    const auto items = findSessionItems(itemIdent, originIndex, searchSubItems);
    auto itemIds = QSet<ItemId>();
    for (const auto *item : items) {
        auto itemObject = makeItemObject(item->id);
        callFunction(callback, itemObject, "added");
        itemIds.insert(item->id);
    }

    const auto index = mNextItemTrackingIndex++;
    mItemTrackings[index] = {
        .itemIdent = itemIdent,
        .callback = callback,
        .originId = threadSessionModel().getItemId(originIndex),
        .searchSubItems = searchSubItems,
        .addedItemIds = itemIds,
    };
    return index;
}

void AppScriptObject::untrackItems(int trackingIndex)
{
    mItemTrackings.erase(trackingIndex);
}

void AppScriptObject::loadSession(QString fileName)
{
    if (!onMainThread())
        return throwJsError(
            "Sessions can only be loaded from a main-thread script");

    auto &sync = Singletons::synchronizeLogic();
    sync.setEvaluationMode(EvaluationMode::Paused);
    sync.finishEvaluation();

    Singletons::editorManager().closeAllEditors(false);
    closeSession();

    fileName = toNativeCanonicalAbsoluteFilePath(fileName);
    if (!Singletons::sessionModel().load(fileName))
        return throwJsError("Loading session failed: " + fileName);

    sync.handleSessionFileNameChanged(fileName);
}

void AppScriptObject::saveSession(QString fileName)
{
    if (!onMainThread())
        return throwJsError(
            "Sessions can only be saved from a main-thread script");

    fileName = toNativeCanonicalAbsoluteFilePath(fileName);
    auto &sync = Singletons::synchronizeLogic();
    if (!sync.saveSession(fileName))
        return throwJsError("Saving session failed: " + fileName);

    sync.handleSessionFileNameChanged(fileName);
}

void AppScriptObject::closeSession()
{
    if (!onMainThread())
        return throwJsError(
            "Sessions can only be closed from a main-thread script");

    mItemTrackings.clear();
    Singletons::synchronizeLogic().handleSessionFileNameChanged({ });
    for (const auto &[id, item] : mItemObjects)
        item.object->deleteLater();
    mItemObjects.clear();
    clearItems(threadSessionModel().sessionItem().id);
}

QJSValue AppScriptObject::getItemProperties(QJSValue itemIdent)
{
    const auto item = findSessionItem(itemIdent);
    if (!item) {
        throwJsError("Invalid item");
        return QJSValue::UndefinedValue;
    }
    return jsEngine().toScriptValue(threadSessionModel().itemProperties(*item));
}

void AppScriptObject::clearItems(QJSValue parentIdent)
{
    const auto parent = findSessionItem(parentIdent);
    if (!parent)
        return throwJsError("Invalid parent");

    withSessionModel([parentId = parent->id](SessionModel &session) {
        const auto index = session.getIndex(session.findItem(parentId));
        if (index.isValid())
            session.removeRows(0, session.rowCount(index), index);
    });
    updateItemProperties(parent);
}

void AppScriptObject::deleteItem(QJSValue itemIdent)
{
    const auto item = findSessionItem(itemIdent);
    if (!item)
        return;

    const auto parent = item->parent;
    withSessionModel([itemId = item->id](SessionModel &session) {
        const auto index = session.getIndex(session.findItem(itemId));
        if (index.isValid())
            session.deleteItem(index);
    });
    updateItemProperties(parent);
}

QJSValue AppScriptObject::openEditor(QString fileName)
{
    fileName = getAbsolutePath(fileName);
    if (auto editor = tryGetEditorObject(fileName); !editor.isUndefined())
        return editor;

    auto opened = false;
    dispatchToMainThread([&, onMainThread = onMainThread()]() {
        if (fileName.endsWith(".qml", Qt::CaseInsensitive)) {
            const auto enginePtr = (onMainThread ? mEnginePtr.lock() : nullptr);
            const auto editor =
                Singletons::editorManager().openQmlView(fileName, enginePtr);
            opened = static_cast<bool>(editor);
        } else {
            opened = static_cast<bool>(
                Singletons::editorManager().openEditor(fileName));
        }
    });
    return (opened ? getEditorObject(fileName) : QJSValue::UndefinedValue);
}

QJSValue AppScriptObject::openItemEditor(QJSValue itemIdent)
{
    const auto item = findSessionItem<FileItem>(itemIdent);
    if (!item)
        return QJSValue::UndefinedValue;

    const auto fileName = std::make_shared<QString>();
    withSessionModel(
        [itemId = item->id, fileName](SessionModel &session) mutable {
            if (const auto item = session.findItem<FileItem>(itemId)) {
                *fileName = session.ensureFileName(*item, *fileName);

                if (onMainThread()) {
                    auto &editors = Singletons::editorManager();
                    editors.setAutoRaise(false);
                    editors.openEditor(*item);
                    editors.setAutoRaise(true);
                }
            }
        });
    if (fileName->isEmpty())
        return { };
    return openEditor(*fileName);
}

void AppScriptObject::setBufferData(QJSValue itemIdent, QJSValue data)
{
    const auto buffer = findSessionItem<Buffer>(itemIdent);
    if (!buffer)
        return throwJsError("Invalid Buffer item");

    if (buffer->items.empty() || buffer->items[0]->items.empty())
        return throwJsError("Buffer structure not defined");

    const auto block = castItem<Block>(buffer->items[0]);

    const auto bufferData = toByteArray(data, *block);
    if (bufferData.isNull())
        return throwJsError("Invalid data");

    const auto rowCount = bufferData.size() / getBlockStride(*block);

    withSessionModel([bufferId = buffer->id, bufferData, rowCount,
                         fileName = QString(),
                         cacheUpdated = false](SessionModel &session) mutable {
        if (auto buffer = session.findItem<Buffer>(bufferId)) {
            if (buffer->items.size() == 1) {
                const auto block = castItem<Block>(buffer->items[0]);
                session.setField(block, SessionModel::BlockRowCount, rowCount);
            }
            fileName = session.ensureFileName(*buffer, fileName);
            if (!std::exchange(cacheUpdated, true))
                Singletons::fileCache().updateBinary(buffer->fileName,
                    bufferData);
        }
    });
}

void AppScriptObject::setBlockData(QJSValue itemIdent, QJSValue data)
{
    const auto block = findSessionItem<Block>(itemIdent);
    if (!block)
        return throwJsError("Invalid Block item");

    const auto bufferData = toByteArray(data, *block);
    if (bufferData.isNull())
        return throwJsError("Invalid data");

    const auto rowCount = bufferData.size() / getBlockStride(*block);

    withSessionModel([blockId = block->id, bufferData, rowCount,
                         fileName = QString()](SessionModel &session) mutable {
        if (auto block = session.findItem<Block>(blockId))
            if (auto buffer = castItem<Buffer>(block->parent)) {
                session.setField(block, SessionModel::BlockRowCount, rowCount);
                fileName = session.ensureFileName(*buffer, fileName);
                if (onMainThread()) {
                    auto offset = 0, rowCount = 0;
                    Singletons::synchronizeLogic().evaluateBlockProperties(
                        *block, &offset, &rowCount);
                    Singletons::fileCache().updateBinaryRange(buffer->fileName,
                        offset, bufferData);
                }
            }
    });
}

void AppScriptObject::setTextureData(QJSValue itemIdent, QJSValue data)
{
    const auto texture = findSessionItem<Texture>(itemIdent);
    if (!texture)
        return throwJsError("Invalid Texture item");

    auto textureData = toTextureData(data, *texture);
    if (textureData.isNull())
        return throwJsError("Invalid data");

    withSessionModel([textureId = texture->id, textureData,
                         fileName = QString(),
                         cacheUpdated = false](SessionModel &session) mutable {
        if (auto texture = session.findItem<Texture>(textureId)) {
            fileName = session.ensureFileName(*texture, fileName);
            if (!std::exchange(cacheUpdated, true))
                Singletons::fileCache().updateTexture(texture->fileName,
                    textureData);
        }
    });
}

QJSValue AppScriptObject::getItemData(QJSValue itemIdent)
{
    const auto item = findSessionItem(itemIdent);
    if (!item) {
        throwJsError("Invalid item");
        return QJSValue::UndefinedValue;
    }

    if (const auto buffer = castItem<Buffer>(item)) {
        if (buffer->items.empty() || buffer->items[0]->items.empty()) {
            throwJsError("Buffer structure not defined");
            return QJSValue::UndefinedValue;
        }

        auto bytes = QByteArray{ };
        if (!Singletons::fileCache().getBinary(buffer->fileName, &bytes))
            return QJSValue::UndefinedValue;
        auto result = fromByteArray(jsEngine(), bytes,
            *static_cast<const Block *>(buffer->items[0]));
        if (result.isUndefined() && !bytes.isEmpty()) {
            throwJsError("Buffer data is too large");
            return QJSValue::UndefinedValue;
        }
        return result;
    }

    if (const auto texture = castItem<Texture>(item)) {
        auto data = TextureData{ };
        const auto source = MediaSource{ texture->fileName,
            texture->sourceType, texture->target,
            QSize(texture->width.toInt(), texture->height.toInt()) };
        if (!Singletons::fileCache().getTexture(source, &data))
            return QJSValue::UndefinedValue;
        auto result = fromTextureData(jsEngine(), data);
        if (result.isUndefined() && !data.isNull()) {
            throwJsError(
                "Texture format cannot be represented as numeric data");
            return QJSValue::UndefinedValue;
        }
        return result;
    }

    throwJsError(
        "cannot get data of " + getItemTypeName(item->type));
    return QJSValue::UndefinedValue;
}

void AppScriptObject::setShaderSource(QJSValue itemIdent, QJSValue data)
{
    const auto shader = findSessionItem<Shader>(itemIdent);
    if (!shader)
        return throwJsError("Invalid Shader item");

    withSessionModel([shaderId = shader->id, data = data.toString(),
                         fileName = QString()](SessionModel &session) mutable {
        if (auto shader = session.findItem<Shader>(shaderId)) {
            fileName = session.ensureFileName(*shader, fileName);
            if (onMainThread())
                Singletons::fileCache().updateSource(shader->fileName, data);
        }
    });
}

void AppScriptObject::setScriptSource(QJSValue itemIdent, QJSValue data)
{
    const auto script = findSessionItem<Script>(itemIdent);
    if (!script)
        return throwJsError("Invalid Script item");

    withSessionModel([scriptId = script->id, data = data.toString(),
                         fileName = QString()](SessionModel &session) mutable {
        if (auto script = session.findItem<Script>(scriptId)) {
            fileName = session.ensureFileName(*script, fileName);
            if (onMainThread())
                Singletons::fileCache().updateSource(script->fileName, data);
        }
    });
}

QJSValue AppScriptObject::getItemSource(QJSValue itemIdent)
{
    const auto item = findSessionItem<FileItem>(itemIdent);
    if (!item
        || (item->type != Item::Type::Shader
            && item->type != Item::Type::Script)) {
        throwJsError("Invalid Shader or Script item");
        return QJSValue::UndefinedValue;
    }

    auto source = QString{ };
    if (!Singletons::fileCache().getSource(item->fileName, &source))
        return QJSValue::UndefinedValue;
    return source;
}

quint64 AppScriptObject::getTextureHandle(QJSValue itemIdent)
{
    if (mRenderSession)
        if (const auto texture = findSessionItem<Texture>(itemIdent))
            return mRenderSession->getTextureHandle(texture->id);
    return 0;
}

quint64 AppScriptObject::getBufferHandle(QJSValue itemIdent)
{
    if (mRenderSession)
        if (const auto buffer = findSessionItem<Buffer>(itemIdent))
            return mRenderSession->getBufferHandle(buffer->id);
    return 0;
}

QJSValue AppScriptObject::processItemShader(QJSValue itemIdent,
    QString processType)
{
    auto result = QVariant();
    if (const auto shader = findSessionItem<Shader>(itemIdent))
        result = processShader(shader->fileName, getSourceType(*shader),
            processType);
    return (result.isValid() ? QJSValue(jsEngine().toManagedValue(result))
                             : QJSValue::UndefinedValue);
}

QJSValue AppScriptObject::processShader(QString fileName, QString processType)
{
    auto result = QVariant();
    dispatchToMainThread([&]() {
        if (auto editor = Singletons::editorManager().getSourceEditor(
                getAbsolutePath(fileName)))
            result = processShader(editor->fileName(), editor->sourceType(),
                processType);
    });
    return (result.isValid() ? QJSValue(jsEngine().toManagedValue(result))
                             : QJSValue::UndefinedValue);
}

QVariant AppScriptObject::processShader(const QString &fileName,
    SourceType sourceType, QString processType)
{
    auto result = QVariant();
    auto renderer = Singletons::sessionRenderer();
    auto processSource = ProcessSource(renderer);
    connect(&processSource, &ProcessSource::outputChanged,
        [&](QVariant output) { result = output; });

    processSource.setFileName(fileName);
    processSource.setSourceType(sourceType);
    processSource.setProcessType(processType);
    processSource.update();

    // block until process source signaled completion
    while (processSource.updating()) {
        qApp->processEvents();
        QThread::msleep(10);
    }
    return result;
}
