#include "SessionModel.h"
#include "FileDialog.h"
#include "SessionConversion.h"
#include "SessionModelPriv.h"
#include "_version.h"
#include <QAction>
#include <QDir>
#include <QIcon>
#include <QMimeData>
#include <QSaveFile>
#include <QUrl>
#include <QVersionNumber>

namespace {
    // Only descend through item lists. Custom JSON may itself contain keys
    // called "items" and "textureId".
    template <typename F>
    void visitDefinitions(JsonArray &items, const F &visit)
    {
        for (auto &value : items) {
            if (!value.is_object())
                continue;
            visit(value.get_ref<JsonObject &>());
            if (value.contains("items") && value["items"].is_array())
                visitDefinitions(value["items"].get_ref<JsonArray &>(), visit);
        }
    }

    JsonArray referencedChildren(const Item &parent, const QSet<ItemId> &ids)
    {
        auto result = JsonArray();
        for (const auto *item : parent.items) {
            auto children = referencedChildren(*item, ids);
            if (children.empty() && !ids.contains(item->id))
                continue;
            auto object = JsonObject();
            object["type"] = getItemTypeName(item->type);
            object["id"] = item->id;
            object["name"] = item->name;
            if (!children.empty())
                object["items"] = std::move(children);
            result.emplace_back(std::move(object));
        }
        return result;
    }

    using PropertyNameColumnTypeMap =
        std::map<std::pair<Item::Type, QString>, SessionModel::ColumnType>;

    const PropertyNameColumnTypeMap &propertyNameColumnTypeMap()
    {
        static const auto result = PropertyNameColumnTypeMap{
#define ADD(COLUMN_TYPE, ITEM_TYPE, PROPERTY) \
    { { Item::Type::ITEM_TYPE, #PROPERTY }, SessionModel::COLUMN_TYPE },
            ADD_EACH_COLUMN_TYPE()
#undef ADD
        };
        return result;
    }

    bool isFileItemType(Item::Type type)
    {
        switch (type) {
        case Item::Type::Buffer:
        case Item::Type::Texture:
        case Item::Type::Shader:
        case Item::Type::Script:  return true;
        default:                  return false;
        }
    }

    QString validateItem(const JsonObject &object, Item::Type parentType,
        const QString &path, bool strict, const SessionModel *updates = nullptr)
    {
        const auto id = jsonValue<ItemId>(object, "id");
        const auto existing = updates && id ? updates->findItem(id) : nullptr;
        auto ok = true;
        const auto type = object.count("type")
            ? getItemTypeByName(jsonValue<QString>(object, "type"), &ok)
            : existing ? existing->type
                       : SessionModelCore::getDefaultChildType(parentType);
        if (!ok)
            return QString("Unknown item type '%1' at %2")
                .arg(jsonValue<QString>(object, "type"), path);
        if (existing && existing->type != type)
            return QString("Item %1 has a different type at %2").arg(id).arg(path);
        if (!SessionModelCore::canContainType(parentType, type))
            return QString("%1 cannot contain %2 at %3")
                .arg(getItemTypeName(parentType), getItemTypeName(type), path);

        if (strict) {
            static const auto commonProperties = QSet<QString>{
                "id", "type", "name", "custom", "items",
            };
            const auto &propertyMap = propertyNameColumnTypeMap();
            for (const auto &[key, value] : object) {
                const auto property = QString::fromStdString(key);
                if (commonProperties.contains(property)
                    || (type == Item::Type::Session && property == "version")
                    || (property == "fileName" && isFileItemType(type))
                    || propertyMap.contains({ type, property }))
                    continue;
                return QString("Property '%1' is not valid for %2 at %3")
                    .arg(property, getItemTypeName(type), path);
            }
        }

        const auto items = jsonArray(object, "items");
        if (!items) {
            if (object.count("items"))
                return "Expected an array at " + path + ".items";
            return {};
        }
        for (auto i = size_t{}; i < items->size(); ++i) {
            const auto childPath = path + ".items[" + QString::number(i) + "]";
            const auto child = jsonObject(items->at(i));
            if (!child)
                return "Expected an Item object at " + childPath;
            const auto error = validateItem(*child, type, childPath, strict, updates);
            if (!error.isEmpty())
                return error;
        }
        return {};
    }

    QString validateItems(const JsonArray &items, Item::Type parentType, bool strict)
    {
        if (items.empty())
            return "Invalid or empty JSON";
        for (auto i = size_t{}; i < items.size(); ++i) {
            const auto path = items.size() == 1 ? QString("$")
                                                : "$[" + QString::number(i) + "]";
            const auto object = jsonObject(items.at(i));
            if (!object)
                return "Expected an Item object at " + path;
            if (!object->count("type"))
                return "Missing item type at " + path;
            const auto error = validateItem(*object, parentType, path, strict);
            if (!error.isEmpty())
                return error;
        }
        return {};
    }

    template <typename T>
    QVariantMap propertyInfo(const QString &name)
    {
        auto result = QVariantMap{
            { "name", name },
        };
        auto type = QString();
        if constexpr (std::is_enum_v<T>) {
            type = "enum";
            const auto meta = QMetaEnum::fromType<T>();
            auto values = QStringList();
            for (auto i = 0; i < meta.keyCount(); ++i)
                values.append(QString::fromLatin1(meta.key(i)));
            result["values"] = values;
        } else if constexpr (std::is_same_v<T, bool>) {
            type = "boolean";
        } else if constexpr (std::is_integral_v<T>) {
            type = name.endsWith("Id") ? "reference" : "integer";
            result["unsigned"] = std::is_unsigned_v<T>;
        } else if constexpr (std::is_floating_point_v<T>) {
            type = "number";
        } else if constexpr (std::is_same_v<T, QString>) {
            type = "string";
        } else if constexpr (std::is_same_v<T, QColor>) {
            type = "color";
        } else if constexpr (std::is_same_v<T, QStringList>) {
            type = "array";
        } else {
            type = "object";
        }
        result["type"] = type;
        return result;
    }
} // namespace

QVariantList SessionModel::itemProperties(const Item &item) const
{
    auto result = QVariantList{
        propertyInfo<decltype(item.id)>("id"),
        propertyInfo<decltype(item.type)>("type"),
        propertyInfo<decltype(item.name)>("name"),
        propertyInfo<decltype(item.custom)>("custom"),
    };
    if (item.type == Item::Type::Session)
        result.append(propertyInfo<QString>("version"));
    if (const auto fileItem = castItem<FileItem>(&item))
        result.append(propertyInfo<decltype(fileItem->fileName)>("fileName"));
    result.append(QVariantMap{ { "name", "items" }, { "type", "array" } });
#define ADD(COLUMN_TYPE, ITEM_TYPE, PROPERTY) \
    if (item.type == Item::Type::ITEM_TYPE)   \
        result.append(propertyInfo<decltype(ITEM_TYPE::PROPERTY)>(#PROPERTY));
    ADD_EACH_COLUMN_TYPE()
#undef ADD
    return result;
}

SessionModel::SessionModel(QObject *parent) : SessionModelCore(parent)
{
    mTypeIcons[Item::Type::Session] = QIcon::fromTheme("folder");
    mTypeIcons[Item::Type::Group] = QIcon::fromTheme("folder");
    mTypeIcons[Item::Type::Buffer] = QIcon::fromTheme("x-office-spreadsheet");
    mTypeIcons[Item::Type::Block] = QIcon::fromTheme("format-justify-left");
    mTypeIcons[Item::Type::Field] = QIcon::fromTheme("mail-attachment");
    mTypeIcons[Item::Type::Sampler] = QIcon::fromTheme("zoom-fit-best");
    mTypeIcons[Item::Type::Texture] = QIcon::fromTheme("folder-pictures");
    mTypeIcons[Item::Type::Program] = QIcon::fromTheme("applications-system");
    mTypeIcons[Item::Type::Shader] =
        QIcon::fromTheme("accessories-text-editor");
    mTypeIcons[Item::Type::ShaderTable] =
        QIcon::fromTheme("applications-system");
    mTypeIcons[Item::Type::Record] = QIcon::fromTheme("mail-attachment");
    mTypeIcons[Item::Type::BindingSet] =
        QIcon::fromTheme("format-justify-left");
    mTypeIcons[Item::Type::Binding] = QIcon::fromTheme("insert-text");
    mTypeIcons[Item::Type::Stream] =
        QIcon::fromTheme("media-playback-start-rtl");
    mTypeIcons[Item::Type::Attribute] = QIcon::fromTheme("mail-attachment");
    mTypeIcons[Item::Type::Target] = QIcon::fromTheme("video-display");
    mTypeIcons[Item::Type::Attachment] = QIcon::fromTheme("mail-attachment");
    mTypeIcons[Item::Type::CallGroup] = QIcon::fromTheme("folder");
    mTypeIcons[Item::Type::Call] = QIcon::fromTheme("dialog-information");
    mTypeIcons[Item::Type::Script] =
        QIcon::fromTheme("accessories-text-editor");
    mTypeIcons[Item::Type::GeometrySet] = QIcon::fromTheme("zoom-fit-best");
    mTypeIcons[Item::Type::Geometry] =
        QIcon::fromTheme("media-playback-start-rtl");
    mTypeIcons[Item::Type::AccelerationStructure] =
        QIcon::fromTheme("zoom-fit-best");
    mTypeIcons[Item::Type::Instance] = QIcon::fromTheme("mail-attachment");

    connect(&undoStack(), &QUndoStack::cleanChanged, this,
        &SessionModel::undoStackCleanChanged);
}

SessionModel::~SessionModel()
{
    clear();
}

QList<QMetaObject::Connection> SessionModel::connectUndoActions(QAction *undo,
    QAction *redo)
{
    auto c = QList<QMetaObject::Connection>();
    undo->setEnabled(undoStack().canUndo());
    redo->setEnabled(undoStack().canRedo());
    c += connect(undo, &QAction::triggered, &undoStack(), &QUndoStack::undo);
    c += connect(redo, &QAction::triggered, &undoStack(), &QUndoStack::redo);
    c += connect(&undoStack(), &QUndoStack::canUndoChanged, undo,
        &QAction::setEnabled);
    c += connect(&undoStack(), &QUndoStack::canRedoChanged, redo,
        &QAction::setEnabled);
    return c;
}

bool SessionModel::isLoading()
{
    return (undoStack().undoLimit() == 1);
}

bool SessionModel::isUndoStackClean()
{
    return undoStack().isClean();
}

void SessionModel::clearUndoStack()
{
    undoStack().clear();
}

QIcon SessionModel::getTypeIcon(Item::Type type) const
{
    return mTypeIcons[type];
}

QVariant SessionModel::data(const QModelIndex &index, int role) const
{
    if (role == Qt::DecorationRole) {
        auto type = getItemType(index);
        return (type != Item::Type::Call ? getTypeIcon(type) : QVariant());
    }

    const auto &item = getItem(index);
    if (role == Qt::DisplayRole && index.column() == Name) {
        if (auto call = castItem<Call>(item);
            call && call->callType == Call::CallType::Invoke) {
            const auto group = findItem<CallGroup>(call->callGroupId);
            return QStringLiteral("%1 \u2192 %2")
                .arg(item.name, group ? group->name : tr("(missing)"));
        }
        if (auto binding = castItem<Binding>(item);
            binding && binding->bindingType == Binding::BindingType::BindingSet) {
            const auto set = findItem<BindingSet>(binding->bindingSetId);
            return QStringLiteral("%1 \u2192 %2")
                .arg(item.name, set ? set->name : tr("(missing)"));
        }
    }
    if (role == Qt::ForegroundRole) {
        if (mActiveItemIds.contains(item.id))
            return mActiveItemsColor;
        return QVariant();
    }

    if (role == Qt::ToolTipRole)
        if (auto fileItem = castItem<FileItem>(item))
            if (!FileDialog::isEmptyOrUntitled(fileItem->fileName))
                return fileItem->fileName;

    return SessionModelCore::data(index, role);
}

Qt::ItemFlags SessionModel::flags(const QModelIndex &index) const
{
    auto type = getItemType(index);
    auto flags = Qt::ItemFlags();
    flags |= Qt::ItemIsSelectable;
    flags |= Qt::ItemIsEnabled;
    flags |= Qt::ItemIsUserCheckable;
    flags |= Qt::ItemIsEditable;
    flags |= Qt::ItemIsDragEnabled;
    switch (type) {
    case Item::Type::Root:
    case Item::Type::Session:
    case Item::Type::Group:
    case Item::Type::Buffer:
    case Item::Type::Block:
    case Item::Type::Texture:
    case Item::Type::Program:
    case Item::Type::ShaderTable:
    case Item::Type::CallGroup:
    case Item::Type::Call:
    case Item::Type::BindingSet:
    case Item::Type::Record:
    case Item::Type::Stream:
    case Item::Type::Target:
    case Item::Type::AccelerationStructure:
    case Item::Type::Instance:
    case Item::Type::GeometrySet:           flags |= Qt::ItemIsDropEnabled; break;
    default:                                break;
    }
    // workaround to optimize D&D (do not snap to not droppable targets)
    if (!mDraggedIndices.empty() && (flags & Qt::ItemIsDropEnabled))
        if (!canContainType(index, getItemType(mDraggedIndices.first())))
            flags &= ~Qt::ItemIsDropEnabled;

    return flags;
}

bool SessionModel::removeRows(int row, int count, const QModelIndex &parent)
{
    // do not allow moving the Session
    if (!parent.isValid())
        return false;

    SessionModelCore::removeRows(row, count, parent);
    mDraggedIndices.clear();
    return true;
}

void SessionModel::setActiveItems(QSet<ItemId> itemIds)
{
    const auto difference = (mActiveItemIds | itemIds)
        - (mActiveItemIds & itemIds);
    if (difference.empty())
        return;

    mActiveItemIds = std::move(itemIds);

    for (const auto &itemId : difference) {
        const auto index = getIndex(findItem(itemId));
        if (index.isValid())
            Q_EMIT dataChanged(index, index, { Qt::ForegroundRole });
    }
}

void SessionModel::setActiveItemColor(QColor color)
{
    mActiveItemsColor = color;
}

const Item *SessionModel::findItemByPath(const QModelIndex &originIndex,
    const QString &path) const
{
    const auto parts = path.split('/');
    auto index = originIndex;
    for (const auto &part : parts) {
        index = findChildByName(index, part);
        if (!index.isValid())
            return nullptr;
    }
    return &getItem(index);
}

QString SessionModel::getItemName(ItemId id) const
{
    if (auto item = findItem(id))
        return item->name;
    return { };
}

QString SessionModel::getFullItemName(ItemId id) const
{
    auto item = findItem(id);
    if (!item)
        return { };
    const auto fullwidthHyphenMinus = QChar(0xFF0D);
    auto name = item->name;
    const auto end = &sessionItem();
    for (item = item->parent; item && item != end; item = item->parent) {
        const auto sep = (item->type == Item::Type::Block
                ? QChar('.')
                : fullwidthHyphenMinus);
        name = item->name + sep + name;
    }
    return name;
}

QStringList SessionModel::mimeTypes() const
{
    return { QStringLiteral("text/plain"), QStringLiteral("text/uri-list") };
}

Qt::DropActions SessionModel::supportedDragActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

Qt::DropActions SessionModel::supportedDropActions() const
{
    return Qt::CopyAction | Qt::MoveAction;
}

JsonArray SessionModel::generateJsonFromUrls(QModelIndex target,
    const QList<QUrl> &urls) const
{
    auto itemArray = JsonArray();
    const auto addFileItem = [&](auto &item, const QUrl &url) {
        item.name = url.fileName();
        item.fileName = toNativeCanonicalFilePath(url.toLocalFile());

        auto object = JsonObject();
        serialize(object, item, true);
        itemArray.push_back(object);
    };

    for (const auto &url : urls) {
        const auto fileName = url.toLocalFile();
        if (canContainType(target, Item::Type::Shader)
            && FileDialog::isShaderFileName(fileName)) {
            auto item = Shader();
            item.type = Item::Type::Shader;
            const auto sourceType =
                deduceSourceType(SourceType::PlainText, fileName, "");
            item.shaderType = getShaderType(sourceType);
            addFileItem(item, url);
        } else if (canContainType(target, Item::Type::Script)
            && FileDialog::isScriptFileName(fileName)) {
            auto item = Script();
            item.type = Item::Type::Script;
            addFileItem(item, url);
        } else if (canContainType(target, Item::Type::Texture)
            && (FileDialog::isTextureFileName(fileName)
                || FileDialog::isMediaFileName(fileName))) {
            auto item = Texture();
            item.type = Item::Type::Texture;
            if (FileDialog::isAudioFileName(fileName))
                item.sourceType = Texture::SourceType::AudioSpectrum;
            else if (FileDialog::isMediaFileName(fileName))
                item.sourceType = Texture::SourceType::Video;
            initializeTextureSource(item);
            addFileItem(item, url);
        } else if (canContainType(target, Item::Type::Buffer)
            && !FileDialog::isShaderFileName(fileName)
            && !FileDialog::isScriptFileName(fileName)
            && !FileDialog::isTextureFileName(fileName)
            && !FileDialog::isMediaFileName(fileName)) {
            auto item = Buffer();
            item.type = Item::Type::Buffer;
            addFileItem(item, url);
        }
    }
    return itemArray;
}

JsonArray SessionModel::parseDraggedJson(QModelIndex &target,
    const QMimeData *data) const
{
    if (data->hasUrls()) {
        if (!target.isValid())
            target = sessionItemIndex();
        mDraggedJson = generateJsonFromUrls(target, data->urls());
        return mDraggedJson;
    }

    auto text = data->text();
    if (text != mDraggedText) {
        mDraggedText = text;

        const auto document = parseJson(text);
        mDraggedJson = document.is_array() ? *jsonArray(document)
            : document.is_object()         ? JsonArray{ *jsonObject(document) }
                                           : JsonArray();
    }
    return mDraggedJson;
}

bool SessionModel::canDropMimeData(const QMimeData *data, Qt::DropAction action,
    int row, int column, const QModelIndex &parent) const
{
    if (!QAbstractItemModel::canDropMimeData(data, action, row, column, parent))
        return false;

    auto target = parent;
    const auto jsonArray = parseDraggedJson(target, data);
    if (jsonArray.empty())
        return false;

    for (const JsonValue &value : jsonArray) {
        const auto object = jsonObject(value);
        if (!object)
            return false;
        auto ok = false;
        const auto typeName = jsonValue<QString>(*object, "type");
        const auto type = getItemTypeByName(typeName, &ok);
        if (!ok || !canContainType(target, type))
            return false;
    }
    return true;
}

bool SessionModel::load(const QString &fileName, bool strict,
    QString *errorMessage)
{
    auto temporaryErrorMessage = QString();
    if (!errorMessage)
        errorMessage = &temporaryErrorMessage;
    errorMessage->clear();
    QFile file(fileName);
    if (!file.open(QIODevice::ReadOnly))
        return false;

    QMimeData data;
    data.setText(file.readAll());

    auto target = sessionItemIndex();
    auto items = parseDraggedJson(target, &data);
    auto version = QStringLiteral("4.0");
    const auto root = items.size() == 1 ? jsonObject(items.front()) : nullptr;
    if (root && jsonValue<QString>(*root, "type") == "Session") {
        target = {};
        version = jsonValue<QString>(*root, "version", version);
    }
    if (QVersionNumber::fromString(version) < QVersionNumber(5, 0))
        visitDefinitions(items, convertItemTo5_0);

    *errorMessage = validateItems(items, getItemType(target), strict);
    if (!errorMessage->isEmpty())
        return false;

    QDir::setCurrent(QFileInfo(fileName).path());
    if (!target.isValid())
        deleteItem(QModelIndex());

    undoStack().clear();
    undoStack().setUndoLimit(1);

    dropJson(items, 0, target, DropMode::Insert);

    undoStack().clear();
    undoStack().setUndoLimit(0);
    return true;
}

bool SessionModel::reload(const QString &fileName, bool strict,
    QString *errorMessage)
{
    const auto previousDirectory = QDir::currentPath();
    auto sourceModel = SessionModel();
    if (!sourceModel.load(fileName, strict, errorMessage)) {
        QDir::setCurrent(previousDirectory);
        return false;
    }

    const auto sourceJson = sourceModel.getJson({ QModelIndex() });
    if (sourceJson.empty()) {
        QDir::setCurrent(previousDirectory);
        return false;
    }

    auto untitledFileNames = QMap<ItemId, QString>();
    forEachFileItem([&](const FileItem &item) {
        if (FileDialog::isUntitled(item.fileName))
            untitledFileNames.insert(item.id, item.fileName);
    });
    setActiveItems({ });
    beginUndoMacro(tr("Reload Session"));
    deleteItem(QModelIndex());
    dropJson(sourceJson, 0, QModelIndex());
    forEachFileItem([&](const FileItem &item) {
        if (item.fileName.isEmpty())
            if (const auto it = untitledFileNames.constFind(item.id);
                it != untitledFileNames.cend()) {
                setField(&item, FileName, it.value());
            }
    });
    endUndoMacro();
    undoStack().setClean();
    return true;
}

bool SessionModel::save(const QString &fileName)
{
    QDir::setCurrent(QFileInfo(fileName).path());
    std::unique_ptr<QMimeData> mime(mimeData({ QModelIndex() }));
    if (!mime)
        return false;

    QSaveFile file(fileName);
    if (!file.open(QIODevice::WriteOnly))
        return false;

    file.write(mime->text().toUtf8());
    if (!file.commit())
        return false;

    undoStack().setClean();
    return true;
}

QMimeData *SessionModel::mimeData(const QModelIndexList &indexes) const
{
    mDraggedIndices = indexes;
    mDraggedUntitledFileNames.clear();

    auto jsonArray = getJson(indexes);
    auto document =
        (jsonArray.size() != 1 ? JsonValue(jsonArray) : jsonArray.front());
    auto data = new QMimeData();
    data->setText(serializeJson(document));
    return data;
}

bool SessionModel::dropMimeData(const QMimeData *data, Qt::DropAction action,
    int row, int column, const QModelIndex &parent)
{
    Q_UNUSED(column);
    if (action == Qt::IgnoreAction)
        return true;
    if (!canDropMimeData(data, action, row, column, parent))
        return false;

    auto target = parent;
    const auto jsonArray = parseDraggedJson(target, data);
    if (!validateItems(jsonArray, getItemType(target), false).isEmpty())
        return false;

    if (row < 0)
        row = rowCount(target);

    beginUndoMacro("Move");

    if (action == Qt::MoveAction && !mDraggedIndices.empty()) {
        std::stable_sort(mDraggedIndices.begin(), mDraggedIndices.end(),
            [](const auto &a, const auto &b) { return a.row() > b.row(); });
        for (const auto &index : std::as_const(mDraggedIndices)) {
            if (index.parent() == target && index.row() < row)
                --row;
            deleteItem(index);
        }
    }

    // do not allow to drop another Sessioon
    if (!target.isValid() && sessionItemIndex().isValid())
        return false;

    dropJson(jsonArray, row, target, DropMode::Insert);
    mDraggedIndices.clear();

    endUndoMacro();
    return true;
}

void SessionModel::clear()
{
    Q_EMIT aboutToClear();
    mActiveItemIds.clear();
    SessionModelCore::clear();
}

QString SessionModel::ensureFileName(const FileItem &item, QString hint)
{
    auto fileName = item.fileName;
    if (fileName.isEmpty())
        fileName = std::move(hint);
    if (fileName.isEmpty()) {
        if (!FileDialog::getFileExtension(item.name).isEmpty())
            fileName = toNativeCanonicalAbsoluteFilePath(item.name);
        else
            fileName = FileDialog::generateNextUntitledFileName(item.name);
    }
    setField(&item, FileName, fileName);
    return fileName;
}

JsonArray SessionModel::getJson(const QModelIndexList &indexes,
    bool serializingScriptItem) const
{
    auto itemArray = JsonArray();
    if (indexes.size() == 1 && !indexes.first().isValid()) {
        for (const Item *item : getItem({ }).items) {
            auto object = JsonObject();
            serialize(object, *item, true, serializingScriptItem);
            itemArray.push_back(object);
        }
    } else {
        for (const QModelIndex &index : indexes) {
            auto object = JsonObject();
            serialize(object, getItem(index), false, serializingScriptItem);
            itemArray.push_back(object);
        }
    }
    if (!serializingScriptItem) {
        // Only references actually written to disk keep a generated item.
        auto ids = QSet<ItemId>();
        auto groups = QList<JsonObject *>();
        visitDefinitions(itemArray, [&](JsonObject &object) {
            if (jsonValue<bool>(object, "dynamic"))
                groups.append(&object);
            for (const auto &[key, value] : object)
                if (key.ends_with("Id") && value.is_number())
                    ids.insert(value.get<ItemId>());
        });
        for (auto *object : groups) {
            const auto group =
                findItem<Group>(jsonValue<ItemId>(*object, "id"));
            if (!group)
                continue;
            auto children = referencedChildren(*group, ids);
            if (!children.empty())
                (*object)["items"] = std::move(children);
        }
    }
    return itemArray;
}

QString SessionModel::validateInsertion(const Item &parent,
    const JsonObject &object) const
{
    return validateItem(object, parent.type, "$", false, this);
}

QString SessionModel::prepareReplacement(const Item &parent, JsonArray &items)
{
    // Match before changing either the script's model or the editor model.
    // Reserve explicitly requested IDs first, irrespective of sibling order.
    auto requested = QSet<ItemId>();
    auto error = QString();
    visitDefinitions(items, [&](const JsonObject &object) {
        if (const auto id = jsonValue<ItemId>(object, "id")) {
            if (requested.contains(id))
                error = tr("Duplicate replacement item ID %1").arg(id);
            requested.insert(id);
        }
    });
    if (!error.isEmpty())
        return error;

    auto remap = QHash<ItemId, ItemId>();
    const auto match = [&](auto &self, JsonArray &list, Item::Type parentType,
                           const Item *previous) -> void {
        for (auto &value : list) {
            if (!value.is_object()
                || (value.contains("items") && !value["items"].is_array())) {
                error = tr("Invalid replacement item");
                return;
            }
            auto &object = value.get_ref<JsonObject &>();
            const auto id = jsonValue<ItemId>(object, "id");
            const auto existing = id > 0 ? findItem(id) : nullptr;
            auto ok = true;
            const auto type = object.count("type")
                ? getItemTypeByName(jsonValue<QString>(object, "type"), &ok)
                : existing ? existing->type
                           : getDefaultChildType(parentType);
            if (!ok || !canContainType(parentType, type)) {
                error = tr("Invalid replacement item type");
                return;
            }
            if (existing
                && (existing->parent != previous || existing->type != type)) {
                error = tr("Replacement item ID %1 belongs to another item")
                            .arg(id);
                return;
            }
            const auto name = jsonValue<QString>(object, "name");
            const Item *item = existing;
            if (!item && previous && !name.isEmpty())
                for (const auto *candidate : previous->items)
                    if (candidate->type == type && candidate->name == name
                        && !requested.contains(candidate->id)) {
                        item = candidate;
                        requested.insert(item->id);
                        break;
                    }

            auto assigned = item ? item->id : id;
            if (assigned <= 0)
                do {
                    assigned = getNextItemId();
                } while (requested.contains(assigned));
            if (id && id != assigned)
                remap.insert(id, assigned);
            object["id"] = assigned;
            if (value.contains("items")) {
                self(self, value["items"].get_ref<JsonArray &>(), type, item);
                if (!error.isEmpty())
                    return;
            }
        }
    };
    match(match, items, parent.type, &parent);
    if (!error.isEmpty())
        return error;

    visitDefinitions(items, [&](JsonObject &object) {
        for (auto &[key, value] : object) {
            if (!key.ends_with("Id") || !value.is_number())
                continue;
            const auto id = value.get<ItemId>();
            if (id < 0 && !remap.contains(id))
                error = tr("Unknown temporary item ID %1").arg(id);
            else if (remap.contains(id))
                value = remap.value(id);
        }
    });
    return error;
}

void SessionModel::replaceChildren(const QModelIndex &parent,
    const JsonArray &items)
{
    auto keep = QSet<ItemId>();
    for (const auto &value : items)
        keep.insert(value.at("id").get<ItemId>());
    for (auto row = rowCount(parent) - 1; row >= 0; --row) {
        const auto child = index(row, 0, parent);
        if (!keep.contains(getItemId(child)))
            deleteItem(child);
    }
    auto row = 0;
    for (const auto &value : items)
        deserialize(value.get_ref<const JsonObject &>(), parent, row++,
            DropMode::Replace);
}

void SessionModel::dropJson(const JsonArray &json, int row,
    const QModelIndex &parent)
{
    dropJson(json, row, parent, DropMode::Update);
}

void SessionModel::dropJson(const JsonArray &jsonArray, int row,
    const QModelIndex &parent, DropMode mode)
{
    for (const JsonValue &value : jsonArray)
        if (const auto object = jsonObject(value))
            deserialize(*object, parent, row++, mode);

    // fixup item references
    const auto keys = mDroppedIdsReplaced.keys();
    for (ItemId prevId : keys)
        for (const QModelIndex &reference : std::as_const(mDroppedReferences))
            if (data(reference).toInt() == prevId)
                setData(reference, mDroppedIdsReplaced[prevId]);
    mDroppedIdsReplaced.clear();
    mDroppedReferences.clear();
}

void SessionModel::deserialize(const JsonObject &object,
    const QModelIndex &parent, int row, DropMode mode)
{
    auto id = jsonValue<ItemId>(object, "id");
    if (!id)
        id = getNextItemId();

    auto existingItem = findItem(id);
    auto untitledFileName = QString();
    if (existingItem && mode == DropMode::Insert) {
        // generate new id when it collides with an existing item
        const auto prevId = std::exchange(id, getNextItemId());
        mDroppedIdsReplaced.insert(prevId, id);
        existingItem = nullptr;

        if (mDraggedUntitledFileNames.contains(prevId))
            untitledFileName = mDraggedUntitledFileNames[prevId];
    } else if (mDraggedUntitledFileNames.contains(id)) {
        untitledFileName = mDraggedUntitledFileNames[id];
    }

    auto ok = true;
    const auto type = (existingItem ? existingItem->type
            : object.count("type")
            ? getItemTypeByName(jsonValue<QString>(object, "type"), &ok)
            : getDefaultChildType(getItemType(parent)));
    if (!ok || !canContainType(parent, type))
        return;

    const auto dynamic =
        (type == Item::Type::Group && jsonValue<bool>(object, "dynamic"));

    auto index = (existingItem ? getIndex(existingItem)
                               : insertItem(type, parent, row, id, dynamic));

    if (mode == DropMode::Replace && existingItem) {
        moveChild(parent, index.row(), row);
        index = getIndex(existingItem);
        if (object.size() == 1 && object.count("id"))
            return; // A live Item passed back unchanged.

        // A definition replaces all properties, including ones no longer
        // present (for example a previously enabled shader preamble).
        if (!object.count("custom") && !existingItem->custom.isEmpty())
            setField(index, Custom, QVariantMap());
        if (!object.count("fileName") && isFileItemType(type))
            setField(index, FileName, QString());
#define ADD(COLUMN_TYPE, ITEM_TYPE, PROPERTY)                                  \
    if (type == Item::Type::ITEM_TYPE && !object.count(#PROPERTY)) {           \
        static const auto initial = ITEM_TYPE().PROPERTY;                      \
        if (static_cast<const ITEM_TYPE *>(existingItem)->PROPERTY != initial) \
            setField(index, COLUMN_TYPE,                                       \
                variantFromJson(toJsonValue(initial)));                        \
    }
        ADD_EACH_COLUMN_TYPE()
#undef ADD
    }
    // preserve untitled filenames when dragging/copying
    if (!untitledFileName.isEmpty())
        setField(index, FileName, untitledFileName);

    const auto dropColumn =
        [&](const QString &property, const QModelIndex &index,
            SessionModel::ColumnType column, const QVariant &value) {
            if (mode != DropMode::Replace && property.endsWith("Id")) {
                // reference to an already patched id?
                auto it = mDroppedIdsReplaced.find(value.toInt());
                if (it != mDroppedIdsReplaced.end()) {
                    setField(index, column, it.value());
                    return;
                }
                // otherwise remember reference for fixup
                mDroppedReferences.append(getIndex(index, column));
            }
            setField(index, column, value);
        };

    for (const auto &[key, json] : object) {
        const auto property =
            QString::fromUtf8(key.data(), static_cast<qsizetype>(key.size()));
        auto value = variantFromJson(json);

        if (property == "name") {
            setField(index, Name, value);
        } else if (property == "custom") {
            setField(index, Custom, value);
        } else if (property == "fileName") {
            setField(index, FileName,
                toNativeCanonicalAbsoluteFilePath(value.toString()));
        } else if (property == "target") {
            // TODO: remove, added for backward compatibility
            if (value == "Target2DMultisample")
                value = "Target2D";
            if (value == "Target2DMultisampleArray")
                value = "Target2DArray";
            dropColumn(property, index, TextureTarget, value);
        } else {
            const auto &propertyMap = propertyNameColumnTypeMap();
            const auto it = propertyMap.find({ type, property });
            if (it != propertyMap.end())
                dropColumn(property, index, it->second, value);
        }
    }

    const auto children = jsonArray(object, "items");
    if (mode == DropMode::Replace) {
        static const auto empty = JsonArray();
        if (children || rowCount(index))
            replaceChildren(index, children ? *children : empty);
    } else if (children) {
        for (const JsonValue &value : *children)
            if (const auto child = jsonObject(value))
                deserialize(*child, index, -1, mode);
    }
}

void SessionModel::serialize(JsonObject &object, const Item &item,
    bool relativeFilePaths, bool serializingScriptItem) const
{
    object["type"] = getItemTypeName(item.type);
    if (item.type == Item::Type::Session)
        object["version"] = GPUPAD_SESSION_VERSION;
    object["id"] = item.id;
    object["name"] = item.name;
    if (serializingScriptItem || !item.custom.isEmpty())
        object["custom"] = jsonFromVariant(item.custom);

    if (auto fileItem = castItem<FileItem>(item)) {
        const auto &fileName = fileItem->fileName;
        if (serializingScriptItem || !fileName.isEmpty()) {
            if (FileDialog::isUntitled(fileName) && !serializingScriptItem) {
                mDraggedUntitledFileNames[item.id] = fileName;
            } else {
                object["fileName"] = (relativeFilePaths
                        ? toForwardSlashRelativeFilePath(fileName)
                        : fileName);
                if (!serializingScriptItem
                    && QFileInfo(fileName).fileName() == item.name)
                    object.erase("name");
            }
        }
    }

#define ADD(COLUMN_TYPE, ITEM_TYPE, PROPERTY)             \
    if (item.type == Item::Type::ITEM_TYPE                \
        && (serializingScriptItem                         \
            || shouldSerializeColumn(item, COLUMN_TYPE))) \
        object[#PROPERTY] =                               \
            toJsonValue(static_cast<const ITEM_TYPE &>(item).PROPERTY);

    ADD_EACH_COLUMN_TYPE()
#undef ADD

    if (!serializingScriptItem && !item.items.empty()
        && !isDynamicGroup(item)) {
        auto items = JsonArray();
        for (const Item *item : item.items) {
            auto sub = JsonObject();
            serialize(sub, *item, relativeFilePaths);
            items.push_back(sub);
        }
        object["items"] = items;
    }
}

bool SessionModel::shouldSerializeColumn(const Item &item,
    ColumnType column) const
{
    auto result = true;
    switch (item.type) {
    case Item::Type::Session: {
        const auto &session = static_cast<const Session &>(item);
        result &= (column != SessionLibraries || !session.libraries.isEmpty());
        for (auto c : {
                 SessionApiVersion,
                 SessionFlipViewport,
                 SessionReverseCulling,
             })
            result &= (column != c || rendererHasSetting(session.renderer, c));
        break;
    }

    case Item::Type::Group: {
        const auto &group = static_cast<const Group &>(item);
        result &= (column != GroupCondition || !group.condition.isEmpty());
        result &= (column != GroupCacheKey || !group.cacheKey.isEmpty());
        result &= (column != GroupDynamic || (group.dynamic));
        break;
    }

    case Item::Type::Shader: {
        const auto &shader = static_cast<const Shader &>(item);
        result &= (column != ShaderEntryPoint
            || (getShaderLanguage(shader) != Session::ShaderLanguage::GLSL));
        result &= (column != ShaderPreamble || !shader.preamble.isEmpty());
        result &=
            (column != ShaderIncludePaths || !shader.includePaths.isEmpty());
        break;
    }

    case Item::Type::Record: {
        const auto &record = static_cast<const Record &>(item);
        const auto hit = (record.recordType == Record::RecordType::Hit);
        result &= (column != RecordShaderId || !hit);
        result &= (column != RecordIntersectionShaderId
            || (hit && record.intersectionShaderId));
        result &=
            (column != RecordAnyHitShaderId || (hit && record.anyHitShaderId));
        result &= (column != RecordClosestHitShaderId
            || (hit && record.closestHitShaderId));
        break;
    }

    case Item::Type::Texture: {
        const auto &texture = static_cast<const Texture &>(item);
        auto kind = getKind(texture);
        const auto audioSource = isAudioSource(texture.sourceType);
        result &= (column != TextureSourceType
            || texture.sourceType != Texture::SourceType::NoSource);
        result &= (column != TextureAudioVolume || audioSource);
        result &=
            (column != TextureHeight || (kind.dimensions > 1 && !kind.cubeMap));
        result &= (column != TextureDepth || kind.dimensions > 2);
        result &= (column != TextureLevels || !texture.levels.isEmpty());
        result &= (column != TextureLayers || kind.array);
        break;
    }

    case Item::Type::Binding: {
        const auto &binding = static_cast<const Binding &>(item);
        const auto uniform =
            (binding.bindingType == Binding::BindingType::Uniform);
        const auto texture =
            (binding.bindingType == Binding::BindingType::Texture);
        const auto sampler =
            (binding.bindingType == Binding::BindingType::Sampler);
        const auto image = (binding.bindingType == Binding::BindingType::Image);
        const auto textureBuffer =
            (binding.bindingType == Binding::BindingType::TextureBuffer);
        const auto buffer =
            (binding.bindingType == Binding::BindingType::Buffer);
        const auto block =
            (binding.bindingType == Binding::BindingType::BufferBlock);
        const auto subroutine =
            (binding.bindingType == Binding::BindingType::Subroutine);
        const auto accelerationStructure = (binding.bindingType
            == Binding::BindingType::AccelerationStructure);
        result &= (column != BindingBindingSetId
            || binding.bindingType == Binding::BindingType::BindingSet);
        result &= (column != BindingEditor
            || (uniform && !binding.editor.isEmpty()));
        result &= (column != BindingValues || uniform);
        result &= (column != BindingTextureId || image || texture);
        result &= (column != BindingSamplerId || texture || sampler);
        result &= (column != BindingHistoryIndex
            || texture || image || buffer || block || textureBuffer);
        result &= (column != BindingBaseLevel || texture);
        result &= (column != BindingLevelCount || texture);
        result &= (column != BindingBaseLayer || texture);
        result &= (column != BindingLayerCount || texture);
        result &= (column != BindingLevel || image);
        result &= (column != BindingLayer || image);
        result &= (column != BindingImageFormat || image || textureBuffer);
        result &= (column != BindingBufferId || buffer || textureBuffer);
        result &= (column != BindingBlockId || block);
        result &= (column != BindingSubroutine || subroutine);
        result &=
            (column != BindingAccelerationStructureId || accelerationStructure);
        break;
    }

    case Item::Type::Attachment: {
        const auto &attachment = static_cast<const Attachment &>(item);
        auto kind = TextureKind();
        if (auto texture = findItem<Texture>(attachment.textureId))
            kind = getKind(*texture);
        result &= (column != AttachmentLayer || kind.array);
        result &= (column != AttachmentBlendColorEq || kind.color);
        result &= (column != AttachmentBlendColorSource || kind.color);
        result &= (column != AttachmentBlendColorDest || kind.color);
        result &= (column != AttachmentBlendAlphaEq || kind.color);
        result &= (column != AttachmentBlendAlphaSource || kind.color);
        result &= (column != AttachmentBlendAlphaDest || kind.color);
        result &= (column != AttachmentColorWriteMask || kind.color);
        result &= (column != AttachmentDepthComparisonFunc || kind.depth);
        result &= (column != AttachmentDepthOffsetSlope || kind.depth);
        result &= (column != AttachmentDepthOffsetConstant || kind.depth);
        result &= (column != AttachmentDepthClamp || kind.depth);
        result &= (column != AttachmentDepthWrite || kind.depth);
        result &=
            (column != AttachmentStencilFrontComparisonFunc || kind.stencil);
        result &= (column != AttachmentStencilFrontReference || kind.stencil);
        result &= (column != AttachmentStencilFrontReadMask || kind.stencil);
        result &= (column != AttachmentStencilFrontFailOp || kind.stencil);
        result &= (column != AttachmentStencilFrontDepthFailOp || kind.stencil);
        result &= (column != AttachmentStencilFrontDepthPassOp || kind.stencil);
        result &= (column != AttachmentStencilFrontWriteMask || kind.stencil);
        result &=
            (column != AttachmentStencilBackComparisonFunc || kind.stencil);
        result &= (column != AttachmentStencilBackReference || kind.stencil);
        result &= (column != AttachmentStencilBackReadMask || kind.stencil);
        result &= (column != AttachmentStencilBackFailOp || kind.stencil);
        result &= (column != AttachmentStencilBackDepthFailOp || kind.stencil);
        result &= (column != AttachmentStencilBackDepthPassOp || kind.stencil);
        result &= (column != AttachmentStencilBackWriteMask || kind.stencil);
        break;
    }

    case Item::Type::Call: {
        const auto &call = static_cast<const Call &>(item);
        const auto kind = getKind(call);
        const auto callType = call.callType;
        result &= (column != CallGroupId || kind.invoke);
        result &= (column != CallCode || callType == Call::CallType::Evaluate);
        result &= (column != CallProgramId || kind.draw || kind.compute
            || kind.invoke);
        result &= (column != CallShaderTableId || kind.trace);
        result &= (column != CallTargetId || kind.draw || kind.invoke);
        result &= (column != CallVertexStreamId || kind.invoke
            || (kind.draw && !kind.mesh));
        result &= (column != CallPrimitiveType || (kind.draw && !kind.mesh));
        result &= (column != CallPatchVertices || kind.patches);
        result &= (column != CallIndexBufferBlockId || kind.invoke
            || (kind.draw && !kind.mesh));
        result &= (column != CallCount
            || ((kind.draw && !kind.mesh) && !kind.indirect));
        result &= (column != CallFirst
            || (kind.draw && !kind.mesh && !kind.indirect));
        result &= (column != CallInstanceCount
            || (kind.draw && !kind.mesh && !kind.indirect));
        result &= (column != CallBaseInstance
            || (kind.draw && !kind.mesh && !kind.indirect));
        result &= (column != CallBaseVertex
            || (kind.draw && !kind.mesh && !kind.indirect));
        result &= (column != CallIndirectBufferBlockId || kind.indirect);
        result &= (column != CallDrawCount || (kind.draw && kind.indirect));
        result &= (column != CallWorkGroups || kind.usesWorkGroups());
        result &= (column != CallLaunchSize || kind.usesLaunchSize());
        result &= (column != CallCondition || !call.condition.isEmpty());
        result &= (column != CallExecuteOn || !kind.sound);
        result &= (column != CallResourceId || kind.resource);
        result &= (column != CallFromResourceId || kind.fromResource);
        result &= (column != CallHistoryLength
            || callType == Call::CallType::AdvanceHistory);
        if (column == CallClearColor || column == CallClearDepth
            || column == CallClearStencil)
            result &= callType == Call::CallType::Clear
                && findItem<Texture>(call.resourceId);
        break;
    }

    case Item::Type::Script: {
        const auto &script = static_cast<const Script &>(item);
        result &= (column != FileName || !script.fileName.isEmpty());
        break;
    }

    case Item::Type::Target: {
        const auto &target = static_cast<const Target &>(item);
        const auto hasAttachments = !target.items.empty();
        result &= (column != TargetDefaultWidth || !hasAttachments);
        result &= (column != TargetDefaultHeight || !hasAttachments);
        result &= (column != TargetDefaultLayers || !hasAttachments);
        result &= (column != TargetDefaultSamples || !hasAttachments);
        break;
    }

    case Item::Type::Geometry: {
        const auto &geometry = static_cast<const Geometry &>(item);
        const auto hasTriangles =
            (geometry.geometryType == Geometry::GeometryType::Triangles);
        result &= (column != GeometryIndexBufferBlockId || hasTriangles);
        result &= (column != GeometryTransformBufferBlockId || hasTriangles);
        break;
    }

    default: break;
    }
    return result;
}

bool rendererHasSetting(Session::Renderer renderer,
    SessionModel::ColumnType column)
{
    using R = Session::Renderer;
    using CT = SessionModel::ColumnType;
    switch (column) {
    default:                        break;
    case CT::SessionApiVersion:     return (renderer == R::Vulkan);
    case CT::SessionReverseCulling: return (renderer != R::OpenGL);
    case CT::SessionFlipViewport:   return (renderer != R::OpenGL);
    }
    return false;
}
