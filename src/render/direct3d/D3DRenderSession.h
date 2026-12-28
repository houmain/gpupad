#pragma once

#include "render/RenderSessionBase.h"
#include "D3DContext.h"
#if defined(D3D_ENABLED)

struct D3DContext;
class D3DDevice;
struct ID3D12CommandAllocator;
struct ID3D12Fence;

class D3DRenderSession final : public RenderSessionBase
{
public:
    struct CommandQueue;

    explicit D3DRenderSession(RendererPtr renderer);
    ~D3DRenderSession();

    void render() override;
    void finish() override;
    void release() override;
    quint64 getBufferHandle(ItemId itemId) override;
    bool beginTimeQuery(size_t index);
    void endTimeQuery(size_t index);

private:
    D3DDevice &d3dDevice();
    void createCommandQueue();

    std::unique_ptr<D3DFrameResources> mFrameResources;
    std::unique_ptr<CommandQueue> mCommandQueue;
    std::unique_ptr<CommandQueue> mPrevCommandQueue;
    ComPtr<ID3D12CommandAllocator> mCommandAllocator;
    ComPtr<ID3D12Fence> mFence;
    HANDLE mFenceEvent{};
    uint64_t mFenceValue{};

    struct TimeQueryPage
    {
        ComPtr<ID3D12QueryHeap> heap;
        ComPtr<ID3D12Resource> readback;
    };
    std::vector<TimeQueryPage> mTimeQueryPages;
    uint64_t mTimestampFrequency{};
};

#endif // D3D_ENABLED
