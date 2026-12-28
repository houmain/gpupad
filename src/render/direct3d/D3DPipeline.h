#pragma once
#if defined(D3D_ENABLED)

#  include "../PipelineBase.h"
#  include "D3DFrameResources.h"
#  include "D3DShader.h"
#  include "D3DStream.h"
#  include <map>
#  include <set>

class D3DTarget;
class D3DProgram;
class D3DBuffer;
class D3DTexture;

class D3DPipeline : public PipelineBase
{
public:
    D3DPipeline(ItemId itemId, D3DProgram *program,
        const ShaderTable *shaderTable = nullptr);
    ~D3DPipeline();

    bool createGraphics(D3DContext &context, Call::PrimitiveType primitiveType,
        D3DTarget *target, D3DStream *vertexStream);
    bool createMesh(D3DContext &context, Call::PrimitiveType primitiveType,
        D3DTarget *target);
    bool createCompute(D3DContext &context);
    bool createRayTracing(D3DContext &context);
    bool bindGraphics(D3DContext &context, ScriptEngine &scriptEngine);
    bool bindCompute(D3DContext &context, ScriptEngine &scriptEngine);
    bool bindRayTracing(D3DContext &context, ScriptEngine &scriptEngine);
    void dispatchRays(D3DContext &context, UINT width, UINT height, UINT depth);
    D3D12_DISPATCH_RAYS_DESC getDispatchRaysDesc(UINT width, UINT height,
        UINT depth) const;
    void bindVertexBuffers(D3DContext &context);

private:
    struct DescriptorTableDesc
    {
        D3D12_SHADER_VISIBILITY visibility;
        std::vector<CD3DX12_DESCRIPTOR_RANGE> ranges;
    };

    struct DescriptorHeapEntry
    {
        D3D12_SHADER_VISIBILITY visibility;
        D3D12_DESCRIPTOR_RANGE_TYPE rangeType;
        UINT space;
        UINT bindPoint;
        UINT offset;
        UINT count;
    };

    struct LocalBinding
    {
        const Binding *binding{};
        UINT shaderRegister{};
        UINT registerSpace{};
        ShaderRecordLayout layout;

        UINT count() const
        {
            return (layout.size + sizeof(uint32_t) - 1) / sizeof(uint32_t);
        }
        bool hasSameLayout(const LocalBinding &rhs) const
        {
            return std::tie(shaderRegister, registerSpace, layout)
                == std::tie(rhs.shaderRegister, rhs.registerSpace, rhs.layout);
        }
    };

    struct RayTracingRecord
    {
        const Record *item{};
        std::wstring exportName;
        std::vector<LocalBinding> localBindings;
        UINT64 offset{};
    };

    static bool hasSameLocalBindingLayout(
        const std::vector<LocalBinding> &left,
        const std::vector<LocalBinding> &right);

    bool setupGraphicsPipelineState(D3DContext &context,
        Call::PrimitiveType primitiveType, D3DTarget *target,
        D3D12_GRAPHICS_PIPELINE_STATE_DESC *state);
    D3D12_SHADER_INPUT_BIND_DESC getD3DBindingDesc(
        const SpvReflectDescriptorBinding &binding);
    static D3D12_DESCRIPTOR_RANGE_TYPE getRangeType(
        D3D_SHADER_INPUT_TYPE inputType);
    bool createInputLayout(std::vector<D3D12_INPUT_ELEMENT_DESC> *inputLayout);
    bool createRootSignature(D3DContext &context);
    bool createRootSignatureRayTracing(D3DContext &context);
    bool prepareLocalBindings(RayTracingRecord &record,
        std::initializer_list<const D3DShader *> shaders);
    bool createLocalRootSignatures(D3DContext &context,
        CD3DX12_STATE_OBJECT_DESC &stateObject);
    bool updateShaderTable(D3DContext &context, ScriptEngine &scriptEngine);
    bool createRootSignatureFromTables(D3DContext &context,
        std::vector<DescriptorTableDesc> descriptorTableDescs);
    void bindDescriptorTables(D3DContext &context, bool graphics);
    bool setDescriptors(D3DContext &context, ScriptEngine &scriptEngine);

    D3DProgram &mProgram;
    const ShaderTable *mShaderTable{ };
    D3DStream *mVertexStream{ };
    std::vector<const D3DStream::D3DAttribute *> mVertexAttributes;
    bool mCreated{ };
    ComPtr<ID3D12PipelineState> mPipelineState;
    ComPtr<ID3D12StateObject> mRayTracingStateObject;
    std::vector<std::byte> mShaderBindingTable;
    D3D12_GPU_VIRTUAL_ADDRESS_RANGE mRayGenerationShaderRecord{ };
    D3D12_GPU_VIRTUAL_ADDRESS_RANGE_AND_STRIDE mMissShaderTable{ };
    D3D12_GPU_VIRTUAL_ADDRESS_RANGE_AND_STRIDE mHitGroupTable{ };
    ComPtr<ID3D12RootSignature> mRootSignature;
    struct SamplerSlot
    {
        QString name;
        bool combined;
    };
    std::vector<SamplerSlot> mSamplerSlots;
    std::vector<UINT> mSamplerTableEntries;
    std::vector<DescriptorHeapEntry> mDescriptorHeapEntries;
    std::vector<UINT> mDescriptorTableEntries;
    D3DFrameResources::Descriptors mViews;
    D3DFrameResources::Descriptors mSamplers;
    RayTracingRecord mRayGenerationRecordData;
    std::vector<RayTracingRecord> mMissRecordData;
    std::vector<RayTracingRecord> mHitRecordData;
    std::set<std::pair<UINT, UINT>> mLocalConstantRegisters;
    std::vector<ComPtr<ID3D12RootSignature>> mLocalRootSignatures;
};

#endif // D3D_ENABLED
