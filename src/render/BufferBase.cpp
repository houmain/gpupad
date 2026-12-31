
#include "BufferBase.h"
#include "EvaluatedProperties.h"
#include "FileDialog.h"

int IndexLayout::elementSize(const Block &block)
{
    auto size = 0;
    for (auto item : block.items)
        if (auto field = castItem<Field>(item))
            size += getFieldSize(*field);
    return size;
}

IndexLayout::IndexLayout(const Block &block, BlockLayout layout,
    QSet<ItemId> &usedItems)
    : indexSize(elementSize(block))
    , offset(std::max(0, layout.offset))
{
    usedItems += block.parent->id;
    usedItems += block.id;
    for (auto item : block.items)
        usedItems += item->id;
    if (indexSize > 0)
        count = std::max(0, layout.rowCount) * (getBlockStride(block) / indexSize);
}

IndirectLayout::IndirectLayout(const Block &block, BlockLayout layout,
    QSet<ItemId> &usedItems)
    : offset(std::max(0, layout.offset))
    , stride(getBlockStride(block))
    , count(std::max(0, layout.rowCount))
{
    usedItems += block.parent->id;
    usedItems += block.id;
    for (auto item : block.items)
        usedItems += item->id;
}

bool IndirectLayout::validate(const Call &call, const CallKind &kind,
    const BufferBase *buffer, MessageList &messages) const
{
    if (!buffer) {
        messages.insert(call.id, MessageType::IndirectBufferNotAssigned);
        return false;
    }
    const auto expected = kind.indirectCommandSize();
    if (stride != expected) {
        messages.insert(call.indirectBufferBlockId, MessageType::InvalidIndirectStride,
            QStringLiteral("%1/%2 bytes").arg(stride).arg(expected));
        return false;
    }
    if (offset % sizeof(uint32_t)) {
        messages.insert(call.indirectBufferBlockId, MessageType::CallFailed,
            "Indirect command offset must be a multiple of 4 bytes");
        return false;
    }
    if ((!kind.draw && !count) || offset + qint64(count) * stride > buffer->size()) {
        messages.insert(call.id, MessageType::CallFailed,
            "Indirect commands exceed buffer size");
        return false;
    }
    return true;
}

BufferBase::BufferBase(int size) : mSize(size)
{
    Q_ASSERT(size > 0);
}

BufferBase::BufferBase(const Buffer &buffer, int size)
    : mItemId(buffer.id)
    , mFileName(buffer.fileName)
    , mSize(size)
{
    Q_ASSERT(size > 0);
}

void BufferBase::updateUntitledFilename(const BufferBase &rhs)
{
    if (mSize == rhs.mSize && FileDialog::isEmptyOrUntitled(mFileName)
        && FileDialog::isEmptyOrUntitled(rhs.mFileName))
        mFileName = rhs.mFileName;
}

bool BufferBase::operator==(const BufferBase &rhs) const
{
    return std::tie(mFileName, mSize) == std::tie(rhs.mFileName, rhs.mSize);
}

QByteArray &BufferBase::writableData()
{
    mSystemCopyModified = true;
    if (mData.isNull())
        mData.resize(mSize);
    return mData;
}

void BufferBase::markDeviceWrite()
{
    ++mContentRevision;
    mDeviceCopyModified = true;
}

bool BufferBase::swap(BufferBase &other)
{
    if (mSize != other.mSize)
        return false;

    markDeviceWrite();
    other.markDeviceWrite();
    return true;
}
