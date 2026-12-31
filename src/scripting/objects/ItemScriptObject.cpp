#include "ItemScriptObject.h"
#include "FileCache.h"
#include "scripting/ScriptEngine.h"
#include <QScopedValueRollback>
#include "scripting/ScriptValue64.h"
#include "AppScriptObject.h"
#include "session/SessionModel.h"
#include "render/RenderSessionBase.h"
#include <QJSEngine>
#include "Singletons.h"
#include "SynchronizeLogic.h"

ItemScriptObject::ItemScriptObject(AppScriptObject *appScriptObject,
    ItemId itemId)
    : ItemScriptObject(this, appScriptObject, itemId)
{
}

const SessionModel &ItemScriptObject::model() const
{
    return mAppScriptObject.threadSessionModel();
}

int ItemScriptObject::evaluateInt(const QString &expression, ItemId id,
    bool layout) const
{
    if (mEvaluating) {
        mAppScriptObject.throwJsError("Circular item property dependency");
        return 0;
    }
    const auto guard = QScopedValueRollback(mEvaluating, true);
    return layout ? mAppScriptObject.engine().evaluateLayoutValue(expression, id)
                  : mAppScriptObject.engine().evaluateInt(expression, id);
}

const ResourceHistory *ResourceScriptObject::history() const
{
    const auto properties = onMainThread()
        ? &Singletons::synchronizeLogic().evaluatedProperties()
        : mAppScriptObject.mEvaluatedProperties;
    if (!properties)
        return nullptr;
    const auto it = properties->histories.constFind(mItemId);
    return it == properties->histories.cend() ? nullptr : &it.value();
}

int ResourceScriptObject::historyLength() const
{
    const auto h = history();
    return h ? h->length() : 0;
}

qint64 ResourceScriptObject::historyUpdates() const
{
    const auto h = history();
    return h ? h->updates() : 0;
}

qint64 ResourceScriptObject::getHistoryAge(int index) const
{
    const auto h = history();
    return h ? h->age(index) : -1;
}

qint64 BufferScriptObject::size() const
{
    const auto buffer = model().findItem<Buffer>(mItemId);
    if (!buffer)
        return 0;
    return bufferSize(*buffer, [this](const Block &block) {
        return BlockLayout{ evaluateInt(block.offset, block.id),
            evaluateInt(block.rowCount, block.id) };
    });
}

int BlockScriptObject::offset() const
{
    const auto block = model().findItem<Block>(mItemId);
    return block ? evaluateInt(block->offset, mItemId) : 0;
}

int BlockScriptObject::rowCount() const
{
    const auto block = model().findItem<Block>(mItemId);
    return block ? evaluateInt(block->rowCount, mItemId) : 0;
}

int BlockScriptObject::stride() const
{
    const auto block = model().findItem<Block>(mItemId);
    return block ? getBlockStride(*block) : 0;
}

int GroupScriptObject::iterations() const
{
    const auto group = model().findItem<Group>(mItemId);
    return group ? std::clamp(evaluateInt(group->iterations, mItemId, false), 0, 1000)
                 : 0;
}

int TextureScriptObject::layers() const
{
    const auto texture = model().findItem<Texture>(mItemId);
    return texture && getKind(*texture).array
        ? std::max(1, evaluateInt(texture->layers, mItemId)) : 1;
}

std::array<int, 3> TextureScriptObject::dimensions(int *levelCount, int axis) const
{
    const auto texture = mAppScriptObject.threadSessionModel().findItem<Texture>(mItemId);
    if (!texture)
        return {};
    if (mEvaluating) {
        mAppScriptObject.throwJsError("Circular texture size dependency");
        return {};
    }
    const auto guard = QScopedValueRollback(mEvaluating, true);
    auto &engine = mAppScriptObject.engine();
    const auto [w, h, d] = TextureLayout::evaluateSize(*texture, engine, axis);
    if (!levelCount)
        return { w, h, d };

    const auto maximum = TextureData::maximumLevels(texture->target,
        texture->samples, w, h, d);
    auto count = TextureLayout::evaluateLevels(*texture, engine, maximum);
    if (count < 0 && texture->sourceType == Texture::SourceType::NoSource
        && !texture->fileName.isEmpty()
        && mAppScriptObject.verifyPathAccess(texture->fileName)) {
        auto data = TextureData{};
        Singletons::fileCache().getTexture({ texture->fileName,
            texture->sourceType, texture->target, QSize(w, h) }, &data);
        count = data.automaticLevels(texture->target, texture->format, maximum);
    }
    *levelCount = std::max(1, count);
    return { w, h, d };
}

int TextureScriptObject::levels() const
{
    auto count = 0;
    dimensions(&count);
    return count;
}

QJSValue TextureScriptObject::size() const
{
    return mAppScriptObject.engine().makeVector(dimensions());
}

QJSValue TextureScriptObject::getLevelSize(int level) const
{
    const auto size = levelDimensions(level);
    return size ? mAppScriptObject.engine().makeVector(*size) : QJSValue();
}

std::optional<std::array<int, 3>> TextureScriptObject::levelDimensions(int level) const
{
    auto count = 0;
    const auto [w, h, d] = dimensions(&count);
    if (level < 0 || level >= count) {
        mAppScriptObject.throwJsError("Invalid texture mip level");
        return {};
    }
    return std::array{ std::max(1, w >> level), std::max(1, h >> level),
        std::max(1, d >> level) };
}

// Qt reads getters even when enumerating keys. Leave properties of other
// binding types undefined, including after a change of binding type.
const Binding *BindingScriptObject::uniformBinding() const
{
    const auto binding = model().findItem<Binding>(mItemId);
    return binding && binding->bindingType == Binding::BindingType::Uniform
        ? binding : nullptr;
}

QJSValue BindingScriptObject::expression() const
{
    if (!uniformBinding())
        return {};
    return mAppScriptObject.makeItemObject(mItemId).property("values").property(0);
}

void BindingScriptObject::setExpression(QJSValue expression)
{
    if (!uniformBinding())
        return mAppScriptObject.throwJsError("Only Uniform Bindings have a value");
    auto values = mAppScriptObject.jsEngine().newArray(1);
    values.setProperty(0, expression);
    mAppScriptObject.makeItemObject(mItemId).setProperty("values", values);
}

QJSValue BindingScriptObject::uniformValues() const
{
    const auto binding = uniformBinding();
    if (!binding)
        return {};
    auto &engine = mAppScriptObject.engine();
    const auto cached = engine.findUniform(binding->id);
    return engine.makeVector(cached ? cached->read() : engine.evaluateUniform(*binding));
}

QJSValue BindingScriptObject::imageSize(int axis) const
{
    const auto &model = mAppScriptObject.threadSessionModel();
    const auto binding = model.findItem<Binding>(mItemId);
    if (!binding || binding->bindingType != Binding::BindingType::Image)
        return {};
    if (mEvaluating) {
        mAppScriptObject.throwJsError("Circular image size dependency");
        return {};
    }
    const auto guard = QScopedValueRollback(mEvaluating, true);
    auto &engine = mAppScriptObject.engine();
    const auto invalid = [&]() -> QJSValue {
        mAppScriptObject.throwJsError(
            QStringLiteral("Invalid image view for '%1'").arg(binding->name));
        return {};
    };

    // Dispatches must use the actual view, without re-evaluating its expressions.
    const ImageBinding *resolved = nullptr;
    if (const auto bindings = engine.dispatchBindings()) {
        const auto it = bindings->images.find(binding->name);
        if (it != bindings->images.end() && it->second.bindingItemId == mItemId)
            resolved = &it->second;
    }
    auto size = std::array<int, 3>{};
    auto kind = TextureKind{};
    auto layers = 1;
    if (resolved) {
        auto view = TextureView::image(resolved->level, resolved->layer);
        if (!resolved->texture || !resolved->texture->resolveView(view))
            return invalid();
        const auto &data = resolved->texture->data();
        size = { data.getLevelWidth(view.baseLevel), data.getLevelHeight(view.baseLevel),
            data.getLevelDepth(view.baseLevel) };
        kind = resolved->texture->kind();
        layers = view.layerCount;
    } else {
        const auto texture = model.findItem<Texture>(binding->textureId);
        if (!texture)
            return invalid();
        const auto object = mAppScriptObject.makeItemObject(texture->id);
        const auto level = engine.evaluateInt(binding->level, mItemId);
        const auto source = static_cast<TextureScriptObject *>(
            TextureScriptObject::staticMetaObject.cast(object.toQObject()));
        if (!source)
            return invalid();
        const auto dimensions = source->levelDimensions(level);
        if (!dimensions)
            return {};
        size = *dimensions;
        kind = getKind(*texture);
        const auto layer = engine.evaluateInt(binding->layer, mItemId);
        if (kind.array)
            layers = source->layers();
        if (layer < -1 || layer >= layers || layers < 1)
            return invalid();
        if (layer >= 0)
            layers = 1;
    }
    if (kind.array)
        size[kind.dimensions] = layers;
    return axis < 0 ? engine.makeVector(size) : QJSValue(size[axis]);
}

bool ItemScriptObject::updateProperties()
{
    auto &session = mAppScriptObject.threadSessionModel();
    auto index = session.getIndex(session.findItem(mItemId));
    if (!index.isValid())
        return false;

    auto properties = QVariantHash();
    if (auto json = session.getJson({ index }, true); !json.empty())
        if (const auto object = jsonObject(json.front()))
            for (const auto &[key, value] : *object) {
                const auto property = QString::fromUtf8(key.data(),
                    static_cast<qsizetype>(key.size()));
                Q_ASSERT(property != "items");
                properties[property] = variantFromJson(value);
            }

    properties["items"] = QVariant::fromValue(
        mAppScriptObject.makeItemArray(session.getItem(index).items));

    QQmlPropertyMap::insert(properties);
    return true;
}

QJSValue ItemScriptObject::insert(QJSValue object)
{
    return mAppScriptObject.insertItem(QJSValue(mItemId), object);
}

QJSValue ItemScriptObject::properties()
{
    return mAppScriptObject.getItemProperties(QJSValue(mItemId));
}

QJSValue ItemScriptObject::parent()
{
    return mAppScriptObject.getParentItem(QJSValue(mItemId));
}

QJSValue ItemScriptObject::getItem(QJSValue itemIdent)
{
    if (auto item = findItem(itemIdent); !item.isUndefined())
        return item;

    mAppScriptObject.throwJsError("Item does not exist");
    return QJSValue::UndefinedValue;
}

QJSValue ItemScriptObject::findItem(QJSValue itemIdent)
{
    return findItem(itemIdent, false);
}

QJSValue ItemScriptObject::findItem(QJSValue itemIdent, bool searchSubItems)
{
    return mAppScriptObject.findItem(itemIdent, QJSValue(mItemId),
        searchSubItems);
}

QJSValue ItemScriptObject::findItems(QJSValue itemIdent)
{
    return findItems(itemIdent, false);
}

QJSValue ItemScriptObject::findItems(QJSValue itemIdent, bool searchSubItems)
{
    return mAppScriptObject.findItems(itemIdent, QJSValue(mItemId),
        searchSubItems);
}

QJSValue ItemScriptObject::trackItems(QJSValue itemIdent, QJSValue callback)
{
    return trackItems(itemIdent, false, callback);
}

QJSValue ItemScriptObject::trackItems(QJSValue itemIdent, bool searchSubItems,
    QJSValue callback)
{
    return mAppScriptObject.trackItems(itemIdent, QJSValue(mItemId),
        searchSubItems, callback);
}

void ItemScriptObject::untrackItems(int trackingIndex)
{
    return mAppScriptObject.untrackItems(trackingIndex);
}

QJSValue ItemScriptObject::insertBefore(QJSValue object)
{
    return mAppScriptObject.insertBeforeItem(QJSValue(mItemId), object);
}

QJSValue ItemScriptObject::insertAfter(QJSValue object)
{
    return mAppScriptObject.insertAfterItem(QJSValue(mItemId), object);
}

void ItemScriptObject::replaceItems(QJSValue array)
{
    mAppScriptObject.replaceItems(QJSValue(mItemId), array);
}

void ItemScriptObject::clear()
{
    mAppScriptObject.clearItems(QJSValue(mItemId));
}

void ItemScriptObject::remove()
{
    mAppScriptObject.deleteItem(QJSValue(mItemId));
}

void ItemScriptObject::select()
{
    mAppScriptObject.dispatchToMainThread([id = mItemId]() {
        Singletons::synchronizeLogic().selectItem(id, false);
    });
}

void ItemScriptObject::activate()
{
    mAppScriptObject.dispatchToMainThread([id = mItemId]() {
        Singletons::synchronizeLogic().selectItem(id, true);
    });
}

QJSValue ItemScriptObject::openEditor()
{
    return mAppScriptObject.openItemEditor(QJSValue(mItemId));
}

QJSValue ItemScriptObject::getData()
{
    const auto item = mAppScriptObject.threadSessionModel().findItem(mItemId);
    if (!item) {
        mAppScriptObject.throwJsError("Invalid item");
        return QJSValue::UndefinedValue;
    }

    switch (item->type) {
    case Item::Type::Buffer:
    case Item::Type::Texture:
        return mAppScriptObject.getItemData(QJSValue(mItemId));
    default:
        mAppScriptObject.throwJsError(
            "cannot get data of " + getItemTypeName(item->type));
        return QJSValue::UndefinedValue;
    }
}

void ItemScriptObject::setData(QJSValue data)
{
    const auto item = mAppScriptObject.threadSessionModel().findItem(mItemId);
    if (!item)
        return mAppScriptObject.throwJsError("Invalid item");

    switch (item->type) {
    case Item::Type::Buffer:
        return mAppScriptObject.setBufferData(QJSValue(mItemId), data);
    case Item::Type::Block:
        return mAppScriptObject.setBlockData(QJSValue(mItemId), data);
    case Item::Type::Texture:
        return mAppScriptObject.setTextureData(QJSValue(mItemId), data);
    default:
        return mAppScriptObject.throwJsError(
            "cannot set data of " + getItemTypeName(item->type));
    }
}

void ItemScriptObject::setSource(QJSValue source)
{
    const auto item = mAppScriptObject.threadSessionModel().findItem(mItemId);
    if (!item)
        return mAppScriptObject.throwJsError("Invalid item");

    switch (item->type) {
    case Item::Type::Script:
        return mAppScriptObject.setScriptSource(QJSValue(mItemId), source);
    case Item::Type::Shader:
        return mAppScriptObject.setShaderSource(QJSValue(mItemId), source);
    default:
        return mAppScriptObject.throwJsError(
            "cannot set source of " + getItemTypeName(item->type));
    }
}

QJSValue ItemScriptObject::getSource()
{
    const auto item = mAppScriptObject.threadSessionModel().findItem(mItemId);
    if (!item) {
        mAppScriptObject.throwJsError("Invalid item");
        return QJSValue::UndefinedValue;
    }

    switch (item->type) {
    case Item::Type::Script:
    case Item::Type::Shader:
        return mAppScriptObject.getItemSource(QJSValue(mItemId));
    default:
        mAppScriptObject.throwJsError(
            "cannot get source of " + getItemTypeName(item->type));
        return QJSValue::UndefinedValue;
    }
}

QJSValue ItemScriptObject::getDeviceHandle()
{
    const auto item = mAppScriptObject.threadSessionModel().findItem(mItemId);
    if (!item)
        return makeScriptValue64(mAppScriptObject.jsEngine(), 0,
            ScriptValue64Type::Uint64);

    auto handle = quint64{};
    switch (item->type) {
    case Item::Type::Buffer:
        handle = mAppScriptObject.getBufferHandle(QJSValue(mItemId));
        break;
    case Item::Type::Texture:
        handle = mAppScriptObject.getTextureHandle(QJSValue(mItemId));
        break;
    default:
        mAppScriptObject.throwJsError(
            "cannot obtain device handle of " + getItemTypeName(item->type));
        return QJSValue::UndefinedValue;
    }
    return makeScriptValue64(mAppScriptObject.jsEngine(), handle,
        ScriptValue64Type::Uint64);
}

QJSValue ItemScriptObject::processShader(QString processType)
{
    return mAppScriptObject.processItemShader(QJSValue(mItemId), processType);
}

QVariant ItemScriptObject::updateValue(const QString &key,
    const QVariant &input)
{
    if (key == "version")
        return value(key);

    auto update = JsonObject();
    update["id"] = mItemId;
    if (input.canConvert<QJSValue>()) {
        const auto jsValue = mAppScriptObject.jsEngine().toScriptValue(input);
        const auto json = jsValue.toVariant(QJSValue::ConvertJSObjects);
        update[jsonKey(key)] = jsonFromVariant(json);
    } else {
        update[jsonKey(key)] = jsonFromVariant(input);
    }

    const auto applied = mAppScriptObject.withSessionModel(
        [itemId = mItemId, update](SessionModel &session) {
            const auto index = session.getIndex(session.findItem(itemId));
            if (index.isValid())
                session.dropJson({ update }, index.row(), index.parent());
        });
    return applied ? input : value(key);
}
