#pragma once

#include "Reflection.h"
#include "RenderSessionBase.h"
#include "scripting/ScriptEngine.h"
#include <optional>
#include <set>
#include <span>

std::vector<std::byte> packShaderRecordData(
    const ShaderRecordLayout &layout, const ScriptValueList &values);

struct DrawParameters
{
    uint32_t first;
    uint32_t count;
    uint32_t instanceCount;
    int32_t baseVertex;
    uint32_t baseInstance;
    uint32_t drawCount;
};

std::optional<DrawParameters> evaluateDrawParameters(const Call &call,
    const CallKind &kind, int maxElementCount, ScriptEngine &engine,
    MessageList &messages);

class PipelineBase
{
public:
    void setBindings(Bindings &&bindings);
    const Bindings *bindings() const { return &mBindings; }
    void markBufferWrites();
    std::array<uint32_t, 3> evaluateDispatch(const Call &call,
        ScriptEngine &engine, std::array<uint32_t, 3> localSize = {}) const;
    const QSet<ItemId> &usedItems() const { return mUsedItems; }

protected:
    explicit PipelineBase(ItemId itemId);

    bool applyBufferMemberBindings(std::span<std::byte> bufferData,
        const SpvReflectBlockVariable &block, uint32_t arrayElement,
        const Reflection &reflection, ScriptEngine &scriptEngine,
        int set = -1, int slot = -1);
    uint32_t runtimeArraySize(const SpvReflectDescriptorBinding &desc);
    void useBinding(ItemId id);
    void useSampler(ItemId bindingId, const Sampler &sampler);
    void addWritableBuffer(BufferBase *buffer);

    ItemId mItemId{ };
    Bindings mBindings;
    std::set<BufferBase *> mWritableBuffers;
    MessageList mMessages;
    QSet<ItemId> mUsedItems;
};

void forEachArrayElementRec(SpvReflectDescriptorBinding desc, uint32_t arrayDim,
    uint32_t &arrayElement,
    const std::function<void(SpvReflectDescriptorBinding, uint32_t)> &f);
