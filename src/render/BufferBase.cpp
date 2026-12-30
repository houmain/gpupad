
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

    mDeviceCopyModified = true;
    other.mDeviceCopyModified = true;
    ++mContentRevision;
    ++other.mContentRevision;
    return true;
}
