#pragma once
#if defined(VULKAN_ENABLED)

#  include "VKShader.h"

class VKProgram
{
public:
    using StageReflection = std::map<KDGpu::ShaderStageFlagBits, Reflection>;

    VKProgram(const Program &program, const Session &session);
    bool operator==(const VKProgram &rhs) const;

    bool link(VKContext &context);
    std::vector<KDGpu::ShaderStage> getShaderStages();
    ItemId itemId() const { return mItemId; }
    const Session &session() const { return mSession; }
    const QSet<ItemId> &usedItems() const { return mUsedItems; }
    const StageReflection &reflection() const { return mReflection; }
    std::array<uint32_t, 3> localSize() const { return mLocalSize; }
    const std::vector<VKShader> &shaders() const { return mShaders; }
    const VKShader *getShader(ItemId itemId) const;
    VKPrintf &printf() { return mPrintf; }

private:
    ItemId mItemId{};
    Session mSession{};
    QSet<ItemId> mUsedItems;
    MessageList mLinkMessages;
    std::vector<VKShader> mShaders;
    std::array<uint32_t, 3> mLocalSize{};
    std::vector<VKShader> mIncludableShaders;
    StageReflection mReflection;
    VKPrintf mPrintf;
    bool mCompileShadersSeparately{};
    bool mFailed{};
};

#endif // defined(VULKAN_ENABLED)