#pragma once

#include "../PipelineBase.h"
#include "VKShader.h"
#include <map>
#include <optional>

class VKTarget;
class VKProgram;
class VKStream;
class VKTexture;

class VKPipeline : public PipelineBase
{
public:
    VKPipeline(ItemId itemId, VKProgram *program,
        const ShaderTable *shaderTable = nullptr);
    ~VKPipeline();

    bool createGraphics(VKContext &context,
        KDGpu::PrimitiveOptions &primitiveOptions, VKTarget *target,
        VKStream *vertexStream);
    bool createCompute(VKContext &context);
    bool createRayTracing(VKContext &context);
    bool updateBindings(VKContext &context, ScriptEngine &scriptEngine);
    std::optional<KDGpu::RenderPassCommandRecorder> beginRenderPass(
        VKContext &context, bool flipViewport);
    KDGpu::ComputePassCommandRecorder beginComputePass(VKContext &context);
    KDGpu::RayTracingPassCommandRecorder beginRayTracingPass(
        VKContext &context);
    bool updatePushConstants(KDGpu::RenderPassCommandRecorder &renderPass,
        ScriptEngine &scriptEngine);
    bool updatePushConstants(KDGpu::ComputePassCommandRecorder &computePass,
        ScriptEngine &scriptEngine);
    bool updatePushConstants(
        KDGpu::RayTracingPassCommandRecorder &rayTracingPass,
        ScriptEngine &scriptEngine);

    const KDGpu::RayTracingShaderBindingTable &rayTracingShaderBindingTable()
        const
    {
        return mShaderBindingTables[shaderBindingTableIndex()];
    }

private:
    struct BindGroup
    {
        std::vector<KDGpu::ResourceBindingLayout> bindings;
        std::vector<KDGpu::BindGroupEntry> resources;
        KDGpu::Handle<KDGpu::BindGroup_t> bindGroup;
        uint32_t maxVariableArrayLength{ 0 };
    };

    struct DynamicUniformBuffer
    {
        uint32_t set;
        uint32_t binding;
        uint32_t arrayElement;
        uint64_t size;
        std::vector<KDGpu::Buffer> buffers;
    };

    const KDGpu::Sampler &getSampler(VKContext &context,
        const Sampler &sampler, const VKTexture *texture = nullptr);
    BindGroup &getBindGroup(uint32_t set);
    bool createOrUpdateBindGroup(uint32_t set, uint32_t binding,
        const KDGpu::ResourceBindingLayout &layout);
    void setBindGroupResource(uint32_t set, bool isVariableLengthArray,
        KDGpu::BindGroupEntry &&resource);
    DynamicUniformBuffer &getDynamicUniformBuffer(uint32_t set,
        uint32_t binding, uint32_t arrayElement);
    MessageType updateBindings(VKContext &context,
        const Reflection &reflection, const SpvReflectDescriptorBinding &desc,
        uint32_t arrayElement,
        bool isVariableLengthArray, ScriptEngine &scriptEngine);
    bool createLayout(VKContext &context);
    bool hasPushConstants() const;
    bool updatePushConstants(ScriptEngine &scriptEngine);

    struct ShaderRecord
    {
        Record::RecordType type;
        uint32_t entry;
        std::vector<std::pair<const Binding *, ShaderRecordLayout>> bindings;
    };
    bool addShaderRecord(const Record &record, std::initializer_list<const VKShader *> shaders);
    size_t shaderBindingTableIndex() const;
    void updateShaderBindingTable(VKContext &context, ScriptEngine &scriptEngine);

    VKProgram &mProgram;
    const ShaderTable *mShaderTable{ };
    VKTarget *mTarget{};
    VKStream *mVertexStream{};
    bool mCreated{};
    KDGpu::GraphicsPipeline mGraphicsPipeline;
    KDGpu::ComputePipeline mComputePipeline;
    KDGpu::RayTracingPipeline mRayTracingPipeline;
    KDGpu::PipelineLayout mPipelineLayout;
    std::vector<BindGroup> mBindGroups;
    std::vector<KDGpu::BindGroupLayout> mBindGroupLayouts;
    std::map<std::pair<ItemId, bool>, KDGpu::Sampler> mSamplers;
    std::vector<std::unique_ptr<DynamicUniformBuffer>> mDynamicUniformBuffers;
    uint64_t mFrameIndex{};
    size_t mInvocationIndex{};
    std::vector<std::byte> mPushConstantData;
    KDGpu::PushConstantRange mPushConstantRange{};
    std::vector<ShaderRecord> mRecords;
    KDGpu::RayTracingShaderBindingTableOptions mTableOptions;
    std::vector<KDGpu::RayTracingShaderBindingTable> mShaderBindingTables;
};
