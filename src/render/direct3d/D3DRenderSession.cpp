#include "D3DRenderSession.h"
#include "D3DBuffer.h"
#include "D3DCall.h"
#include "D3DDevice.h"
#include "D3DProgram.h"
#include "D3DStream.h"
#include "D3DTarget.h"
#include "D3DTexture.h"
#include "D3DAccelerationStructure.h"
#include "D3DGeometrySet.h"
#include "render/RenderSessionBase_CommandQueue.h"
#include <functional>
#include <type_traits>

namespace {
    // Allocate timestamp pairs in pages as calls execute. Previously recorded
    // commands can keep referencing their pages as the recording grows.
    static constexpr size_t timeQueriesPerPage = 256;
} // namespace

struct D3DRenderSession::CommandQueue
{
    using Call = D3DCall;
    using Texture = D3DTexture;
    D3DContext context;
    std::map<ItemId, D3DTexture> textures;
    std::map<ItemId, D3DBuffer> buffers;
    std::map<ItemId, D3DProgram> programs;
    std::map<ItemId, D3DTarget> targets;
    std::map<ItemId, D3DStream> vertexStreams;
    std::map<ItemId, D3DGeometrySet> geometrySets;
    std::map<ItemId, D3DAccelerationStructure> accelerationStructures;
    std::map<SoundBufferKey, D3DBuffer> soundBuffers;
    std::map<AudioTextureKey, D3DTexture> audioTextures;
    Commands commands;
    std::vector<D3DProgram> failedPrograms;

    void addTextureSwap(D3DTexture *, D3DTexture *) { }
    void prepareTextureSwaps() { }
};

D3DRenderSession::D3DRenderSession(RendererPtr renderer)
    : RenderSessionBase(std::move(renderer))
{
}

D3DRenderSession::~D3DRenderSession()
{
    releaseResources();
}

D3DDevice &D3DRenderSession::d3dDevice()
{
    return RenderSessionBase::renderer().device<D3DDevice>();
}

void D3DRenderSession::createCommandQueue()
{
    Q_ASSERT(!mPrevCommandQueue);
    mPrevCommandQueue.swap(mCommandQueue);
    auto &device = d3dDevice();

    mCommandQueue.reset(new CommandQueue{
        .context =
            D3DContext{
                .device = device.device(),
                .queue = device.queue(),
                .renderTargetHelper = device.renderTargetHelper(),
                .descriptorSize =
                    device.device().GetDescriptorHandleIncrementSize(
                        D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV),
            },
    });

    auto &context = mCommandQueue->context;
    AssertIfFailed(context.device.CreateCommandAllocator(
        D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&mCommandAllocator)));

    AssertIfFailed(context.device.CreateCommandList(0,
        D3D12_COMMAND_LIST_TYPE_DIRECT, mCommandAllocator.Get(), nullptr,
        IID_PPV_ARGS(&context.graphicsCommandList)));
    AssertIfFailed(context.graphicsCommandList->Close());
}

bool D3DRenderSession::beginTimeQuery(size_t index)
{
    auto &context = mCommandQueue->context;
    const auto page = index / timeQueriesPerPage;
    if (page == mTimeQueryPages.size()) {
        if (!mTimestampFrequency
            && (FAILED(context.queue.GetTimestampFrequency(&mTimestampFrequency))
                || !mTimestampFrequency))
            return false;

        auto queries = TimeQueryPage{};
        const auto desc = D3D12_QUERY_HEAP_DESC{
            .Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP,
            .Count = timeQueriesPerPage * 2,
        };
        if (FAILED(context.device.CreateQueryHeap(&desc,
                IID_PPV_ARGS(&queries.heap))))
            return false;
        const auto properties = CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_READBACK);
        const auto buffer = CD3DX12_RESOURCE_DESC::Buffer(
            sizeof(uint64_t) * desc.Count);
        if (FAILED(context.device.CreateCommittedResource(&properties,
                D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr, IID_PPV_ARGS(&queries.readback))))
            return false;
        mTimeQueryPages.push_back(std::move(queries));
    }

    context.graphicsCommandList->EndQuery(mTimeQueryPages[page].heap.Get(),
        D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(index % timeQueriesPerPage * 2));
    return true;
}

void D3DRenderSession::endTimeQuery(size_t index)
{
    const auto &page = mTimeQueryPages[index / timeQueriesPerPage];
    mCommandQueue->context.graphicsCommandList->EndQuery(page.heap.Get(),
        D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(index % timeQueriesPerPage * 2 + 1));
}

void D3DRenderSession::render()
{
    if (itemsChanged() || evaluationType() == EvaluationType::Reset) {
        createCommandQueue();
        buildCommandQueue<D3DRenderSession>(*mCommandQueue);
    }
    Q_ASSERT(mCommandQueue);
    auto &context = mCommandQueue->context;

    if (mPrevCommandQueue) {
        reuseUnmodifiedItems(*mCommandQueue, *mPrevCommandQueue);
        mPrevCommandQueue.reset();
    }

    // The allocator retains the memory used to record command lists until it
    // is reset. render() waits for the previous frame's fence below, so it is
    // safe to reclaim that memory before recording the next frame.
    if (context.frameIndex)
        AssertIfFailed(mCommandAllocator->Reset());
    AssertIfFailed(
        context.graphicsCommandList->Reset(mCommandAllocator.Get(), nullptr));
    ++context.frameIndex;

    executeCommands(mCommandQueue->commands);

    beginDownloadModifiedResources(*mCommandQueue);

    for (auto &[itemId, texture] : mCommandQueue->textures)
        texture.prepareExternalRead(context);

    const auto queryCount = timeQueryCount();
    for (auto first = size_t{}; first < queryCount; first += timeQueriesPerPage) {
        const auto &page = mTimeQueryPages[first / timeQueriesPerPage];
        const auto count = std::min(queryCount - first, timeQueriesPerPage);
        context.graphicsCommandList->ResolveQueryData(page.heap.Get(),
            D3D12_QUERY_TYPE_TIMESTAMP, 0, static_cast<UINT>(count * 2),
            page.readback.Get(), 0);
    }

    AssertIfFailed(context.graphicsCommandList->Close());
    auto commandLists =
        std::array<ID3D12CommandList *, 1>{ context.graphicsCommandList.Get() };
    context.queue.ExecuteCommandLists(static_cast<UINT>(commandLists.size()),
        commandLists.data());

    if (!mFence) {
        AssertIfFailed(d3dDevice().device().CreateFence(0,
            D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&mFence)));
        mFenceEvent = CreateEvent(nullptr, FALSE, FALSE, nullptr);
        AssertIfFailed(mFenceEvent ? S_OK : HRESULT_FROM_WIN32(GetLastError()));
    }

    mFenceValue++;
    AssertIfFailed(context.queue.Signal(mFence.Get(), mFenceValue));
    if (mFence->GetCompletedValue() < mFenceValue) {
        AssertIfFailed(
            mFence->SetEventOnCompletion(mFenceValue, mFenceEvent));
        WaitForSingleObject(mFenceEvent, INFINITE);
    }

    context.stagingBuffers.clear();
    for (auto first = size_t{}; first < queryCount; first += timeQueriesPerPage) {
        const auto &page = mTimeQueryPages[first / timeQueriesPerPage];
        const auto count = std::min(queryCount - first, timeQueriesPerPage);
        void *data = nullptr;
        const auto range = D3D12_RANGE{ 0, count * 2 * sizeof(uint64_t) };
        if (FAILED(page.readback->Map(0, &range, &data)))
            continue;
        const auto timestamps = static_cast<const uint64_t *>(data);
        for (auto i = size_t{}; i < count; ++i) {
            const auto ticks = timestamps[i * 2 + 1] - timestamps[i * 2];
            setTimeQueryResult(first + i, static_cast<double>(ticks) / mTimestampFrequency);
        }
        const auto noWrites = D3D12_RANGE{};
        page.readback->Unmap(0, &noWrites);
    }
}

void D3DRenderSession::finish()
{
    if (mCommandQueue)
        finishCommandQueue(*mCommandQueue);

    RenderSessionBase::finish();
}

void D3DRenderSession::release()
{
    mTimeQueryPages.clear();
    mTimestampFrequency = 0;
    mCommandAllocator.Reset();
    mFence.Reset();
    if (mFenceEvent) {
        CloseHandle(mFenceEvent);
        mFenceEvent = nullptr;
    }
    mCommandQueue.reset();
    mPrevCommandQueue.reset();

    RenderSessionBase::release();
}

quint64 D3DRenderSession::getBufferHandle(ItemId itemId)
{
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

    const auto addBufferOnce = [&](ItemId bufferId) -> D3DBuffer * {
        if (const auto buffer = sessionModelCopy().findItem<Buffer>(bufferId)) {
            // ensure that potential current buffer is really getting reused
            if (const auto it = mCommandQueue->buffers.find(buffer->id);
                it != mCommandQueue->buffers.end()
                && it->second != D3DBuffer(*buffer, *this))
                mCommandQueue->buffers.erase(it);

            return addOnce(mCommandQueue->buffers, buffer, *this);
        }
        return nullptr;
    };

    if (auto buffer = addBufferOnce(itemId)) {
        addUsedItems(buffer->usedItems());
        return buffer->getDeviceAddress();
    }
    return 0;
}
