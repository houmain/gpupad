#pragma once

#include "message/MessageList.h"
#include <QJSValue>
#include <array>
#include <optional>
#include <QQmlPropertyMap>

class AppScriptObject;
class SessionModel;
struct Binding;

class ItemScriptObject : public QQmlPropertyMap
{
    Q_OBJECT

public:
    ItemScriptObject(AppScriptObject *appScriptObject, ItemId itemId);

    bool updateProperties();

    Q_INVOKABLE QJSValue properties();
    Q_INVOKABLE QJSValue parent();
    Q_INVOKABLE QJSValue getItem(QJSValue itemIdent);
    Q_INVOKABLE QJSValue findItem(QJSValue itemIdent);
    Q_INVOKABLE QJSValue findItem(QJSValue itemIdent, bool searchSubItems);
    Q_INVOKABLE QJSValue findItems(QJSValue itemIdent);
    Q_INVOKABLE QJSValue findItems(QJSValue itemIdent, bool searchSubItems);
    Q_INVOKABLE QJSValue trackItems(QJSValue itemIdent, QJSValue callback);
    Q_INVOKABLE QJSValue trackItems(QJSValue itemIdent, bool searchSubItems,
        QJSValue callback);
    Q_INVOKABLE void untrackItems(int trackingIndex);

    Q_INVOKABLE QJSValue insert(QJSValue object);
    Q_INVOKABLE QJSValue insertBefore(QJSValue object);
    Q_INVOKABLE QJSValue insertAfter(QJSValue object);
    Q_INVOKABLE void replaceItems(QJSValue array);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void remove();

    Q_INVOKABLE void select();
    Q_INVOKABLE void activate();

protected:
    template <class T>
    ItemScriptObject(T *self, AppScriptObject *app, ItemId id)
        : QQmlPropertyMap(self, nullptr)
        , mAppScriptObject(*app)
        , mItemId(id)
    {
        updateProperties();
    }

    AppScriptObject &mAppScriptObject;
    const ItemId mItemId;
    const SessionModel &model() const;
    int evaluateInt(const QString &expression, ItemId id, bool layout = true) const;
    mutable bool mEvaluating{};

private:
    QVariant updateValue(const QString &key, const QVariant &input) override;
};

class BindingScriptObject final : public ItemScriptObject
{
    Q_OBJECT
    Q_PROPERTY(QJSValue value READ expression WRITE setExpression)
    Q_PROPERTY(QJSValue $value READ uniformValue)
    Q_PROPERTY(QJSValue $values READ uniformValues)
    Q_PROPERTY(QJSValue $size READ size)
    Q_PROPERTY(QJSValue $width READ width)
    Q_PROPERTY(QJSValue $height READ height)
    Q_PROPERTY(QJSValue $depth READ depth)

public:
    BindingScriptObject(AppScriptObject *app, ItemId id)
        : ItemScriptObject(this, app, id)
    {
    }

private:
    const Binding *uniformBinding() const;
    QJSValue expression() const;
    void setExpression(QJSValue expression);
    QJSValue uniformValue() const { return uniformValues().property(0); }
    QJSValue uniformValues() const;
    QJSValue imageSize(int axis) const;
    QJSValue size() const { return imageSize(-1); }
    QJSValue width() const { return imageSize(0); }
    QJSValue height() const { return imageSize(1); }
    QJSValue depth() const { return imageSize(2); }
};

class FileItemScriptObject : public ItemScriptObject
{
    Q_OBJECT

public:
    using ItemScriptObject::ItemScriptObject;
    Q_INVOKABLE QJSValue openEditor();
};

class SourceScriptObject : public FileItemScriptObject
{
    Q_OBJECT

public:
    using FileItemScriptObject::FileItemScriptObject;
    SourceScriptObject(AppScriptObject *app, ItemId id)
        : FileItemScriptObject(this, app, id)
    {
    }

    Q_INVOKABLE QJSValue getSource();
    Q_INVOKABLE void setSource(QString source);
};

class ShaderScriptObject final : public SourceScriptObject
{
    Q_OBJECT

public:
    ShaderScriptObject(AppScriptObject *app, ItemId id)
        : SourceScriptObject(this, app, id)
    {
    }

    Q_INVOKABLE QJSValue processShader(QString processType);
};

class ResourceScriptObject : public FileItemScriptObject
{
    Q_OBJECT
    Q_PROPERTY(int $historyLength READ historyLength)
    Q_PROPERTY(qint64 $historyUpdates READ historyUpdates)

public:
    using FileItemScriptObject::FileItemScriptObject;
    Q_INVOKABLE qint64 getHistoryAge(int index) const;

private:
    const class ResourceHistory *history() const;
    int historyLength() const;
    qint64 historyUpdates() const;
};

class TextureScriptObject final : public ResourceScriptObject
{
    Q_OBJECT
    Q_PROPERTY(int $width READ width)
    Q_PROPERTY(int $height READ height)
    Q_PROPERTY(int $depth READ depth)
    Q_PROPERTY(int $layers READ layers)
    Q_PROPERTY(int $levels READ levels)
    Q_PROPERTY(QJSValue $size READ size)

public:
    TextureScriptObject(AppScriptObject *app, ItemId id)
        : ResourceScriptObject(this, app, id)
    {
    }

    Q_INVOKABLE QJSValue getData();
    Q_INVOKABLE void setData(QJSValue data);
    Q_INVOKABLE QJSValue getDeviceHandle();

    int layers() const;
    Q_INVOKABLE QJSValue getLevelSize(int level) const;
    std::optional<std::array<int, 3>> levelDimensions(int level) const;

private:
    int width() const { return dimensions(nullptr, 0)[0]; }
    int height() const { return dimensions(nullptr, 1)[1]; }
    int depth() const { return dimensions(nullptr, 2)[2]; }
    int levels() const;
    QJSValue size() const;
    std::array<int, 3> dimensions(int *levelCount = nullptr, int axis = -1) const;
};

class BufferScriptObject final : public ResourceScriptObject
{
    Q_OBJECT
    Q_PROPERTY(qint64 $size READ size)

public:
    BufferScriptObject(AppScriptObject *app, ItemId id)
        : ResourceScriptObject(this, app, id)
    {
    }

    Q_INVOKABLE QJSValue getData();
    Q_INVOKABLE void setData(QJSValue data);
    Q_INVOKABLE QJSValue getDeviceHandle();

private:
    qint64 size() const;
};

class BlockScriptObject final : public ItemScriptObject
{
    Q_OBJECT
    Q_PROPERTY(int $offset READ offset)
    Q_PROPERTY(int $rowCount READ rowCount)
    Q_PROPERTY(int $stride READ stride)
    Q_PROPERTY(qint64 $size READ size)

public:
    BlockScriptObject(AppScriptObject *app, ItemId id)
        : ItemScriptObject(this, app, id)
    {
    }

    Q_INVOKABLE void setData(QJSValue data);
    Q_INVOKABLE QJSValue getRows(QJSValue first = {}, QJSValue count = {});
    Q_INVOKABLE void setRows(QJSValue rows);

private:
    struct RowLayout;
    void writeData(const QByteArray &bytes, const RowLayout *layout = nullptr);
    int offset() const;
    int rowCount() const;
    int stride() const;
    qint64 size() const { return qint64(rowCount()) * stride(); }
};

class GroupScriptObject final : public ItemScriptObject
{
    Q_OBJECT
    Q_PROPERTY(int $iterations READ iterations)

public:
    GroupScriptObject(AppScriptObject *app, ItemId id)
        : ItemScriptObject(this, app, id)
    {
    }

private:
    int iterations() const;
};
