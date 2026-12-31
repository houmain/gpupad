
#include "VKPipeline.h"
#include "render/Inspector.h"
#include "VKBuffer.h"
#include "VKProgram.h"
#include "VKStream.h"
#include "VKTarget.h"
#include "VKTexture.h"
#include "VKAccelerationStructure.h"
#include <KDGpu/bind_group_pool_options.h>
#include <QScopeGuard>

namespace {
    bool hasRecordDataBlockName(const SpvReflectBlockVariable &block,
        const QString &name)
    {
        return name == QString::fromUtf8(block.name ? block.name : "")
            || name == getBufferBlockTypeName(block);
    }

    KDGpu::ResourceBindingType getResourceType(SpvReflectDescriptorType type)
    {
        return static_cast<KDGpu::ResourceBindingType>(type);
    }

    bool isRayTracingStage(KDGpu::ShaderStageFlagBits stage)
    {
        using Stage = KDGpu::ShaderStageFlagBits;
        switch (stage) {
        case Stage::RaygenBit:
        case Stage::AnyHitBit:
        case Stage::ClosestHitBit:
        case Stage::MissBit:
        case Stage::IntersectionBit:
        case Stage::CallableBit:     return true;
        default:                     return false;
        }
    }

    KDGpu::SamplerOptions getSamplerOptions(const Sampler &binding,
        float maxAnisotropy, float maxBias, bool integer)
    {
        const auto getFilter = [](Sampler::Filter filter) {
            return (filter == Sampler::Filter::Linear
                    ? KDGpu::FilterMode::Linear : KDGpu::FilterMode::Nearest);
        };

        using Border = KDGpu::SamplerBorderColor;
        const auto &color = binding.borderColor;
        const auto border = [&] {
            if (color.alpha() == 0)
                return integer ? Border::IntTransparentBlack
                               : Border::FloatTransparentBlack;
            if (color == QColor(Qt::white))
                return integer ? Border::IntOpaqueWhite
                               : Border::FloatOpaqueWhite;
            return integer ? Border::IntOpaqueBlack : Border::FloatOpaqueBlack;
        }();

        const auto getAddressMode = [](Sampler::WrapMode mode) {
            switch (mode) {
            case Sampler::WrapMode::Repeat: return KDGpu::AddressMode::Repeat;
            case Sampler::WrapMode::MirroredRepeat:
                return KDGpu::AddressMode::MirroredRepeat;
            case Sampler::WrapMode::ClampToEdge:
                return KDGpu::AddressMode::ClampToEdge;
            case Sampler::WrapMode::ClampToBorder:
                return KDGpu::AddressMode::ClampToBorder;
            }
            Q_UNREACHABLE();
            return KDGpu::AddressMode{ };
        };

        return KDGpu::SamplerOptions{
            .magFilter = getFilter(binding.magFilter),
            .minFilter = getFilter(binding.minFilter),
            .mipmapFilter = (binding.mipFilter == Sampler::MipFilter::Linear
                    ? KDGpu::MipmapFilterMode::Linear
                    : KDGpu::MipmapFilterMode::Nearest),
            .u = getAddressMode(binding.wrapModeX),
            .v = getAddressMode(binding.wrapModeY),
            .w = getAddressMode(binding.wrapModeZ),
            .borderColor = border,
            .mipLodBias = std::clamp(static_cast<float>(binding.lodBias),
                -maxBias, maxBias),
            .lodMinClamp = binding.minLodClamp(),
            .lodMaxClamp = binding.maxLodClamp(),
            .anisotropyEnabled = binding.anisotropy != 1,
            .maxAnisotropy = binding.maxAnisotropy(maxAnisotropy),
            .compareEnabled = (binding.comparisonFunc
                != Sampler::ComparisonFunc::NoComparisonFunc),
            .compare = toKDGpu(binding.comparisonFunc),
        };
    }

    struct TextureDescriptors
    {
        uint64_t images{};
        uint64_t samplers{};

        void add(KDGpu::ResourceBindingType type, uint32_t count)
        {
            using Type = KDGpu::ResourceBindingType;
            if (type == Type::SampledImage || type == Type::CombinedImageSampler)
                images += count;
            if (type == Type::Sampler || type == Type::CombinedImageSampler)
                samplers += count;
        }
    };

    std::optional<KDGpu::BindGroupPoolOptions> poolOptions(
        const std::vector<KDGpu::ResourceBindingLayout> &bindings)
    {
        auto options = KDGpu::BindGroupPoolOptions{ };
        for (const auto &binding : bindings) {
            using Type = KDGpu::ResourceBindingType;
            uint16_t *count = nullptr;
            switch (binding.resourceType) {
            case Type::Sampler: count = &options.samplerCount; break;
            case Type::CombinedImageSampler: count = &options.textureSamplerCount; break;
            case Type::SampledImage: count = &options.textureCount; break;
            case Type::StorageImage: count = &options.imageCount; break;
            case Type::StorageTexelBuffer: count = &options.storageTexelBufferCount; break;
            case Type::UniformBuffer: count = &options.uniformBufferCount; break;
            case Type::StorageBuffer: count = &options.storageBufferCount; break;
            case Type::AccelerationStructure: count = &options.accelerationStructureCount; break;
            default: return { };
            }
            if (binding.count > uint32_t(UINT16_MAX) - *count)
                return { };
            *count += static_cast<uint16_t>(binding.count);
        }
        return options;
    }
} // namespace

VKPipeline::VKPipeline(ItemId itemId, VKProgram *program,
    const ShaderTable *shaderTable)
    : PipelineBase(itemId)
    , mProgram(*program)
    , mShaderTable(shaderTable)
{
}

VKPipeline::~VKPipeline() = default;

std::optional<KDGpu::RenderPassCommandRecorder> VKPipeline::beginRenderPass(
    VKContext &context, bool flipViewport)
{
    if (mVertexStream)
        for (auto &buffer : mVertexStream->getBuffers())
            buffer->prepareVertexBuffer(context);

    auto passOptions = KDGpu::RenderPassCommandRecorderOptions{ };
    if (!mTarget->prepare(context, &passOptions))
        return std::nullopt;
    auto renderPass = context.commandRecorder->beginRenderPass(passOptions);
    renderPass.setPipeline(mGraphicsPipeline);

    if (flipViewport) {
        // https://www.saschawillems.de/blog/2019/03/29/flipping-the-vulkan-viewport/
        renderPass.setViewport({
            .x = 0,
            .y = static_cast<float>(passOptions.framebufferHeight),
            .width = static_cast<float>(passOptions.framebufferWidth),
            .height = -static_cast<float>(passOptions.framebufferHeight),
            .minDepth = 0.0f,
            .maxDepth = 1.0f,
        });
    }

    for (auto i = 0u; i < mBindGroups.size(); ++i)
        if (mBindGroups[i].bindGroup.isValid())
            renderPass.setBindGroup(i, mBindGroups[i].bindGroup);

    if (mVertexStream) {
        const auto &buffers = mVertexStream->getBuffers();
        const auto &offsets = mVertexStream->getBufferOffsets();
        for (auto i = 0u; i < buffers.size(); ++i)
            renderPass.setVertexBuffer(i, buffers[i]->buffer(),
                static_cast<KDGpu::DeviceSize>(offsets[i]));
    }
    return renderPass;
}

KDGpu::ComputePassCommandRecorder VKPipeline::beginComputePass(
    VKContext &context)
{
    auto computePass = context.commandRecorder->beginComputePass();
    computePass.setPipeline(mComputePipeline);

    for (auto i = 0u; i < mBindGroups.size(); ++i)
        if (mBindGroups[i].bindGroup.isValid())
            computePass.setBindGroup(i, mBindGroups[i].bindGroup);

    return computePass;
}

KDGpu::RayTracingPassCommandRecorder VKPipeline::beginRayTracingPass(
    VKContext &context)
{
    auto rayTracingPass = context.commandRecorder->beginRayTracingPass();
    rayTracingPass.setPipeline(mRayTracingPipeline);

    for (auto i = 0u; i < mBindGroups.size(); ++i)
        if (mBindGroups[i].bindGroup.isValid())
            rayTracingPass.setBindGroup(i, mBindGroups[i].bindGroup);

    return rayTracingPass;
}

const KDGpu::Sampler &VKPipeline::getSampler(VKContext &context,
    const Sampler &state, const VKTexture *texture)
{
    const auto integer = texture
        && getTextureSampleType(texture->format()) >= TextureSampleType::Int8;
    auto &sampler = mSamplers[{ state.id, integer }];
    if (!sampler.isValid()) {
        using Wrap = Sampler::WrapMode;
        if ((state.wrapModeX == Wrap::ClampToBorder
                || state.wrapModeY == Wrap::ClampToBorder
                || state.wrapModeZ == Wrap::ClampToBorder)
            && state.borderColor != QColor(Qt::transparent)
            && state.borderColor != QColor(Qt::black)
            && state.borderColor != QColor(Qt::white))
            mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                "Custom Vulkan sampler border color");
        const auto &limits = context.device.adapter()->properties().limits;
        const auto options = getSamplerOptions(state, limits.maxSamplerAnisotropy,
            limits.maxSamplerLodBias, integer);
        sampler = context.device.createSampler(options);
    }
    return sampler;
}

auto VKPipeline::getBindGroup(uint32_t set) -> BindGroup &
{
    mBindGroups.resize(
        std::max(set + 1, static_cast<uint32_t>(mBindGroups.size())));
    return mBindGroups[set];
}

bool VKPipeline::createOrUpdateBindGroup(uint32_t set, uint32_t binding,
    const KDGpu::ResourceBindingLayout &layout)
{
    auto &bindGroup = getBindGroup(set);
    auto &bindings = bindGroup.bindings;

    const auto it = std::find_if(begin(bindings), end(bindings),
        [&](const KDGpu::ResourceBindingLayout &layout) {
            return layout.binding == binding;
        });
    if (it != end(bindings)) {
        if (it->resourceType != layout.resourceType || it->count != layout.count) {
            mMessages.insert(mProgram.itemId(),
                MessageType::IncompatibleBindings,
                QStringLiteral("(%1/%2)").arg(set).arg(binding));
            return false;
        }
        it->shaderStages |= layout.shaderStages;
    } else {
        bindings.push_back(layout);
    }
    return true;
}

void VKPipeline::setBindGroupResource(uint32_t set,
    KDGpu::BindGroupEntry &&resource)
{
    auto &bindGroup = getBindGroup(set);

    for (const auto &res : bindGroup.resources)
        if (res.binding == resource.binding) {
            // TODO: improve check
            if (res.resource.type() != resource.resource.type()) {
                mMessages.insert(mProgram.itemId(),
                    MessageType::IncompatibleBindings,
                    QStringLiteral("(set %1)").arg(set));
                return;
            }
            if (resource.arrayElement == res.arrayElement)
                return;
        }
    bindGroup.resources.emplace_back(std::move(resource));
}

auto VKPipeline::getDynamicUniformBuffer(uint32_t set, uint32_t binding,
    uint32_t arrayElement) -> DynamicUniformBuffer &
{
    auto it = std::find_if(mDynamicUniformBuffers.begin(),
        mDynamicUniformBuffers.end(), [&](const auto &block) {
            return (block->set == set && block->binding == binding
                && block->arrayElement == arrayElement);
        });
    if (it == mDynamicUniformBuffers.end()) {
        it = mDynamicUniformBuffers.emplace(mDynamicUniformBuffers.end(),
            new DynamicUniformBuffer{
                .set = set,
                .binding = binding,
                .arrayElement = arrayElement,
            });
    }
    return **it;
}

bool VKPipeline::hasPushConstants() const
{
    return (mPushConstantRange.size > 0);
}

bool VKPipeline::updatePushConstants(ScriptEngine &scriptEngine)
{
    for (const auto &[stage, reflection] : mProgram.reflection())
        for (const auto &block : reflection.pushConstantBlocks()) {
            if (const auto bufferBinding = find(mBindings.buffers,
                    block.type_description->type_name)) {
                if (auto call = InspectedCall::current)
                    call->addVariable(Binding::BindingType::Buffer,
                        block.type_description->type_name,
                        { .stage = getReflectionStage(reflection), .type = "Push constants" });
                if (!bufferBinding->buffer) {
                    mMessages.insert(mItemId, MessageType::BufferNotSet,
                        block.type_description->type_name);
                    return false;
                }

                auto &buffer = static_cast<VKBuffer &>(*bufferBinding->buffer);
                useBinding(bufferBinding->bindingItemId);
                mUsedItems += bufferBinding->blockItemId;
                mUsedItems += buffer.usedItems();

                buffer.reload();
                const auto &bufferData = buffer.data();
                auto &constantData = mPushConstantData;
                const auto [offset, range] = bufferBinding->range();
                const auto size = std::min<size_t>(constantData.size(), range);
                if (size)
                    std::memcpy(constantData.data(), bufferData.constData() + offset, size);
                if (size < constantData.size())
                    std::memset(mPushConstantData.data() + size, 0x00,
                        constantData.size() - size);
            } else {
                if (!applyBufferMemberBindings(mPushConstantData, block, 0,
                        reflection, scriptEngine))
                    return false;
            }
        }
    return true;
}

bool VKPipeline::updatePushConstants(
    KDGpu::RenderPassCommandRecorder &renderPass, ScriptEngine &scriptEngine)
{
    if (hasPushConstants()) {
        if (!updatePushConstants(scriptEngine))
            return false;
        renderPass.pushConstant(mPushConstantRange, mPushConstantData.data());
    }
    return true;
}

bool VKPipeline::updatePushConstants(
    KDGpu::ComputePassCommandRecorder &computePass, ScriptEngine &scriptEngine)
{
    if (hasPushConstants()) {
        if (!updatePushConstants(scriptEngine))
            return false;
        computePass.pushConstant(mPushConstantRange, mPushConstantData.data());
    }
    return true;
}

bool VKPipeline::updatePushConstants(
    KDGpu::RayTracingPassCommandRecorder &rayTracingPass,
    ScriptEngine &scriptEngine)
{
    if (hasPushConstants()) {
        if (!updatePushConstants(scriptEngine))
            return false;
        rayTracingPass.pushConstant(mPushConstantRange,
            mPushConstantData.data());
    }
    return true;
}

bool VKPipeline::createGraphics(VKContext &context,
    KDGpu::PrimitiveOptions &primitiveOptions, VKTarget *target,
    VKStream *vertexStream)
{
    if (std::exchange(mCreated, true))
        return mGraphicsPipeline.isValid();

    mTarget = target;
    mVertexStream = vertexStream;

    if (!mTarget->validateAttachments(context))
        return false;

    if (!createLayout(context))
        return false;

    auto vertexOptions = KDGpu::VertexOptions{ };
    if (mVertexStream) {
        vertexOptions = mVertexStream->getVertexOptions();
        if (vertexOptions.attributes.empty())
            return false;
    }

    mGraphicsPipeline = context.device.createGraphicsPipeline({
        .shaderStages = mProgram.getShaderStages(),
        .layout = mPipelineLayout,
        .vertex = vertexOptions,
        .renderTargets = mTarget->getRenderTargetOptions(),
        .depthStencil = mTarget->getDepthStencilOptions(),
        .primitive = primitiveOptions,
        .multisample = mTarget->getMultisampleOptions(),
    });

    if (!mGraphicsPipeline.isValid())
        mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);

    return mGraphicsPipeline.isValid();
}

bool VKPipeline::createCompute(VKContext &context)
{
    if (std::exchange(mCreated, true))
        return mComputePipeline.isValid();

    if (!createLayout(context))
        return false;

    const auto stages = mProgram.getShaderStages();
    if (stages.size() != 1
        || stages[0].stage != KDGpu::ShaderStageFlagBits::ComputeBit)
        return false;

    mComputePipeline = context.device.createComputePipeline({
        .layout = mPipelineLayout,
        .shaderStage = { 
            .shaderModule = stages[0].shaderModule,
            .entryPoint = stages[0].entryPoint, 
        },
    });
    return mComputePipeline.isValid();
}

bool VKPipeline::createRayTracing(VKContext &context)
{
    if (std::exchange(mCreated, true))
        return mRayTracingPipeline.isValid();

    if (!createLayout(context))
        return false;

    // https://www.willusher.io/graphics/2019/11/20/the-sbt-three-ways/
    auto options = KDGpu::RayTracingPipelineOptions{ };
    options.shaderStages = mProgram.getShaderStages();
    options.layout = mPipelineLayout;

    if (!mShaderTable) {
        mMessages.insert(mItemId, MessageType::ScriptError,
            "No shader table set");
        return false;
    }
    mUsedItems += mShaderTable->id;

    const auto fail = [&](ItemId itemId, const QString &text) {
        mMessages.insert(itemId, MessageType::ScriptError, text);
        return false;
    };
    const auto getShader = [&](ItemId shaderId, Shader::ShaderType type,
                               const QString &role) -> const VKShader * {
        const auto shader = mProgram.getShader(shaderId);
        if (!shader || shader->type() != type) {
            fail(shaderId ? shaderId : mShaderTable->id,
                QStringLiteral("%1 has an invalid shader reference").arg(role));
            return nullptr;
        }
        return shader;
    };

    for (const auto item : mShaderTable->items)
        mUsedItems += item->id;

    auto hasRayGeneration = false;
    for (const auto item : mShaderTable->items) {
        const auto record = castItem<Record>(item);
        if (!record)
            continue;
        switch (record->recordType) {
        case Record::RecordType::RayGeneration: {
            if (hasRayGeneration)
                return fail(record->id,
                    "A shader table must contain exactly one ray-generation "
                    "record");
            const auto shader = getShader(record->shaderId,
                Shader::ShaderType::RayGeneration, "Ray-generation record");
            if (!shader || !addShaderRecord(*record, { shader }))
                return false;
            hasRayGeneration = true;
            options.shaderGroups.push_back({
                .type = KDGpu::RayTracingShaderGroupType::General,
                .generalShaderIndex = shader->shaderIndex(),
            });
            break;
        }

        case Record::RecordType::Miss: {
            const auto shader = getShader(record->shaderId,
                Shader::ShaderType::RayMiss, "Miss record");
            if (!shader || !addShaderRecord(*record, { shader }))
                return false;
            options.shaderGroups.push_back({
                .type = KDGpu::RayTracingShaderGroupType::General,
                .generalShaderIndex = shader->shaderIndex(),
            });
            break;
        }

        case Record::RecordType::Hit: {
            const auto intersection = record->intersectionShaderId
                ? getShader(record->intersectionShaderId,
                      Shader::ShaderType::RayIntersection,
                      "Intersection shader")
                : nullptr;
            const auto anyHit = record->anyHitShaderId
                ? getShader(record->anyHitShaderId,
                      Shader::ShaderType::RayAnyHit, "Any-hit shader")
                : nullptr;
            const auto closestHit = record->closestHitShaderId
                ? getShader(record->closestHitShaderId,
                      Shader::ShaderType::RayClosestHit, "Closest-hit shader")
                : nullptr;
            if ((record->intersectionShaderId && !intersection)
                || (record->anyHitShaderId && !anyHit)
                || (record->closestHitShaderId && !closestHit))
                return false;
            if (!addShaderRecord(*record, { intersection, anyHit, closestHit }))
                return false;
            options.shaderGroups.push_back({
                .type = intersection
                    ? KDGpu::RayTracingShaderGroupType::ProceduralHit
                    : KDGpu::RayTracingShaderGroupType::TrianglesHit,
            });
            auto &shaderGroup = options.shaderGroups.back();
            if (intersection)
                shaderGroup.intersectionShaderIndex =
                    intersection->shaderIndex();
            if (anyHit)
                shaderGroup.anyHitShaderIndex = anyHit->shaderIndex();
            if (closestHit)
                shaderGroup.closestHitShaderIndex = closestHit->shaderIndex();
            break;
        }
        }
    }
    if (!hasRayGeneration)
        return fail(mShaderTable->id,
            "A shader table must contain exactly one ray-generation record");

    mRayTracingPipeline = context.device.createRayTracingPipeline(options);
    return mRayTracingPipeline.isValid();
}

bool VKPipeline::addShaderRecord(const Record &record,
    std::initializer_list<const VKShader *> shaders)
{
    auto &slot = mRecords.emplace_back(ShaderRecord{ .type = record.recordType });
    auto size = size_t{};
    for (const auto item : record.items) {
        const auto binding = castItem<Binding>(item);
        if (!binding)
            continue;
        mUsedItems += binding->id;
        if (binding->bindingType != Binding::BindingType::Uniform) {
            mMessages.insert(binding->id, MessageType::ScriptError,
                "Shader-table records currently support only Uniform bindings");
            return false;
        }

        auto layout = std::optional<ShaderRecordLayout>();
        for (const auto shader : shaders) {
            if (!shader)
                continue;
            for (const auto block : shader->reflection().shaderRecordBlocks()) {
                if (!hasRecordDataBlockName(*block, binding->name))
                    continue;
                auto candidate = getShaderRecordLayout(*block);
                if (layout && *layout != candidate) {
                    mMessages.insert(binding->id, MessageType::ScriptError,
                        "Record-data block has incompatible layouts");
                    return false;
                }
                layout = std::move(candidate);
            }
        }
        if (!layout) {
            mMessages.insert(binding->id, MessageType::ScriptError,
                QStringLiteral("No shader record block named '%1'").arg(binding->name));
            return false;
        }
        size += layout->size;
        slot.bindings.emplace_back(binding, std::move(*layout));
    }

    auto &options = mTableOptions;
    switch (slot.type) {
    case Record::RecordType::RayGeneration:
        options.rayGenRecordDataSize = size;
        break;
    case Record::RecordType::Miss:
        slot.entry = static_cast<uint32_t>(options.nbrMissShaders++);
        options.missRecordDataSize = std::max(options.missRecordDataSize, size);
        break;
    case Record::RecordType::Hit:
        slot.entry = static_cast<uint32_t>(options.nbrHitShaders++);
        options.hitRecordDataSize = std::max(options.hitRecordDataSize, size);
        break;
    }
    return true;
}

size_t VKPipeline::shaderBindingTableIndex() const
{
    const auto &options = mTableOptions;
    return options.rayGenRecordDataSize || options.missRecordDataSize || options.hitRecordDataSize
        ? mInvocationIndex : 0;
}

void VKPipeline::updateShaderBindingTable(VKContext &context, ScriptEngine &scriptEngine)
{
    const auto index = shaderBindingTableIndex();
    const auto create = index == mShaderBindingTables.size();
    if (create)
        mShaderBindingTables.emplace_back(&context.device, mTableOptions);
    auto &table = mShaderBindingTables[index];
    auto data = std::vector<std::byte>();
    for (auto group = 0u; group < mRecords.size(); ++group) {
        const auto &record = mRecords[group];
        if (!create && record.bindings.empty())
            continue;
        data.clear();
        for (const auto &[binding, layout] : record.bindings) {
            const auto values = scriptEngine.evaluateUniform(*binding);
            checkValueCount(values.size(), -1, static_cast<int>(layout.elements.size()),
                binding->id, scriptEngine.messages());
            const auto bytes = packShaderRecordData(layout, values);
            data.insert(data.end(), bytes.begin(), bytes.end());
        }
        switch (record.type) {
        case Record::RecordType::RayGeneration:
            if (create)
                table.addRayGenShaderGroup(mRayTracingPipeline, group);
            if (!data.empty())
                table.setRayGenRecordData(data);
            break;
        case Record::RecordType::Miss:
            if (create)
                table.addMissShaderGroup(mRayTracingPipeline, group, record.entry);
            if (!data.empty())
                table.setMissRecordData(data, record.entry);
            break;
        case Record::RecordType::Hit:
            if (create)
                table.addHitShaderGroup(mRayTracingPipeline, group, record.entry);
            if (!data.empty())
                table.setHitRecordData(data, record.entry);
            break;
        }
    }
}

bool VKPipeline::createLayout(VKContext &context)
{
    const auto &limits = context.adapterLimits();
    mPushConstantRange = KDGpu::PushConstantRange{ };
    auto total = TextureDescriptors{ };
    for (const auto &[stage, reflection] : mProgram.reflection()) {
        auto perStage = TextureDescriptors{ };
        for (const auto &desc : reflection.descriptorBindings()) {
            if (!desc.accessed)
                continue;

            if (desc.descriptor_type
                    == SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR
                && !isRayTracingStage(stage) && !context.features().rayQuery) {
                mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                    "Ray query");
                return false;
            }

            auto count = getBindingArraySize(desc.array);
            if (!count) {
                // The shader is unsized, but this pipeline has a known layout.
                count = runtimeArraySize(desc);
                if (!count)
                    return false;
            }

            const auto type = getResourceType(desc.descriptor_type);
            perStage.add(type, count);
            if (!createOrUpdateBindGroup(desc.set, desc.binding,
                    KDGpu::ResourceBindingLayout{
                        .binding = desc.binding,
                        .count = count,
                        .resourceType = type,
                        .shaderStages = stage,
                    }))
                return false;
        }

        if (perStage.images > limits.maxPerStageDescriptorSampledImages
            || perStage.samplers > limits.maxPerStageDescriptorSamplers) {
            mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                "Sampled image descriptor limit per stage");
            return false;
        }

        for (const auto &block : reflection.pushConstantBlocks()) {
            mPushConstantRange.shaderStages |= stage;
            mPushConstantRange.size =
                std::max(mPushConstantRange.size, block.size);
        }
    }

    // A binding shared by shader stages only counts once for the layout.
    for (const auto &group : mBindGroups)
        for (const auto &binding : group.bindings)
            total.add(binding.resourceType, binding.count);
    if (total.images > limits.maxDescriptorSetSampledImages
        || total.samplers > limits.maxDescriptorSetSamplers) {
        mMessages.insert(mItemId, MessageType::FeatureNotSupported,
            "Sampled image descriptor limit for pipeline layout");
        return false;
    }

    for (const auto &bindGroup : mBindGroups) {
        mBindGroupLayouts.emplace_back(context.device.createBindGroupLayout(
            { .bindings = bindGroup.bindings }));
        if (!mBindGroupLayouts.back().isValid()) {
            mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);
            return false;
        }
    }

    const auto maxPushConstantsSize = limits.maxPushConstantsSize;
    if (mPushConstantRange.size > maxPushConstantsSize) {
        mMessages.insert(mItemId, MessageType::MaxPushConstantSizeExceeded,
            QString::number(maxPushConstantsSize));
        mPushConstantRange.size = maxPushConstantsSize;
    }

    auto options = KDGpu::PipelineLayoutOptions{
        .bindGroupLayouts = { mBindGroupLayouts.begin(),
            mBindGroupLayouts.end() }
    };
    if (mPushConstantRange.size > 0)
        options.pushConstantRanges = { mPushConstantRange };
    mPipelineLayout = context.device.createPipelineLayout(options);
    if (!mPipelineLayout.isValid()) {
        mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);
        return false;
    }
    mPushConstantData.resize(mPushConstantRange.size);
    return true;
}

bool VKPipeline::updateBindings(VKContext &context, ScriptEngine &scriptEngine)
{
    // Earlier dispatches still reference both mapped uniforms and shader records.
    mInvocationIndex = mFrameIndex == context.frameIndex ? mInvocationIndex + 1 : 0;
    mFrameIndex = context.frameIndex;
    if (mRayTracingPipeline.isValid())
        updateShaderBindingTable(context, scriptEngine);
    for (auto &bindGroup : mBindGroups) {
        bindGroup.resources = { };
        bindGroup.bindGroup = { };
    }

    auto canRender = true;
    for (const auto &[stage, reflection] : mProgram.reflection())
        for (auto binding : reflection.descriptorBindings()) {
            if (!binding.accessed)
                continue;
            if (!getBindingArraySize(binding.array)) {
                const auto count = runtimeArraySize(binding);
                if (!count)
                    return false;
                const auto &layouts = mBindGroups[binding.set].bindings;
                const auto it = std::find_if(layouts.begin(), layouts.end(),
                    [&](const auto &layout) { return layout.binding == binding.binding; });
                if (it == layouts.end() || it->count != count) {
                    mMessages.insert(mItemId, MessageType::CallFailed,
                        "Descriptor count mismatch for " + QString::fromUtf8(binding.name));
                    return false;
                }
                binding.array.dims[0] = count;
            }

            auto arrayElement = uint32_t{ };
            forEachArrayElementRec(binding, 0, arrayElement,
                [&](const SpvReflectDescriptorBinding &desc,
                    uint32_t arrayElement) {
                    const auto message = updateBindings(context, reflection, desc,
                        arrayElement, scriptEngine);
                    if (message != MessageType::None) {
                        auto name = desc.name;
                        if (isBufferBinding(desc.descriptor_type))
                            name = desc.type_description->type_name;
                        mMessages.insert(mItemId, message, name);
                        canRender = false;
                    }
                });
        }

    if (!canRender)
        return false;

    Q_ASSERT(mBindGroups.size() == mBindGroupLayouts.size());
    for (auto i = 0u; i < mBindGroups.size(); ++i) {
        auto &bindGroup = mBindGroups[i];
        if (bindGroup.resources.empty())
            continue;

        // An entire set must fit in one pool, even for large descriptor arrays.
        auto pool = KDGpu::Handle<KDGpu::BindGroupPool_t>{ };
        if (bindGroup.resources.size() > bindGroup.bindings.size()) {
            if (bindGroup.pools.size() <= mInvocationIndex)
                bindGroup.pools.resize(mInvocationIndex + 1);
            auto &entry = bindGroup.pools[mInvocationIndex];
            if (!entry.isValid()) {
                const auto options = poolOptions(bindGroup.bindings);
                if (!options) {
                    mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                        "Descriptor pool capacity");
                    return false;
                }
                entry = context.device.createBindGroupPool(*options);
                if (!entry.isValid()) {
                    mMessages.insert(mItemId, MessageType::CallFailed,
                        "Creating descriptor pool");
                    return false;
                }
            }
            pool = entry.handle();
        }

        // A later iteration can reuse the pipeline before this draw is submitted.
        context.bindGroups.push_back(context.device.createBindGroup({
            .layout = mBindGroupLayouts[i],
            .resources = bindGroup.resources,
            .bindGroupPool = pool,
        }));
        bindGroup.bindGroup = context.bindGroups.back().handle();
        if (!bindGroup.bindGroup.isValid()) {
            mMessages.insert(mItemId, MessageType::CallFailed, "Creating descriptor set");
            return false;
        }
    }
    return true;
}

MessageType VKPipeline::updateBindings(VKContext &context,
    const Reflection &reflection, const SpvReflectDescriptorBinding &desc,
    uint32_t arrayElement, ScriptEngine &scriptEngine)
{
    using Type = Binding::BindingType;
    const auto inspect = [&](Type type, const char *name) {
        if (auto call = InspectedCall::current)
            call->addDescriptor(type, name, reflection, desc);
    };
    switch (desc.descriptor_type) {
    case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        inspect(Type::Buffer, desc.type_description->type_name);
        if (const auto bufferBinding =
                find(mBindings.buffers, desc.type_description->type_name)) {
            if (!bufferBinding->buffer)
                return MessageType::BufferNotSet;
            auto &buffer = static_cast<VKBuffer &>(*bufferBinding->buffer);
            useBinding(bufferBinding->bindingItemId);
            mUsedItems += bufferBinding->blockItemId;
            mUsedItems += buffer.usedItems();

            buffer.prepareUniformBuffer(context);

            const auto [offset, size] = bufferBinding->range();
            setBindGroupResource(desc.set,
                {
                    .binding = desc.binding,
                    .resource =
                        KDGpu::UniformBufferBinding{
                            .buffer = buffer.buffer(),
                            .offset = offset,
                            .size = size,
                        },
                    .arrayElement = arrayElement,
                });
        } else {
            auto &dynamic =
                getDynamicUniformBuffer(desc.set, desc.binding, arrayElement);
            if (dynamic.buffers.size() <= mInvocationIndex)
                dynamic.buffers.resize(mInvocationIndex + 1);
            auto &uniformBuffer = dynamic.buffers[mInvocationIndex];
            if (!uniformBuffer.isValid()) {
                uniformBuffer = context.device.createBuffer({
                    .size = desc.block.size,
                    .usage = KDGpu::BufferUsageFlagBits::UniformBufferBit,
                    .memoryUsage = KDGpu::MemoryUsage::CpuToGpu,
                });
                dynamic.size = desc.block.size;
            }
            Q_ASSERT(uniformBuffer.isValid());
            Q_ASSERT(desc.block.size == dynamic.size);
            if (!uniformBuffer.isValid() || desc.block.size != dynamic.size)
                return MessageType::BufferNotSet;

            auto bufferData = std::span<std::byte>(
                static_cast<std::byte *>(uniformBuffer.map()), dynamic.size);
            const auto guard = qScopeGuard([&] { uniformBuffer.unmap(); });

            if (!applyBufferMemberBindings(bufferData, desc.block, arrayElement,
                    reflection, scriptEngine, desc.set, desc.binding))
                return MessageType::BufferNotSet;

            setBindGroupResource(desc.set,
                {
                    .binding = desc.binding,
                    .resource =
                        KDGpu::UniformBufferBinding{ .buffer = uniformBuffer },
                    .arrayElement = arrayElement,
                });
        }
        break;

    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER: {
        auto buffer = std::add_pointer_t<VKBuffer>();
        auto offset = uint32_t{ };
        auto size = static_cast<uint32_t>(KDGpu::WholeSize);
        auto name = desc.type_description->type_name;
        auto bufferBinding = find(mBindings.buffers, name);
        if (!bufferBinding) {
            bufferBinding = find(mBindings.buffers, desc.name);
            if (bufferBinding)
                name = desc.name;
        }
        inspect(Type::Buffer, name);
        if (desc.type_description->type_name
            == PrintfBase::bufferBindingName()) {
            buffer = &mProgram.printf().getInitializedBuffer(context);

        } else if (bufferBinding) {
            buffer = static_cast<VKBuffer *>(bufferBinding->buffer);
            std::tie(offset, size) = bufferBinding->range();
            useBinding(bufferBinding->bindingItemId);
            mUsedItems += buffer->usedItems();
        }
        if (!buffer)
            return MessageType::BufferNotSet;

        const auto readable =
            !(desc.decoration_flags & SPV_REFLECT_DECORATION_NON_READABLE);
        const auto writeable =
            !(desc.decoration_flags & SPV_REFLECT_DECORATION_NON_WRITABLE);
        buffer->prepareShaderStorageBuffer(context, readable, writeable);
        if (writeable)
            addWritableBuffer(buffer);
        setBindGroupResource(desc.set,
            {
                .binding = desc.binding,
                .resource =
                    KDGpu::StorageBufferBinding{
                        .buffer = buffer->buffer(),
                        .offset = offset,
                        .size = size,
                    },
                .arrayElement = arrayElement,
            });
    } break;

    case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER: {
        inspect(Type::Sampler, desc.name);
        const auto binding = find(mBindings.samplers, desc.name);
        if (!binding || !binding->sampler)
            return MessageType::SamplerNotSet;
        useSampler(binding->bindingItemId, *binding->sampler);
        setBindGroupResource(desc.set,
            {
                .binding = desc.binding,
                .resource = KDGpu::SamplerBinding{
                    .sampler = getSampler(context, *binding->sampler),
                },
                .arrayElement = arrayElement,
            });
        break;
    }

    case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
    case SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER: {
        inspect(Type::Texture, desc.name);
        const auto binding = find(mBindings.textures, desc.name);
        if (!binding || !binding->texture)
            return MessageType::TextureNotSet;
        const auto texture = static_cast<VKTexture *>(binding->texture);
        auto view = binding->view;
        if (!mBindings.useView(binding->bindingItemId, *texture, view, false, mMessages))
            return MessageType::TextureNotSet;
        if (!texture->prepareSampledImage(context))
            return MessageType::TextureNotSet;
        mUsedItems += texture->itemId();

        if (desc.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
            useBinding(binding->bindingItemId);
            setBindGroupResource(desc.set,
                {
                    .binding = desc.binding,
                    .resource = KDGpu::TextureViewBinding{
                        .textureView = texture->getView(view),
                        .layout = texture->currentLayout(),
                    },
                    .arrayElement = arrayElement,
                });
        } else {
            if (!binding->sampler)
                return MessageType::TextureSamplerNotSet;
            useSampler(binding->bindingItemId, *binding->sampler);
            setBindGroupResource(desc.set,
                {
                    .binding = desc.binding,
                    .resource = KDGpu::TextureViewSamplerBinding{
                        .textureView = texture->getView(view),
                        .sampler = getSampler(context, *binding->sampler, texture),
                        .layout = texture->currentLayout(),
                    },
                    .arrayElement = arrayElement,
                });
        }
        break;
    }

    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE: {
        inspect(Type::Image, desc.name);
        const auto imageBinding = find(mBindings.images, desc.name);
        if (!imageBinding)
            return MessageType::ImageNotSet;

        const auto texture = static_cast<VKTexture *>(imageBinding->texture);
        auto view = TextureView::image(imageBinding->level, imageBinding->layer);
        if (!texture || !mBindings.useView(imageBinding->bindingItemId,
                *texture, view, true, mMessages)
            || !texture->prepareStorageImage(context))
            return MessageType::ImageNotSet;

        useBinding(imageBinding->bindingItemId);
        mUsedItems += texture->itemId();

        setBindGroupResource(desc.set,
            {
                .binding = desc.binding,
                .resource =
                    KDGpu::ImageBinding{
                        .textureView = texture->getView(view,
                            toKDGpu(imageBinding->format)) },
                .arrayElement = arrayElement,
            });
        break;
    }

    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER: {
        inspect(Type::Image, desc.name);
        const auto imageBinding = find(mBindings.images, desc.name);
        if (!imageBinding)
            return MessageType::ImageNotSet;

        const auto texture = static_cast<VKTexture *>(imageBinding->texture);
        auto buffer = texture ? texture->textureBuffer() : nullptr;
        if (!buffer)
            return MessageType::ImageNotSet;

        const auto readable =
            !(desc.decoration_flags & SPV_REFLECT_DECORATION_NON_READABLE);
        const auto writeable =
            !(desc.decoration_flags & SPV_REFLECT_DECORATION_NON_WRITABLE);
        auto view = TextureView::image(0, 0);
        if (!mBindings.useView(imageBinding->bindingItemId, *texture, view,
                writeable, mMessages))
            return MessageType::ImageNotSet;
        buffer->prepareStorageTexelBuffer(context, readable, writeable);
        if (writeable)
            addWritableBuffer(buffer);

        useBinding(imageBinding->bindingItemId);
        mUsedItems += texture->itemId();
        setBindGroupResource(desc.set,
            {
                .binding = desc.binding,
                .resource =
                    KDGpu::StorageTexelBufferBinding{
                        .buffer = buffer->buffer(),
                        .format = toKDGpu(imageBinding->format),
                    },
                .arrayElement = arrayElement,
            });
        break;
    }

    case SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR: {
        inspect(Type::AccelerationStructure, desc.name);
        const auto binding = find(mBindings.accelerationStructures, desc.name);
        auto accelerationStructure = (binding
                ? static_cast<VKAccelerationStructure *>(
                      binding->accelerationStructure)
                : nullptr);
        if (!accelerationStructure)
            return MessageType::AccelerationStructureNotAssigned;

        const auto topLevelAs = accelerationStructure->prepare(context, scriptEngine);
        useBinding(binding->bindingItemId);
        mUsedItems += accelerationStructure->usedItems();
        if (!topLevelAs.isValid())
            return MessageType::AccelerationStructureNotAssigned;

        setBindGroupResource(desc.set,
            {
                .binding = desc.binding,
                .resource =
                    KDGpu::AccelerationStructureBinding{
                        .accelerationStructure = topLevelAs },
                .arrayElement = arrayElement,
            });
        break;
    }
    default:
        Q_ASSERT(!"descriptor type not handled");
        return MessageType::NotImplemented;
    }
    return MessageType::None;
}
