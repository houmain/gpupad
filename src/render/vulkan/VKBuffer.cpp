#include "VKBuffer.h"
#include "Singletons.h"
#include <QScopeGuard>

VKBuffer::VKBuffer(const Buffer &buffer, VKRenderSession &renderSession)
    : BufferBase(buffer, renderSession.getBufferSize(buffer))
    , mUsage(defaultUsage())
{
    mUsedItems += buffer.id;
    for (const auto item : buffer.items)
        if (auto block = static_cast<const Block *>(item)) {
            mUsedItems += block->id;
            for (const auto item : block->items)
                if (auto field = static_cast<const Block *>(item))
                    mUsedItems += field->id;
        }
}

VKBuffer::VKBuffer(int size) : BufferBase(size), mUsage(defaultUsage()) { }

KDGpu::BufferUsageFlags VKBuffer::defaultUsage() const
{
    // TODO: reduce default usage
    return KDGpu::BufferUsageFlags{ KDGpu::BufferUsageFlagBits::TransferSrcBit
        | KDGpu::BufferUsageFlagBits::TransferDstBit
        | KDGpu::BufferUsageFlagBits::UniformBufferBit
        | KDGpu::BufferUsageFlagBits::StorageBufferBit
        | KDGpu::BufferUsageFlagBits::StorageTexelBufferBit
        | KDGpu::BufferUsageFlagBits::VertexBufferBit
        | KDGpu::BufferUsageFlagBits::IndexBufferBit
        | KDGpu::BufferUsageFlagBits::IndirectBufferBit };
}

void VKBuffer::addUsage(KDGpu::BufferUsageFlags usage)
{
    // TODO: not ideal to update usage of already created buffer
    if (mBuffer.isValid() && (mUsage & usage) != usage) {
        Q_ASSERT(!mDeviceAddressObtained);
        mBuffer = {};
    }
    mUsage |= usage;
}

bool VKBuffer::clear(VKContext &context)
{
    updateReadWriteBuffer(context);

    memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::MemoryWriteBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    context.commandRecorder->clearBuffer({
        .dstBuffer = buffer(),
        .byteSize = static_cast<uint64_t>(mSize),
    });
    markDeviceWrite();
    return true;
}

void VKBuffer::copy(VKContext &context, VKBuffer &source)
{
    source.updateReadOnlyBuffer(context);

    source.memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::MemoryReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    updateReadWriteBuffer(context);

    memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::MemoryWriteBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    context.commandRecorder->copyBuffer({
        .src = source.buffer(),
        .dst = buffer(),
        .byteSize = static_cast<uint64_t>(std::min(source.mSize, mSize)),
    });
    markDeviceWrite();
}

bool VKBuffer::swap(VKContext &context, VKBuffer &other)
{
    updateReadOnlyBuffer(context);
    other.updateReadOnlyBuffer(context);
    if (!BufferBase::swap(other))
        return false;
    std::swap(mBuffer, other.mBuffer);
    std::swap(mCurrentAccessMask, other.mCurrentAccessMask);
    std::swap(mCurrentStage, other.mCurrentStage);
    std::swap(mDeviceAddressObtained, other.mDeviceAddressObtained);
    return true;
}

void VKBuffer::updateReadOnlyBuffer(VKContext &context)
{
    reload();
    createBuffer(context.device);
    upload(context);
}

void VKBuffer::updateReadWriteBuffer(VKContext &context)
{
    reload();
    createBuffer(context.device);
    upload(context);
    mDeviceCopyModified = true;
}

void VKBuffer::reload()
{
    auto prevData = mData;
    if (!historyIndex && !mFileName.isEmpty())
        if (!Singletons::fileCache().getBinary(mFileName, &mData))
            if (!FileDialog::isEmptyOrUntitled(mFileName))
                mMessages.insert(mItemId,
                    MessageType::LoadingFileFailed, mFileName);

    if (mSize > mData.size())
        mData.append(QByteArray(mSize - mData.size(), 0));

    mSystemCopyModified |= !mData.isSharedWith(prevData);
}

void VKBuffer::createBuffer(KDGpu::Device &device)
{
    if (mBuffer.isValid())
        return;

    mBuffer = device.createBuffer({
        .size = static_cast<KDGpu::DeviceSize>(mSize),
        .usage = mUsage,
        .memoryUsage = KDGpu::MemoryUsage::GpuOnly,
    });
}

KDGpu::Buffer VKBuffer::createStagingBuffer(KDGpu::Device &device,
    KDGpu::BufferUsageFlagBits usage)
{
    return device.createBuffer({
        .size = static_cast<KDGpu::DeviceSize>(mSize),
        .usage = usage,
        .memoryUsage = KDGpu::MemoryUsage::CpuOnly,
    });
}

void VKBuffer::upload(VKContext &context)
{
    if (!mSystemCopyModified)
        return;

    createBuffer(context.device);

    if (context.commandRecorder) {
        memoryBarrier(*context.commandRecorder,
            KDGpu::AccessFlagBit::TransferWriteBit,
            KDGpu::PipelineStageFlagBit::AllCommandsBit);

        auto &stagingBuffer =
            context.stagingBuffers.emplace_back(createStagingBuffer(
                context.device, KDGpu::BufferUsageFlagBits::TransferSrcBit));

        auto mappedData = stagingBuffer.map();
        std::memcpy(mappedData, mData.constData(), mData.size());
        stagingBuffer.unmap();

        context.commandRecorder->copyBuffer({
            .src = stagingBuffer,
            .dst = mBuffer,
            .byteSize = static_cast<size_t>(mSize),
        });
    } else {
        context.queue.waitForUploadBufferData({
            .destinationBuffer = mBuffer,
            .data = mData.constData(),
            .byteSize = static_cast<KDGpu::DeviceSize>(mData.size()),
        });
    }
    ++mContentRevision;
    mSystemCopyModified = mDeviceCopyModified = false;
}

void VKBuffer::beginDownload(VKContext &context, bool checkModifications)
{
    if (!mDeviceCopyModified)
        return;

    updateReadOnlyBuffer(context);

    Q_ASSERT(!mDownloadBuffer.isValid());
    mDownloadBuffer = createStagingBuffer(context.device,
        KDGpu::BufferUsageFlagBits::TransferDstBit);

    memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::TransferReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    context.commandRecorder->copyBuffer({
        .src = mBuffer,
        .dst = mDownloadBuffer,
        .byteSize = static_cast<KDGpu::DeviceSize>(mSize),
    });

    mSystemCopyModified = mDeviceCopyModified = false;
    mCheckModification = checkModifications;
}

bool VKBuffer::finishDownload()
{
    auto modified = false;
    if (mDownloadBuffer.isValid()) {
        const auto mappedData = mDownloadBuffer.map();
        if (!mCheckModification
            || std::memcmp(mData.data(), mappedData, mData.size()) != 0) {
            std::memcpy(mData.data(), mappedData, mData.size());
            modified = true;
        }
        mDownloadBuffer.unmap();
        mDownloadBuffer = {};
    }
    return modified;
}

void VKBuffer::memoryBarrier(KDGpu::CommandRecorder &commandRecorder,
    KDGpu::AccessFlags accessMask, KDGpu::PipelineStageFlags stage)
{
    if (!mBuffer.isValid())
        return;

    commandRecorder.bufferMemoryBarrier(KDGpu::BufferMemoryBarrierOptions{
        .srcStages = mCurrentStage,
        .srcMask = mCurrentAccessMask,
        .dstStages = stage,
        .dstMask = accessMask,
        .buffer = mBuffer,
    });
    mCurrentStage = stage;
    mCurrentAccessMask = accessMask;
}

void VKBuffer::prepareIndirectBuffer(VKContext &context)
{
    updateReadOnlyBuffer(context);

    memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::IndirectCommandReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);
}

void VKBuffer::prepareVertexBuffer(VKContext &context)
{
    updateReadOnlyBuffer(context);

    memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::VertexAttributeReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);
}

void VKBuffer::prepareIndexBuffer(VKContext &context)
{
    updateReadOnlyBuffer(context);

    memoryBarrier(*context.commandRecorder, KDGpu::AccessFlagBit::IndexReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);
}

void VKBuffer::prepareUniformBuffer(VKContext &context)
{
    updateReadOnlyBuffer(context);

    memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::UniformReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);
}

void VKBuffer::prepareShaderStorageBuffer(VKContext &context, bool readable,
    bool writeable)
{
    if (writeable) {
        updateReadWriteBuffer(context);
    } else {
        updateReadOnlyBuffer(context);
    }
    auto accessMask = KDGpu::AccessFlags{};
    if (readable)
        accessMask |= KDGpu::AccessFlagBit::ShaderStorageReadBit;
    if (writeable)
        accessMask |= KDGpu::AccessFlagBit::ShaderStorageWriteBit;

    memoryBarrier(*context.commandRecorder, accessMask,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);
}

void VKBuffer::prepareStorageTexelBuffer(VKContext &context, bool readable,
    bool writeable)
{
    prepareShaderStorageBuffer(context, readable, writeable);
}

void VKBuffer::prepareAccelerationStructureGeometry(VKContext &context)
{
    addUsage(
        KDGpu::BufferUsageFlagBits::AccelerationStructureBuildInputReadOnlyBit
        | KDGpu::BufferUsageFlagBits::ShaderDeviceAddressBit);
    updateReadOnlyBuffer(context);

    memoryBarrier(*context.commandRecorder,
        KDGpu::AccessFlagBit::AccelerationStructureReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);
}

uint64_t VKBuffer::getDeviceAddress(VKContext &context)
{
    addUsage(KDGpu::BufferUsageFlagBits::ShaderDeviceAddressBit);
    updateReadOnlyBuffer(context);
    mDeviceAddressObtained = true;
    return mBuffer.bufferDeviceAddress();
}
