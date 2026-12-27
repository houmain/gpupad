
#include "D3DPipeline.h"
#include "D3DBuffer.h"
#include "D3DProgram.h"
#include "D3DStream.h"
#include "D3DTarget.h"
#include "D3DTexture.h"
#include "D3DAccelerationStructure.h"
#include <QScopeGuard>

namespace {
    D3D_SHADER_INPUT_TYPE getD3DShaderInputType(
        const SpvReflectDescriptorBinding &binding)
    {
        const auto typeName = QString::fromUtf8(binding.type_description
                ? binding.type_description->type_name
                : "");
        switch (binding.descriptor_type) {
        case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER: return D3D_SIT_SAMPLER;
        case SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
        case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
        case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
            return D3D_SIT_TEXTURE;
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE:
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
            return D3D_SIT_UAV_RWTYPED;
        case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC:
            return D3D_SIT_CBUFFER;
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER:
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC:
            switch (binding.user_type) {
            case SPV_REFLECT_USER_TYPE_BYTE_ADDRESS_BUFFER:
                return D3D_SIT_BYTEADDRESS;
            case SPV_REFLECT_USER_TYPE_RW_BYTE_ADDRESS_BUFFER:
                return D3D_SIT_UAV_RWBYTEADDRESS;
            case SPV_REFLECT_USER_TYPE_APPEND_STRUCTURED_BUFFER:
                return D3D_SIT_UAV_APPEND_STRUCTURED;
            case SPV_REFLECT_USER_TYPE_CONSUME_STRUCTURED_BUFFER:
                return D3D_SIT_UAV_CONSUME_STRUCTURED;
            case SPV_REFLECT_USER_TYPE_RW_STRUCTURED_BUFFER:
                return D3D_SIT_UAV_RWSTRUCTURED;
            case SPV_REFLECT_USER_TYPE_STRUCTURED_BUFFER:
                return D3D_SIT_STRUCTURED;
            default: break;
            }
            if (typeName.contains("ByteAddressBuffer"))
                return (binding.decoration_flags
                            & SPV_REFLECT_DECORATION_NON_WRITABLE
                        ? D3D_SIT_BYTEADDRESS
                        : D3D_SIT_UAV_RWBYTEADDRESS);
            // descriptor arrays can omit the SPIR-V user type
            if (typeName.startsWith("type.StructuredBuffer."))
                return D3D_SIT_STRUCTURED;
            return (binding.decoration_flags
                        & SPV_REFLECT_DECORATION_NON_WRITABLE
                    ? D3D_SIT_STRUCTURED
                    : D3D_SIT_UAV_RWSTRUCTURED);
        case SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR:
            return D3D_SIT_RTACCELERATIONSTRUCTURE;
        default: return D3D_SIT_TEXTURE;
        }
    }

    UINT getStructuredBufferStride(const SpvReflectDescriptorBinding &binding)
    {
        if (binding.block.padded_size)
            return binding.block.padded_size;
        if (!binding.block.member_count)
            return 0;

        const auto &member = binding.block.members[0];
        if (member.array.stride)
            return member.array.stride;
        if (member.padded_size)
            return member.padded_size;
        if (member.size)
            return member.size;

        auto componentCount =
            std::max(member.numeric.vector.component_count, 1u);
        if (member.numeric.matrix.column_count)
            componentCount *= member.numeric.matrix.column_count;
        return member.numeric.scalar.width / 8 * componentCount;
    }

    D3D12_SAMPLER_DESC getSamplerDesc(const Sampler &sampler)
    {
        const auto reduction = sampler.comparisonFunc
            ? D3D12_FILTER_REDUCTION_TYPE_COMPARISON
            : D3D12_FILTER_REDUCTION_TYPE_STANDARD;
        const auto filter = [](Sampler::Filter mode) {
            return mode == Sampler::Filter::Linear
                ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        };
        const auto mip = sampler.mipFilter == Sampler::MipFilter::Linear
            ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
        const auto &color = sampler.borderColor;
        return D3D12_SAMPLER_DESC{
            .Filter = sampler.anisotropy != 1
                ? D3D12_ENCODE_ANISOTROPIC_FILTER(reduction)
                : D3D12_ENCODE_BASIC_FILTER(filter(sampler.minFilter),
                    filter(sampler.magFilter), mip, reduction),
            .AddressU = toD3D(sampler.wrapModeX),
            .AddressV = toD3D(sampler.wrapModeY),
            .AddressW = toD3D(sampler.wrapModeZ),
            .MipLODBias = static_cast<float>(sampler.lodBias),
            .MaxAnisotropy = static_cast<UINT>(sampler.maxAnisotropy(16)),
            .ComparisonFunc = toD3D(sampler.comparisonFunc),
            .BorderColor = { color.redF(), color.greenF(), color.blueF(),
                color.alphaF() },
            .MinLOD = sampler.minLodClamp(),
            .MaxLOD = sampler.maxLodClamp(),
        };
    }

    QString elementName(const QString &name, UINT count, UINT index)
    {
        return count == 1 ? name : QStringLiteral("%1[%2]").arg(name).arg(index);
    }

    D3D12_SHADER_VISIBILITY stageToVisibility(Shader::ShaderType stage)
    {
        using ST = Shader::ShaderType;
        switch (stage) {
        case ST::Vertex:         return D3D12_SHADER_VISIBILITY_VERTEX;
        case ST::Fragment:       return D3D12_SHADER_VISIBILITY_PIXEL;
        case ST::TessControl:    return D3D12_SHADER_VISIBILITY_HULL;
        case ST::TessEvaluation: return D3D12_SHADER_VISIBILITY_DOMAIN;
        case ST::Geometry:       return D3D12_SHADER_VISIBILITY_GEOMETRY;
        case ST::Task:           return D3D12_SHADER_VISIBILITY_AMPLIFICATION;
        case ST::Mesh:           return D3D12_SHADER_VISIBILITY_MESH;
        default:                 break;
        }
        return D3D12_SHADER_VISIBILITY_ALL;
    }

    bool supportsRayQuery(ID3D12Device &device)
    {
        auto options = D3D12_FEATURE_DATA_D3D12_OPTIONS5{ };
        if (FAILED(device.CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,
                &options, sizeof(options)))
            || options.RaytracingTier < D3D12_RAYTRACING_TIER_1_1)
            return false;

        auto shaderModel = D3D12_FEATURE_DATA_SHADER_MODEL{
            .HighestShaderModel = D3D_SHADER_MODEL_6_5,
        };
        return SUCCEEDED(device.CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL,
                   &shaderModel, sizeof(shaderModel)))
            && shaderModel.HighestShaderModel >= D3D_SHADER_MODEL_6_5;
    }

} // namespace

D3D12_SHADER_INPUT_BIND_DESC D3DPipeline::getD3DBindingDesc(
    const SpvReflectDescriptorBinding &binding)
{
    auto desc = D3D12_SHADER_INPUT_BIND_DESC{
        .Name = binding.name,
        .Type = getD3DShaderInputType(binding),
        .BindPoint = binding.binding,
        .BindCount = binding.count,
        .Space = binding.set,
    };
    if (desc.Type == D3D_SIT_STRUCTURED
        || desc.Type == D3D_SIT_UAV_RWSTRUCTURED)
        desc.NumSamples = getStructuredBufferStride(binding);

    if (!desc.BindCount || desc.BindCount == UINT_MAX) {
        desc.BindCount = 0;
        if (desc.Type != D3D_SIT_STRUCTURED || binding.array.dims_count != 1) {
            mMessages.insert(mItemId, MessageType::NotImplemented,
                "Unbounded resource array");
            return desc;
        }

        const auto name = QString::fromUtf8(binding.name);
        const auto prefix = name + '[';
        for (auto it = mBindings.buffers.lower_bound(prefix);
            it != mBindings.buffers.end() && it->first.startsWith(prefix);
            ++it) {
            const auto suffix = it->first.mid(prefix.size());
            if (!suffix.endsWith(']'))
                continue;
            const auto text = suffix.chopped(1);
            auto ok = false;
            const auto index = text.toUInt(&ok);
            if (!ok || QString::number(index) != text)
                continue;
            if (index >= D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_1) {
                mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                    "Descriptor heap capacity");
                desc.BindCount = 0;
                return desc;
            }
            desc.BindCount = std::max(desc.BindCount, index + 1);
        }
        for (auto i = 0u; i < std::max(desc.BindCount, 1u); ++i) {
            const auto elementName = QStringLiteral("%1[%2]").arg(name).arg(i);
            if (!find(mBindings.buffers, elementName)) {
                mMessages.insert(mItemId, MessageType::BufferNotSet,
                    elementName);
                desc.BindCount = 0;
                return desc;
            }
        }
    }
    return desc;
}

D3D12_DESCRIPTOR_RANGE_TYPE D3DPipeline::getRangeType(
    D3D_SHADER_INPUT_TYPE inputType)
{
    switch (inputType) {
    case D3D_SIT_CBUFFER: return D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
    case D3D_SIT_TEXTURE:
    case D3D_SIT_STRUCTURED:
    case D3D_SIT_BYTEADDRESS:
    case D3D_SIT_RTACCELERATIONSTRUCTURE:
        return D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    default: return D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    }
}

D3DPipeline::D3DPipeline(ItemId itemId, D3DProgram *program,
    const ShaderTable *shaderTable)
    : PipelineBase(itemId)
    , mProgram(*program)
    , mShaderTable(shaderTable)
{
}

D3DPipeline::~D3DPipeline() = default;

bool D3DPipeline::setupGraphicsPipelineState(D3DContext &context,
    Call::PrimitiveType primitiveType, D3DTarget *target,
    D3D12_GRAPHICS_PIPELINE_STATE_DESC *state)
{
    *state = D3D12_GRAPHICS_PIPELINE_STATE_DESC{ };
    state->RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    state->BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    state->DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    state->DepthStencilState.DepthEnable = FALSE;

    if (!mProgram.setupPipelineState(*state))
        return false;

    if (target && !target->setupPipelineState(context, *state))
        return false;

    state->PrimitiveTopologyType = toD3DTopologyType(primitiveType);
    return true;
}

bool D3DPipeline::createGraphics(D3DContext &context,
    Call::PrimitiveType primitiveType, D3DTarget *target,
    D3DStream *vertexStream)
{
    if (std::exchange(mCreated, true))
        return (mPipelineState && mRootSignature);

    mVertexStream = vertexStream;

    auto state = D3D12_GRAPHICS_PIPELINE_STATE_DESC{ };
    if (!setupGraphicsPipelineState(context, primitiveType, target, &state))
        return false;

    auto inputLayout = std::vector<D3D12_INPUT_ELEMENT_DESC>{ };
    if (!createInputLayout(&inputLayout))
        return false;
    state.InputLayout = { inputLayout.data(),
        static_cast<UINT>(inputLayout.size()) };

    if (!createRootSignature(context))
        return false;

    createDescriptorHeap(context);

    state.pRootSignature = mRootSignature.Get();

    const auto result = context.device.CreateGraphicsPipelineState(&state,
        IID_PPV_ARGS(&mPipelineState));
    if (FAILED(result)) {
        mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);
        return false;
    }
    return true;
}

bool D3DPipeline::createMesh(D3DContext &context,
    Call::PrimitiveType primitiveType, D3DTarget *target)
{
    if (std::exchange(mCreated, true))
        return (mPipelineState && mRootSignature);

    auto state = D3D12_GRAPHICS_PIPELINE_STATE_DESC{ };
    if (!setupGraphicsPipelineState(context, primitiveType, target, &state))
        return false;

    if (!createRootSignature(context))
        return false;

    createDescriptorHeap(context);

    auto meshState = D3DX12_MESH_SHADER_PIPELINE_STATE_DESC{
        .pRootSignature = mRootSignature.Get(),
        .PS = state.PS,
        .BlendState = state.BlendState,
        .SampleMask = state.SampleMask,
        .RasterizerState = state.RasterizerState,
        .DepthStencilState = state.DepthStencilState,
        .PrimitiveTopologyType = state.PrimitiveTopologyType,
        .NumRenderTargets = state.NumRenderTargets,
        .DSVFormat = state.DSVFormat,
        .SampleDesc = state.SampleDesc,
        .NodeMask = state.NodeMask,
        .CachedPSO = state.CachedPSO,
        .Flags = state.Flags,
    };
    std::copy_n(state.RTVFormats, state.NumRenderTargets, meshState.RTVFormats);

    const auto meshShader = mProgram.getShader(Shader::ShaderType::Mesh);
    if (!meshShader) {
        mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);
        return false;
    }
    meshState.MS = D3D12_SHADER_BYTECODE{
        meshShader->binary()->GetBufferPointer(),
        meshShader->binary()->GetBufferSize(),
    };
    if (const auto taskShader = mProgram.getShader(Shader::ShaderType::Task))
        meshState.AS = D3D12_SHADER_BYTECODE{
            taskShader->binary()->GetBufferPointer(),
            taskShader->binary()->GetBufferSize(),
        };

    auto pipelineStream = CD3DX12_PIPELINE_STATE_STREAM2(meshState);
    const auto streamDesc = D3D12_PIPELINE_STATE_STREAM_DESC{
        .SizeInBytes = sizeof(pipelineStream),
        .pPipelineStateSubobjectStream = &pipelineStream,
    };

    auto device = ComPtr<ID3D12Device2>();
    if (FAILED(context.device.QueryInterface(IID_PPV_ARGS(&device)))
        || FAILED(device->CreatePipelineState(&streamDesc,
            IID_PPV_ARGS(&mPipelineState)))) {
        mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);
        return false;
    }
    return true;
}

bool D3DPipeline::createCompute(D3DContext &context)
{
    if (std::exchange(mCreated, true))
        return (mPipelineState && mRootSignature);

    auto state = D3D12_COMPUTE_PIPELINE_STATE_DESC{ };

    if (!mProgram.setupPipelineState(state))
        return false;

    if (!createRootSignature(context))
        return false;

    createDescriptorHeap(context);

    state.pRootSignature = mRootSignature.Get();

    if (FAILED(context.device.CreateComputePipelineState(&state,
            IID_PPV_ARGS(&mPipelineState)))) {
        mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);
        return false;
    }
    return true;
}

bool D3DPipeline::createInputLayout(
    std::vector<D3D12_INPUT_ELEMENT_DESC> *inputLayout)
{
    const auto vertexShader = mProgram.getShader(Shader::ShaderType::Vertex);
    if (!vertexShader)
        return true;

    auto reflection = vertexShader->d3dReflection();
    auto desc = D3D12_SHADER_DESC{ };
    reflection->GetDesc(&desc);

    auto canRender = true;
    for (auto i = 0u; i < desc.InputParameters; ++i) {
        auto paramDesc = D3D12_SIGNATURE_PARAMETER_DESC{ };
        reflection->GetInputParameterDesc(i, &paramDesc);

        if (paramDesc.SystemValueType != D3D_NAME_UNDEFINED)
            continue;

        auto semanticName = QString(paramDesc.SemanticName);
        const auto attribute = (mVertexStream
                ? mVertexStream->findAttribute(semanticName,
                      paramDesc.SemanticIndex)
                : nullptr);
        if (!attribute || !attribute->buffer) {
            if (paramDesc.SemanticIndex)
                semanticName += QString::number(paramDesc.SemanticIndex);
            mMessages.insert(mItemId, MessageType::AttributeNotSet,
                semanticName);
            canRender = false;
            continue;
        }
        mUsedItems += attribute->usedItems;

        const auto inputSlot = static_cast<UINT>(mVertexAttributes.size());
        mVertexAttributes.push_back(attribute);
        inputLayout->push_back(D3D12_INPUT_ELEMENT_DESC{
            .SemanticName = paramDesc.SemanticName,
            .SemanticIndex = paramDesc.SemanticIndex,
            .Format = toDXGIFormat(attribute->type, attribute->count),
            .InputSlot = inputSlot,
            .AlignedByteOffset = 0,
            .InputSlotClass = (attribute->divisor >= 1
                    ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA
                    : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA),
            .InstanceDataStepRate = static_cast<UINT>(attribute->divisor),
        });
    }
    return canRender;
}

void D3DPipeline::bindVertexBuffers(D3DContext &context)
{
    if (mVertexStream)
        mVertexStream->bind(context, mVertexAttributes);
}

bool D3DPipeline::createRootSignature(D3DContext &context)
{
    auto descriptorTableDescs = std::vector<DescriptorTableDesc>();
    auto descriptorHeapOffset = UINT{ };
    auto usesRayQuery = false;
    for (const auto &shader : mProgram.shaders()) {
        const auto visibility = stageToVisibility(shader.type());
        auto rangesPerType =
            std::vector<std::vector<CD3DX12_DESCRIPTOR_RANGE>>();
        if (!shader.reflection())
            continue;
        for (const auto &binding : shader.reflection().descriptorBindings()) {
            usesRayQuery |= binding.descriptor_type
                == SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
            const auto bindDesc = getD3DBindingDesc(binding);
            if (bindDesc.Type == D3D_SIT_SAMPLER)
                continue;

            if (!bindDesc.BindCount)
                return false;
            if (bindDesc.BindCount
                > D3D12_MAX_SHADER_VISIBLE_DESCRIPTOR_HEAP_SIZE_TIER_1
                    - descriptorHeapOffset) {
                mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                    "Descriptor heap capacity");
                return false;
            }

            const auto rangeType = getRangeType(bindDesc.Type);
            if (rangesPerType.empty()
                || rangesPerType.back().back().RangeType != rangeType)
                rangesPerType.emplace_back();
            rangesPerType.back().emplace_back().Init(rangeType,
                bindDesc.BindCount, bindDesc.BindPoint, bindDesc.Space);

            mDescriptorHeapEntries.push_back({
                .visibility = visibility,
                .rangeType = rangeType,
                .space = bindDesc.Space,
                .bindPoint = bindDesc.BindPoint,
                .offset = descriptorHeapOffset,
                .count = bindDesc.BindCount,
            });
            descriptorHeapOffset += bindDesc.BindCount;
        }

        for (auto &ranges : rangesPerType) {
            auto numDescriptors = UINT{ };
            for (const auto &range : ranges)
                numDescriptors += range.NumDescriptors;
            mDescriptorTableEntries.push_back(numDescriptors);
            descriptorTableDescs.push_back({
                .visibility = visibility,
                .ranges = std::move(ranges),
            });
        }
    }
    if (usesRayQuery && !supportsRayQuery(context.device)) {
        mMessages.insert(mItemId, MessageType::FeatureNotSupported,
            "Ray query");
        return false;
    }
    return createRootSignatureFromTables(context,
        std::move(descriptorTableDescs));
}

bool D3DPipeline::createRootSignatureFromTables(D3DContext &context,
    std::vector<DescriptorTableDesc> descriptorTableDescs)
{
    // Samplers occupy a separate heap and therefore need separate tables.
    auto seen = std::set<std::tuple<D3D12_SHADER_VISIBILITY, UINT, UINT>>();
    for (const auto &shader : mProgram.shaders()) {
        if (!shader.reflection())
            continue;
        const auto visibility = stageToVisibility(shader.type());
        auto table = DescriptorTableDesc{ visibility, {} };
        auto count = UINT{};
        for (const auto &binding : shader.reflection().descriptorBindings()) {
            if (binding.descriptor_type != SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER
                || !seen.emplace(visibility, binding.set, binding.binding).second)
                continue;
            if (!binding.count || binding.count >
                    D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE - mSamplerSlots.size()) {
                mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                    "Sampler heap capacity");
                return false;
            }
            table.ranges.emplace_back().Init(D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER,
                binding.count, binding.binding, binding.set);
            const auto texture =
                shader.combinedTextureName(binding.set, binding.binding);
            const auto name = (texture.isEmpty()
                    ? QString::fromUtf8(binding.name) : texture);
            for (auto i = 0u; i < binding.count; ++i)
                mSamplerSlots.push_back({ elementName(name, binding.count, i),
                    !texture.isEmpty() });
            count += binding.count;
        }
        if (count) {
            descriptorTableDescs.push_back(std::move(table));
            mSamplerTableEntries.push_back(count);
        }
    }

    auto rootParameters = std::vector<CD3DX12_ROOT_PARAMETER>();
    for (auto &desc : descriptorTableDescs)
        rootParameters.emplace_back().InitAsDescriptorTable(
            static_cast<UINT>(desc.ranges.size()), desc.ranges.data(),
            desc.visibility);

    const auto rootSignatureDesc = CD3DX12_ROOT_SIGNATURE_DESC(
        static_cast<UINT>(rootParameters.size()), rootParameters.data(),
        0, nullptr,
        D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);
    auto rootSignatureBlob = ComPtr<ID3DBlob>();
    AssertIfFailed(D3D12SerializeRootSignature(&rootSignatureDesc,
        D3D_ROOT_SIGNATURE_VERSION_1, &rootSignatureBlob, nullptr));

    AssertIfFailed(context.device.CreateRootSignature(0,
        rootSignatureBlob->GetBufferPointer(),
        rootSignatureBlob->GetBufferSize(), IID_PPV_ARGS(&mRootSignature)));
    return true;
}

void D3DPipeline::createDescriptorHeap(D3DContext &context)
{
    const auto create = [&](D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count,
                            ComPtr<ID3D12DescriptorHeap> &heap) {
        if (!count)
            return;
        const auto desc = D3D12_DESCRIPTOR_HEAP_DESC{
            .Type = type,
            .NumDescriptors = count,
            .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
        };
        AssertIfFailed(context.device.CreateDescriptorHeap(&desc,
            IID_PPV_ARGS(&heap)));
    };
    create(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,
        std::accumulate(mDescriptorTableEntries.begin(),
            mDescriptorTableEntries.end(), UINT{}), mDescriptorHeap);
    if (!mSamplerHeap)
        create(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER,
            static_cast<UINT>(mSamplerSlots.size()), mSamplerHeap);
}

void D3DPipeline::bindDescriptorTables(D3DContext &context, bool graphics)
{
    auto &list = *context.graphicsCommandList.Get();
    ID3D12DescriptorHeap *heaps[2];
    auto count = UINT{};
    if (mDescriptorHeap)
        heaps[count++] = mDescriptorHeap.Get();
    if (mSamplerHeap)
        heaps[count++] = mSamplerHeap.Get();
    if (count)
        list.SetDescriptorHeaps(count, heaps);

    auto index = UINT{};
    const auto bind = [&](ID3D12DescriptorHeap *heap,
                          const std::vector<UINT> &tables, UINT stride) {
        if (!heap)
            return;
        auto handle = CD3DX12_GPU_DESCRIPTOR_HANDLE(
            heap->GetGPUDescriptorHandleForHeapStart());
        for (auto size : tables) {
            if (graphics)
                list.SetGraphicsRootDescriptorTable(index++, handle);
            else
                list.SetComputeRootDescriptorTable(index++, handle);
            handle.Offset(size, stride);
        }
    };
    bind(mDescriptorHeap.Get(), mDescriptorTableEntries, context.descriptorSize);
    bind(mSamplerHeap.Get(), mSamplerTableEntries,
        context.device.GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER));
}

UINT D3DPipeline::getDescriptorHeapOffset(D3D12_SHADER_VISIBILITY visibility,
    D3D_SHADER_INPUT_TYPE inputType, UINT space, UINT bindPoint) const
{
    const auto rangeType = getRangeType(inputType);
    const auto it = std::find_if(mDescriptorHeapEntries.begin(),
        mDescriptorHeapEntries.end(), [&](const DescriptorHeapEntry &entry) {
            return (entry.visibility == visibility
                && entry.rangeType == rangeType && entry.space == space
                && entry.bindPoint == bindPoint);
        });
    Q_ASSERT(it != mDescriptorHeapEntries.end());
    return it->offset;
}

bool D3DPipeline::setDescriptors(D3DContext &context,
    ScriptEngine &scriptEngine)
{
    if (mSamplerHeap) {
        const auto stride = context.device.GetDescriptorHandleIncrementSize(
            D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
        auto handle = CD3DX12_CPU_DESCRIPTOR_HANDLE(
            mSamplerHeap->GetCPUDescriptorHandleForHeapStart());
        for (const auto &slot : mSamplerSlots) {
            const auto bind = [&](const auto &bindings) {
                const auto binding = find(bindings, slot.name);
                if (!binding || !binding->sampler)
                    return false;
                useSampler(binding->bindingItemId, *binding->sampler);
                const auto desc = getSamplerDesc(*binding->sampler);
                context.device.CreateSampler(&desc, handle);
                return true;
            };
            if (!(slot.combined ? bind(mBindings.textures)
                                : bind(mBindings.samplers))) {
                const auto type = (slot.combined
                        ? MessageType::TextureSamplerNotSet
                        : MessageType::SamplerNotSet);
                mMessages.insert(mItemId, type, slot.name);
                return false;
            }
            handle.Offset(1, stride);
        }
    }
    if (!mDescriptorHeap)
        return true;

    // A recorded dispatch keeps its GPU descriptor handles until submission.
    // Reuse a separate heap for each invocation of this Call within a frame.
    if (mDescriptorFrame != context.frameIndex) {
        mDescriptorFrame = context.frameIndex;
        mDescriptorIndex = 0;
    }
    if (mDescriptorIndex == mIterationHeaps.size()) {
        if (mDescriptorIndex) {
            mDescriptorHeap.Reset();
            createDescriptorHeap(context);
        }
        mIterationHeaps.push_back(mDescriptorHeap);
    }
    mDescriptorHeap = mIterationHeaps[mDescriptorIndex++];
    const auto heapStart = CD3DX12_CPU_DESCRIPTOR_HANDLE{
        mDescriptorHeap->GetCPUDescriptorHandleForHeapStart()
    };

    auto canRender = true;
    for (const auto &shader : mProgram.shaders()) {
        const auto stage = shader.type();
        const auto visibility = stageToVisibility(stage);
        if (!shader.reflection())
            continue;
        for (const auto &binding : shader.reflection().descriptorBindings()) {
            const auto bindDesc = getD3DBindingDesc(binding);

            if (!bindDesc.BindCount) {
                canRender = false;
                continue;
            }

            if (mShaderTable && bindDesc.Type == D3D_SIT_CBUFFER
                && mLocalConstantRegisters.contains(
                    { bindDesc.Space, bindDesc.BindPoint }))
                continue;

            if (bindDesc.Type == D3D_SIT_SAMPLER)
                continue;

            const auto name = QString(bindDesc.Name);
            const auto spirvDescriptorBinding = &binding;
            const auto bindingName =
                (spirvDescriptorBinding && !isRayTracingShaderType(stage)
                        ? spirvDescriptorBinding->type_description->type_name
                        : name);

            auto descriptor = CD3DX12_CPU_DESCRIPTOR_HANDLE(heapStart,
                getDescriptorHeapOffset(visibility, bindDesc.Type,
                    bindDesc.Space, bindDesc.BindPoint),
                context.descriptorSize);

            switch (bindDesc.Type) {
            case D3D_SIT_CBUFFER: {
                auto buffer = std::add_pointer_t<D3DBuffer>{ };
                if (auto bufferBinding = find(mBindings.buffers, bindingName)) {
                    buffer = static_cast<D3DBuffer *>(bufferBinding->buffer);
                    useBinding(bufferBinding->bindingItemId);
                    mUsedItems += bufferBinding->blockItemId;
                } else {
                    // TODO:
                    const auto arrayElement = 0;
                    auto &dynamic = getDynamicConstantBuffer(visibility,
                        bindDesc.Space, bindDesc.BindPoint, arrayElement);

                    const auto cbufferSize = binding.block.padded_size;
                    if (cbufferSize) {
                        if (!dynamic.buffer)
                            dynamic.buffer.emplace(cbufferSize);
                        Q_ASSERT(dynamic.buffer->size() == cbufferSize);
                        if (dynamic.buffer->size() == cbufferSize) {
                            // TODO: check if data changed before upload
                            auto &data = dynamic.buffer->writableData();
                            auto bufferData = std::span<std::byte>(
                                reinterpret_cast<std::byte *>(data.data()),
                                data.size());

                            if (spirvDescriptorBinding
                                && applyBufferMemberBindings(bufferData,
                                    spirvDescriptorBinding->block, arrayElement,
                                    shader.reflection(), scriptEngine))
                                buffer = &dynamic.buffer.value();
                        }
                    }
                }
                if (!buffer) {
                    mMessages.insert(mItemId, MessageType::BufferNotSet,
                        bindingName);
                    canRender = false;
                    continue;
                }

                // TODO:
                for (auto i = 0u; i < bindDesc.BindCount; ++i) {
                    buffer->prepareConstantBufferView(context, descriptor);
                    descriptor.Offset(1, context.descriptorSize);
                }
                break;
            }

            case D3D_SIT_STRUCTURED:
            case D3D_SIT_BYTEADDRESS:
            case D3D_SIT_UAV_RWSTRUCTURED:
            case D3D_SIT_UAV_RWBYTEADDRESS: {
                const auto structureByteStride =
                    (bindDesc.Type == D3D_SIT_STRUCTURED
                                || bindDesc.Type == D3D_SIT_UAV_RWSTRUCTURED
                            ? static_cast<int>(bindDesc.NumSamples)
                            : 0);
                const auto isUav = (bindDesc.Type == D3D_SIT_UAV_RWBYTEADDRESS
                    || bindDesc.Type == D3D_SIT_UAV_RWSTRUCTURED);
                for (auto i = 0u; i < bindDesc.BindCount; ++i) {
                    const auto elementName = (bindDesc.Type
                                    == D3D_SIT_STRUCTURED
                                && (binding.count != 1
                                    || binding.array.dims_count)
                            ? QStringLiteral("%1[%2]").arg(bindingName).arg(i)
                            : bindingName);
                    auto buffer = std::add_pointer_t<D3DBuffer>{ };
                    auto bufferOffset = uint32_t{ };
                    auto bufferSize = uint32_t{ };
                    if (elementName == PrintfBase::bufferBindingName()) {
                        buffer =
                            &mProgram.printf().getInitializedBuffer(context);
                    } else if (auto bufferBinding =
                                   find(mBindings.buffers, elementName)) {
                        buffer =
                            static_cast<D3DBuffer *>(bufferBinding->buffer);
                        std::tie(bufferOffset, bufferSize) =
                            getBufferBindingOffsetSize(*bufferBinding,
                                scriptEngine);
                        useBinding(bufferBinding->bindingItemId);
                        mUsedItems += bufferBinding->blockItemId;
                    }
                    if (!buffer || buffer->size() < structureByteStride) {
                        mMessages.insert(mItemId, MessageType::BufferNotSet,
                            elementName);
                        canRender = false;
                        descriptor.Offset(1, context.descriptorSize);
                        continue;
                    }
                    if (isUav)
                        addWritableBuffer(buffer);

                    if (isUav) {
                        const auto isReadonly =
                            (bindDesc.Type == D3D_SIT_STRUCTURED);
                        buffer->prepareUnorderedAccessView(context, descriptor,
                            structureByteStride, isReadonly, bufferOffset,
                            bufferSize);
                    } else {
                        buffer->prepareShaderResourceView(context, descriptor,
                            structureByteStride, bufferOffset, bufferSize);
                    }
                    descriptor.Offset(1, context.descriptorSize);
                }
                break;
            }

            case D3D_SIT_TEXTURE: {
                for (auto i = 0u; i < bindDesc.BindCount; ++i) {
                    const auto key = elementName(name, bindDesc.BindCount, i);
                    const auto textureBinding = find(mBindings.textures, key);
                    if (!textureBinding || !textureBinding->texture) {
                        mMessages.insert(mItemId, MessageType::TextureNotSet, key);
                        canRender = false;
                    } else {
                        useBinding(textureBinding->bindingItemId);
                        auto texture =
                            static_cast<D3DTexture *>(textureBinding->texture);
                        mUsedItems += texture->itemId();
                        auto view = textureBinding->view;
                        if (mBindings.useView(textureBinding->bindingItemId,
                                *texture, view, false, mMessages))
                            texture->prepareShaderResourceView(context, descriptor, view);
                        else
                            canRender = false;
                    }
                    descriptor.Offset(1, context.descriptorSize);
                }
                break;
            }

            case D3D_SIT_UAV_RWTYPED: {
                for (auto i = 0u; i < bindDesc.BindCount; ++i) {
                    const auto elementName = (bindDesc.BindCount > 1
                            ? QString("%1[%2]").arg(name).arg(i)
                            : name);
                    const auto imageBinding =
                        find(mBindings.images, elementName);
                    if (!imageBinding || !imageBinding->texture) {
                        mMessages.insert(mItemId, MessageType::ImageNotSet,
                            elementName);
                        canRender = false;
                        descriptor.Offset(1, context.descriptorSize);
                        continue;
                    }

                    useBinding(imageBinding->bindingItemId);
                    mUsedItems += imageBinding->texture->itemId();
                    auto texture =
                        static_cast<D3DTexture *>(imageBinding->texture);
                    addWritableBuffer(texture->textureBuffer());
                    auto view = TextureView::image(imageBinding->level, imageBinding->layer);
                    if (mBindings.useView(imageBinding->bindingItemId,
                            *texture, view, true, mMessages))
                        texture->prepareUnorderedAccessView(context, descriptor, view);
                    else
                        canRender = false;
                    descriptor.Offset(1, context.descriptorSize);
                }
                break;
            }

            case D3D_SIT_RTACCELERATIONSTRUCTURE: {
                for (auto i = 0u; i < bindDesc.BindCount; ++i) {
                    const auto elementName = (bindDesc.BindCount > 1
                            ? QString("%1[%2]").arg(name).arg(i)
                            : name);
                    const auto binding =
                        find(mBindings.accelerationStructures, elementName);
                    auto accelerationStructure = (binding
                            ? static_cast<D3DAccelerationStructure *>(
                                  binding->accelerationStructure)
                            : nullptr);
                    if (!accelerationStructure
                        || !accelerationStructure->build(context,
                            scriptEngine)) {
                        mMessages.insert(mItemId,
                            MessageType::AccelerationStructureNotAssigned,
                            elementName);
                        canRender = false;
                        descriptor.Offset(1, context.descriptorSize);
                        continue;
                    }
                    useBinding(binding->bindingItemId);
                    mUsedItems += accelerationStructure->usedItems();
                    const auto srvDesc = D3D12_SHADER_RESOURCE_VIEW_DESC{
                        .Format = DXGI_FORMAT_UNKNOWN,
                        .ViewDimension =
                            D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                        .Shader4ComponentMapping =
                            D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                        .RaytracingAccelerationStructure = {
                            .Location = accelerationStructure->gpuAddress(),
                        },
                    };
                    context.device.CreateShaderResourceView(nullptr, &srvDesc,
                        descriptor);
                    descriptor.Offset(1, context.descriptorSize);
                }
                break;
            }

            default: Q_ASSERT(!"binding type not handled"); break;
            }
        }
    }
    return canRender;
}

bool D3DPipeline::bindGraphics(D3DContext &context, ScriptEngine &scriptEngine)
{
    if (!setDescriptors(context, scriptEngine))
        return false;

    context.graphicsCommandList->SetPipelineState(mPipelineState.Get());
    context.graphicsCommandList->SetGraphicsRootSignature(mRootSignature.Get());

    bindDescriptorTables(context, true);
    return true;
}

bool D3DPipeline::bindCompute(D3DContext &context, ScriptEngine &scriptEngine)
{
    if (!setDescriptors(context, scriptEngine))
        return false;

    context.graphicsCommandList->SetPipelineState(mPipelineState.Get());
    context.graphicsCommandList->SetComputeRootSignature(mRootSignature.Get());

    bindDescriptorTables(context, false);
    return true;
}

auto D3DPipeline::getDynamicConstantBuffer(D3D12_SHADER_VISIBILITY visibility,
    UINT space, UINT bindPoint, UINT arrayElement) -> DynamicConstantBuffer &
{
    auto it = std::find_if(mDynamicConstantBuffers.begin(),
        mDynamicConstantBuffers.end(), [&](const auto &block) {
            return (block->visibility == visibility && block->space == space
                && block->bindPoint == bindPoint
                && block->arrayElement == arrayElement);
        });
    if (it == mDynamicConstantBuffers.end()) {
        it = mDynamicConstantBuffers.emplace(mDynamicConstantBuffers.end(),
            new DynamicConstantBuffer{
                .visibility = visibility,
                .space = space,
                .bindPoint = bindPoint,
                .arrayElement = arrayElement,
            });
    }
    return **it;
}
