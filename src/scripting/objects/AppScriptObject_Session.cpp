#include "AppScriptObject.h"
#include "ItemScriptObject.h"
#include "SynchronizeLogic.h"
#include "FileCache.h"
#include "Singletons.h"
#include "editors/EditorManager.h"
#include "editors/source/SourceEditor.h"
#include "session/SessionModel.h"
#include "../IScriptRenderSession.h"
#include "../ScriptEngine.h"
#include "render/ProcessSource.h"
#include <QApplication>
#include <QItemSelectionModel>
#include <QJSEngine>
#include <QPointer>
#include <QTextStream>
#include <cstring>
#include <utility>



bool AppScriptObject::isSessionAvailable() const
{
    return onMainThread() || mRenderSession || (mCurrentItemId && mSessionModel);
}

QString AppScriptObject::sessionFileName()
{
    auto fileName = QString();
    dispatchToMainThread([&]() {
        fileName = Singletons::synchronizeLogic().sessionFileName();
    });
    return fileName;
}

SessionModel &AppScriptObject::threadSessionModel()
{
    if (onMainThread()) {
        return Singletons::sessionModel();
    } else {
        Q_ASSERT(mSessionModel);
        return *mSessionModel;
    }
}

QJSValue AppScriptObject::currentItem()
{
    auto id = ItemId{};
    dispatchToMainThread([&]() {
        const auto index = Singletons::synchronizeLogic().sessionSelection().currentIndex();
        if (index.isValid())
            id = Singletons::sessionModel().getItemId(index);
    });
    if (!id || !isSessionAvailable() || !threadSessionModel().findItem(id))
        return QJSValue::UndefinedValue;
    return makeItemObject(id);
}

QJSValue AppScriptObject::selection()
{
    auto ids = QList<ItemId>();
    dispatchToMainThread([&]() {
        const auto &selection = Singletons::synchronizeLogic().sessionSelection();
        for (const auto &index : selection.selectedIndexes())
            ids.append(Singletons::sessionModel().getItemId(index));
    });
    ids.removeIf([&](ItemId id) {
        return !isSessionAvailable() || !threadSessionModel().findItem(id);
    });
    return makeItemArray(ids);
}

bool AppScriptObject::withSessionModel(UpdateSessionFunction &&updateFunction)
{
    if (onMainThread()) {
        updateFunction(Singletons::sessionModel());
    } else if (mRenderSession) {
        updateFunction(*mSessionModel);
        mPendingSessionUpdates.push_back(std::move(updateFunction));
    } else {
        throwJsError("Session is read-only during rendering");
        return false;
    }
    return true;
}

void AppScriptObject::beginBackgroundUpdate(IScriptRenderSession *renderSession)
{
    Q_ASSERT(!onMainThread());
    // Expressions still read the snapshot after script updates have finished.
    mSessionModel = &renderSession->sessionModelCopy();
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

    return makeItemObject(threadSessionModel().sessionItem().id);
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
    if (!onMainThread() && !mRenderSession) {
        throwJsError("Session is read-only during rendering");
        return {};
    }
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
            ? &threadSessionModel().sessionItem()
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

    const auto applied = withSessionModel(
        [parentId = parent->id, update, unusedItems](SessionModel &session) {
            for (const auto &item : unusedItems)
                session.deleteItem(session.getIndex(session.findItem(item.id)));
            const auto parent = session.getIndex(session.findItem(parentId));
            session.dropJson(update, session.rowCount(parent), parent);
        });
    if (!applied)
        return;

    // A reused item can gain children during deserialization. Refresh its
    // cached script object before returning it in the parent's items array.
    for (const auto *item : parent->items)
        updateItemProperties(item);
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
        return session.sessionItemIndex();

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
    return findSessionItem(itemIdent, session.sessionItemIndex(), true);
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
        auto &model = threadSessionModel();
        if (model.findItem<Texture>(itemId))
            object = new TextureScriptObject(this, itemId);
        else if (model.findItem<Binding>(itemId))
            object = new BindingScriptObject(this, itemId);
        else if (model.findItem<Buffer>(itemId))
            object = new BufferScriptObject(this, itemId);
        else if (model.findItem<Block>(itemId))
            object = new BlockScriptObject(this, itemId);
        else if (model.findItem<Group>(itemId))
            object = new GroupScriptObject(this, itemId);
        else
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

void AppScriptObject::loadSession(QString fileName, bool reset)
{
    if (!onMainThread())
        return throwJsError(
            "Sessions can only be loaded from a main-thread script");

    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return;
    if (Singletons::isHeadless())
        return loadSessionNow(fileName, reset);

    const auto self = QPointer<AppScriptObject>(this);
    QMetaObject::invokeMethod(QApplication::instance(),
        [self, fileName, reset]() {
            if (self)
                self->loadSessionNow(fileName, reset);
        },
        Qt::QueuedConnection);
}

void AppScriptObject::loadSessionNow(const QString &fileName, bool reset)
{
    Q_ASSERT(onMainThread());
    const auto enginePtr = mEnginePtr;
    auto &sync = Singletons::synchronizeLogic();
    sync.setEvaluationMode(EvaluationMode::Paused);
    sync.finishEvaluation();

    closeSession();
    Singletons::editorManager().closeAllEditors(false);

    if (!sync.loadSession(fileName)) {
        if (const auto engine = enginePtr.lock())
            engine->jsEngine().throwError(
                "Loading session failed: " + fileName);
        return;
    }
    if (reset)
        sync.resetEvaluation();
}

void AppScriptObject::saveSession(QString fileName)
{
    if (!onMainThread())
        return throwJsError(
            "Sessions can only be saved from a main-thread script");

    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return;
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
    if (!verifyPathAccess(fileName))
        return QJSValue::UndefinedValue;
    if (auto editor = tryGetEditorObject(fileName); !editor.isUndefined())
        return editor;

    auto opened = false;
    dispatchToMainThread([&, onMainThread = onMainThread()]() {
        if (fileName.endsWith(".qml", Qt::CaseInsensitive)) {
            const auto enginePtr = (onMainThread ? mEnginePtr.lock() : nullptr);
            const auto editor =
                Singletons::editorManager().openQmlView(fileName, enginePtr);
            opened = static_cast<bool>(editor);
            if (opened && enginePtr)
                mHasQmlView = true;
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
    if (!buffer->fileName.isEmpty()
        && !verifyPathAccess(buffer->fileName))
        return;

    auto bufferData = QByteArray();
    if (!getBinaryData(data, &bufferData))
        return throwJsError("ArrayBuffer or typed array expected");

    auto rowCount = -1;
    if (buffer->items.size() == 1) {
        const auto block = castItem<Block>(buffer->items[0]);
        const auto stride = getBlockStride(*block);
        if (stride <= 0)
            return throwJsError("Buffer structure not defined");
        if (bufferData.size() % stride)
            return throwJsError("Data size is not a multiple of Buffer stride");
        rowCount = bufferData.size() / stride;
    }

    withSessionModel([bufferId = buffer->id, bufferData, rowCount,
                         fileName = QString(),
                         cacheUpdated = false](SessionModel &session) mutable {
        if (auto buffer = session.findItem<Buffer>(bufferId)) {
            if (rowCount >= 0 && buffer->items.size() == 1) {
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
    const auto buffer = castItem<Buffer>(block->parent);
    if (buffer && !buffer->fileName.isEmpty()
        && !verifyPathAccess(buffer->fileName))
        return;

    auto bufferData = QByteArray();
    if (!getBinaryData(data, &bufferData))
        return throwJsError("ArrayBuffer or typed array expected");

    const auto stride = getBlockStride(*block);
    if (stride <= 0)
        return throwJsError("Block structure not defined");
    if (bufferData.size() % stride)
        return throwJsError("Data size is not a multiple of Block stride");
    const auto rowCount = bufferData.size() / stride;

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
    if (!texture->fileName.isEmpty()
        && !verifyPathAccess(texture->fileName))
        return;

    auto bytes = QByteArray();
    if (!getBinaryData(data, &bytes))
        return throwJsError("ArrayBuffer or typed array expected");

    auto textureData = TextureData();
    if (!textureData.create(texture->target, texture->format,
            texture->width.toInt(), texture->height.toInt(),
            texture->depth.toInt(), texture->layers.toInt()))
        return throwJsError("Cannot create Texture data");

    const auto dataSize = textureData.getLevelSize(0);
    if (bytes.size() != dataSize)
        return throwJsError(QString("Texture data size is %1 bytes; expected %2")
                                .arg(bytes.size())
                                .arg(dataSize));
    auto destination = textureData.getWriteonlyData(0, 0, 0);
    if (!destination)
        return throwJsError("Cannot access Texture data");
    std::memcpy(destination, bytes.constData(), static_cast<size_t>(dataSize));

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
        if (buffer->fileName.isEmpty()
            || !verifyPathAccess(buffer->fileName))
            return QJSValue::UndefinedValue;
        auto bytes = QByteArray{ };
        if (!Singletons::fileCache().getBinary(buffer->fileName, &bytes))
            return QJSValue::UndefinedValue;
        return makeBinaryData(bytes);
    }

    if (const auto texture = castItem<Texture>(item)) {
        if (texture->fileName.isEmpty()
            || !verifyPathAccess(texture->fileName))
            return QJSValue::UndefinedValue;
        auto data = TextureData{ };
        const auto source = MediaSource{ texture->fileName,
            texture->sourceType, texture->target,
            QSize(texture->width.toInt(), texture->height.toInt()) };
        if (!Singletons::fileCache().getTexture(source, &data))
            return QJSValue::UndefinedValue;
        const auto dataSize = data.getLevelSize(0);
        const auto textureBytes = data.getData(0, 0, 0);
        if (!textureBytes || dataSize < 0)
            return QJSValue::UndefinedValue;
        return makeBinaryData(QByteArray(
            reinterpret_cast<const char *>(textureBytes), dataSize));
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
    if (!shader->fileName.isEmpty()
        && !verifyPathAccess(shader->fileName))
        return;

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
    if (!script->fileName.isEmpty()
        && !verifyPathAccess(script->fileName))
        return;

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
    if (item->fileName.isEmpty()
        || !verifyPathAccess(item->fileName))
        return QJSValue::UndefinedValue;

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
    if (const auto shader = findSessionItem<Shader>(itemIdent)) {
        if (shader->fileName.isEmpty()
            || !verifyPathAccess(shader->fileName))
            return QJSValue::UndefinedValue;
        result = processShader(shader->fileName, getSourceType(*shader),
            processType);
    }
    return (result.isValid() ? QJSValue(jsEngine().toManagedValue(result))
                             : QJSValue::UndefinedValue);
}

QJSValue AppScriptObject::processShader(QString fileName, QString processType)
{
    fileName = getAbsolutePath(fileName);
    if (!verifyPathAccess(fileName))
        return QJSValue::UndefinedValue;
    auto result = QVariant();
    dispatchToMainThread([&]() {
        if (auto editor = Singletons::editorManager().getSourceEditor(
                fileName))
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
