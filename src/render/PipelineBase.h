#pragma once

#include "Reflection.h"
#include "RenderSessionBase.h"
#include "scripting/ScriptEngine.h"
#include <set>
#include <span>

struct ShaderRecordElement
{
    uint32_t offset{};
    Field::DataType dataType{};

    bool operator==(const ShaderRecordElement &) const = default;
};

struct ShaderRecordLayout
{
    uint32_t size{};
    std::vector<ShaderRecordElement> elements;

    bool operator==(const ShaderRecordLayout &) const = default;
};

ShaderRecordLayout getShaderRecordLayout(
    const SpvReflectBlockVariable &block);
std::vector<std::byte> packShaderRecordData(
    const ShaderRecordLayout &layout, const ScriptValueList &values);

class PipelineBase
{
public:
    void setBindings(Bindings &&bindings);
    void markBufferWrites();
    std::array<uint32_t, 3> evaluateDispatch(const Call &call,
        ScriptEngine &engine, std::array<uint32_t, 3> localSize = {}) const;
    const QSet<ItemId> &usedItems() const { return mUsedItems; }

protected:
    explicit PipelineBase(ItemId itemId);

    std::pair<uint32_t, uint32_t> getBufferBindingOffsetSize(
        const BufferBinding &binding, ScriptEngine &scriptEngine) const;
    bool applyBufferMemberBindings(std::span<std::byte> bufferData,
        const SpvReflectBlockVariable &block, uint32_t arrayElement,
        const Reflection &reflection, ScriptEngine &scriptEngine);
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
    const std::function<void(SpvReflectDescriptorBinding, uint32_t, bool *)> &f,
    bool *variableLengthArrayDonePtr = nullptr);
