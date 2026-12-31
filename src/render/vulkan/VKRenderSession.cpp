#include "VKRenderSession.h"
#include "VKBuffer.h"
#include "VKCall.h"
#include "VKDevice.h"
#include "VKProgram.h"
#include "VKStream.h"
#include "VKTarget.h"
#include "VKTexture.h"
#include "VKAccelerationStructure.h"
#include "VKGeometrySet.h"
#include "render/RenderSessionBase_CommandQueue.h"
#include <algorithm>
#include <functional>
#include <type_traits>

struct VKRenderSession::CommandQueue
{
    ~CommandQueue()
    {
        context.device.waitUntilIdle();
        for (auto &[itemId, texture] : textures)
            texture.release(context.device);
        for (auto &[id, versions] : textureHistory)
            for (auto &texture : versions)
                texture.release(context.device);
        for (auto &[key, texture] : audioTextures)
            texture.release(context.device);
    }

    using Call = VKCall;
    using Texture = VKTexture;
    VKContext context;
    std::map<ItemId, VKTexture> textures;
    std::map<ItemId, VKBuffer> buffers;
    std::map<ItemId, VKProgram> programs;
    std::map<ItemId, VKTarget> targets;
    std::map<ItemId, VKStream> vertexStreams;
    std::map<ItemId, VKGeometrySet> geometrySets;
    std::map<ItemId, VKAccelerationStructure> accelerationStructures;
    std::map<SoundBufferKey, VKBuffer> soundBuffers;
    std::map<AudioTextureKey, VKTexture> audioTextures;
    std::map<ItemId, std::deque<VKTexture>> textureHistory;
    std::map<ItemId, std::deque<VKBuffer>> bufferHistory;
    Commands commands;
    std::vector<VKProgram> failedPrograms;
    std::vector<std::pair<VKTexture *, VKTexture *>> textureSwaps;

    void addTextureSwap(VKTexture *texture, VKTexture *fromTexture)
    {
        if (texture && fromTexture)
            textureSwaps.emplace_back(texture, fromTexture);
    }

    void prepareTextureSwaps()
    {
        // Multiple passes propagate usage across connected swap chains.
        for (auto i = size_t{}; i < textureSwaps.size(); ++i)
            for (const auto &[texture, fromTexture] : textureSwaps)
                texture->prepareForSwap(*fromTexture);

        // History slots only swap with their current texture. Its usage is
        // complete once ordinary swaps have been resolved.
        for (auto &[id, versions] : textureHistory) {
            auto &current = textures.at(id);
            for (auto &slot : versions)
                current.prepareForSwap(slot);
        }
    }
};

VKRenderSession::VKRenderSession(RendererPtr renderer)
    : RenderSessionBase(std::move(renderer))
{
}

VKRenderSession::~VKRenderSession()
{
    releaseResources();
}

VKDevice &VKRenderSession::vkDevice()
{
    return RenderSessionBase::renderer().device<VKDevice>();
}

KDGpu::Device &VKRenderSession::device()
{
    Q_ASSERT(mCommandQueue);
    return mCommandQueue->context.device;
}

void VKRenderSession::createCommandQueue()
{
    Q_ASSERT(!mPrevCommandQueue);
    mPrevCommandQueue.swap(mCommandQueue);

    auto deviceLock = vkDevice().lock();
    mCommandQueue.reset(new CommandQueue{
        .context =
            VKContext{
                .device = deviceLock.device(),
                .queue = deviceLock.queue(),
                .ktxDeviceInfo = deviceLock.ktxDeviceInfo(),
            },
    });
}

bool VKRenderSession::beginTimeQuery(size_t index)
{
    if (!mTimestampQueries)
        mTimestampQueries =
            mCommandQueue->context.commandRecorder->beginTimestampRecording();
    const auto begin = mTimestampQueries->writeTimestamp(
        KDGpu::PipelineStageFlagBit::TopOfPipeBit);
    return begin != KDGpu::InvalidTimestampIndex && begin == index * 2;
}

void VKRenderSession::endTimeQuery(size_t index)
{
    const auto end = mTimestampQueries->writeTimestamp(
        KDGpu::PipelineStageFlagBit::BottomOfPipeBit);
    Q_ASSERT(end == index * 2 + 1);
}

void VKRenderSession::render()
{
    auto deviceLock = vkDevice().lock();
    if (prepareCommandQueue()) {
        createCommandQueue();
        buildCommandQueue<VKRenderSession>(*mCommandQueue);
    }
    Q_ASSERT(mCommandQueue);
    auto &context = mCommandQueue->context;

    if (mPrevCommandQueue) {
        reuseUnmodifiedItems(*mCommandQueue, *mPrevCommandQueue);
        mPrevCommandQueue.reset();
    }

    ++context.frameIndex;
    context.commandRecorder = context.device.createCommandRecorder();

    executeCommands(mCommandQueue->commands);

    beginDownloadModifiedResources(*mCommandQueue);

    context.commandBuffers.push_back(context.commandRecorder->finish());
    context.commandRecorder.reset();

    auto submitOptions = KDGpu::SubmitOptions{
        .commandBuffers =
            std::vector<KDGpu::RequiredHandle<KDGpu::CommandBuffer_t>>(
                context.commandBuffers.begin(), context.commandBuffers.end()),
    };
    context.queue.submit(submitOptions);
    context.queue.waitUntilIdle();

    if (mTimestampQueries) {
        const auto count = mTimestampQueries->queryResults().size() / 2;
        for (auto i = 0u; i < count; ++i)
            setTimeQueryResult(i,
                mTimestampQueries->nsInterval(i * 2, i * 2 + 1) * 1e-9);
        mTimestampQueries.reset();
    }
    context.commandBuffers.clear();
    context.bindGroups.clear();
    context.stagingBuffers.clear();
    context.stagingAccelerationStructures.clear();
}

void VKRenderSession::finish()
{
    if (!mCommandQueue)
        return;
    auto deviceLock = vkDevice().lock();
    finishCommandQueue(*mCommandQueue);

    RenderSessionBase::finish();
}

void VKRenderSession::release()
{
    auto deviceLock = vkDevice().lock();
    mTimestampQueries.reset();
    mCommandQueue.reset();
    mPrevCommandQueue.reset();

    RenderSessionBase::release();
}

quint64 VKRenderSession::getBufferHandle(ItemId itemId)
{
    auto deviceLock = vkDevice().lock();
    if (!mCommandQueue)
        createCommandQueue();

    const auto isUsedByAccelerationStructure = [&](const Buffer &buffer) {
        auto isUsed = false;
        for (auto block : buffer.items)
            sessionModelCopy().forEachItem<Geometry>([&](const Geometry &g) {
                isUsed |= (g.vertexBufferBlockId == block->id
                    || g.indexBufferBlockId == block->id
                    || g.transformBufferBlockId == block->id);
            });
        return isUsed;
    };

    const auto addBufferOnce = [&](ItemId bufferId) -> VKBuffer * {
        if (const auto buffer = sessionModelCopy().findItem<Buffer>(bufferId)) {
            // ensure that potential current buffer is really getting reused
            if (const auto it = mCommandQueue->buffers.find(buffer->id);
                it != mCommandQueue->buffers.end()
                && it->second != VKBuffer(*buffer, *this))
                mCommandQueue->buffers.erase(it);

            if (auto vkBuffer =
                    addOnce(mCommandQueue->buffers, buffer, *this)) {

                // ensure it is not recreated by usage update
                if (isUsedByAccelerationStructure(*buffer))
                    vkBuffer->addUsage(KDGpu::BufferUsageFlagBits::
                            AccelerationStructureBuildInputReadOnlyBit);

                return vkBuffer;
            }
        }
        return nullptr;
    };

    if (auto buffer = addBufferOnce(itemId)) {
        addUsedItems(buffer->usedItems());
        return buffer->getDeviceAddress(mCommandQueue->context);
    }
    return 0;
}
