#pragma once

#include "message/MessageList.h"
#include "session/Item.h"
#include <cstdint>

struct BlockLayout;

struct IndexLayout
{
    IndexLayout() = default;
    IndexLayout(const Block &block, BlockLayout layout, QSet<ItemId> &usedItems);
    static int elementSize(const Block &block);

    int indexSize{};
    int offset{};
    int count{};
};

class BufferBase
{
public:
    bool operator==(const BufferBase &rhs) const;
    void updateUntitledFilename(const BufferBase &rhs);

    int historyIndex{};
    ItemId itemId() const { return mItemId; }
    const QByteArray &data() const { return mData; }
    QByteArray &writableData();
    const QString &fileName() const { return mFileName; }
    const QSet<ItemId> &usedItems() const { return mUsedItems; }
    int size() const { return mSize; }
    uint64_t contentRevision() const { return mContentRevision; }
    void markDeviceWrite();

protected:
    explicit BufferBase(int size);
    BufferBase(const Buffer &buffer, int size);
    bool swap(BufferBase &other);

    MessageList mMessages;
    ItemId mItemId{};
    QString mFileName;
    int mSize{};
    QByteArray mData;
    QSet<ItemId> mUsedItems;
    bool mSystemCopyModified{};
    bool mDeviceCopyModified{};
    uint64_t mContentRevision{};
};

struct IndirectLayout
{
    IndirectLayout() = default;
    IndirectLayout(const Block &block, BlockLayout layout, QSet<ItemId> &usedItems);
    bool validate(const Call &call, const CallKind &kind,
        const BufferBase *buffer, MessageList &messages) const;

    uint32_t offset{};
    int stride{};
    int count{};
};
