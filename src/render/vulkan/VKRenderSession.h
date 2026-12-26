#pragma once
#if defined(VULKAN_ENABLED)

#  include "render/RenderSessionBase.h"
#  include "VKContext.h"

class VKDevice;

class VKRenderSession final : public RenderSessionBase
{
public:
    struct CommandQueue;

    explicit VKRenderSession(RendererPtr renderer);
    ~VKRenderSession();

    void render() override;
    void finish() override;
    void release() override;
    quint64 getBufferHandle(ItemId itemId) override;
    KDGpu::Device &device();
    bool beginTimeQuery(size_t index);
    void endTimeQuery(size_t index);

private:
    VKDevice &vkDevice();
    void createCommandQueue();

    std::unique_ptr<CommandQueue> mCommandQueue;
    std::unique_ptr<CommandQueue> mPrevCommandQueue;
    std::optional<KDGpu::TimestampQueryRecorder> mTimestampQueries;
};

#endif // defined(VULKAN_ENABLED)
