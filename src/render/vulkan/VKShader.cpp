#include "VKShader.h"
#include <optional>

namespace {
    KDGpu::ShaderStageFlagBits getStageFlags(Shader::ShaderType type)
    {
        using ST = Shader::ShaderType;
        using KD = KDGpu::ShaderStageFlagBits;
        switch (type) {
        case ST::Vertex:          return KD::VertexBit;
        case ST::Fragment:        return KD::FragmentBit;
        case ST::Geometry:        return KD::GeometryBit;
        case ST::TessControl:     return KD::TessellationControlBit;
        case ST::TessEvaluation:  return KD::TessellationEvaluationBit;
        case ST::Compute:         return KD::ComputeBit;
        case ST::Task:            return KD::TaskBit;
        case ST::Mesh:            return KD::MeshBit;
        case ST::RayGeneration:   return KD::RaygenBit;
        case ST::RayAnyHit:       return KD::AnyHitBit;
        case ST::RayClosestHit:   return KD::ClosestHitBit;
        case ST::RayMiss:         return KD::MissBit;
        case ST::RayIntersection: return KD::IntersectionBit;
        case ST::RayCallable:     return KD::CallableBit;
        case ST::Includable:      break;
        }
        Q_UNREACHABLE();
        return {};
    }

    std::optional<MessageType> checkShaderTypeSupport(Shader::ShaderType type,
        const KDGpu::Device &device)
    {
        const auto &features = device.adapter()->features();
        switch (type) {
        case Shader::ShaderType::Task:
        case Shader::ShaderType::Mesh:
            if (!features.meshShader)
                return MessageType::MeshShadersNotAvailable;
            break;

        case Shader::ShaderType::RayGeneration:
        case Shader::ShaderType::RayIntersection:
        case Shader::ShaderType::RayAnyHit:
        case Shader::ShaderType::RayClosestHit:
        case Shader::ShaderType::RayMiss:
        case Shader::ShaderType::RayCallable:
            if (!features.rayTracingPipeline)
                return MessageType::RayTracingNotAvailable;
            break;

        default: break;
        }
        return {};
    }
} // namespace

VKShader::VKShader(Shader::ShaderType type,
    const QList<const Shader *> &shaders, const Session &session)
    : ShaderBase(type, shaders, session)
{
}

bool VKShader::create(KDGpu::Device &device, const Spirv &spirv)
{
    if (auto messageType = checkShaderTypeSupport(mType, device)) {
        mMessages.insert(mItemId, *messageType);
        return false;
    }

    auto errorMessage = QString();
    if (!ShaderCompiler::validateSpirv(mSession, spirv, errorMessage)) {
        mMessages.insert(mItemId, MessageType::ShaderError, errorMessage);
        return false;
    }

    mReflection = Reflection(spirv);
    if (!mReflection)
        return false;

    const auto &features = device.adapter()->features();
    for (const auto &cap : std::span(mReflection->capabilities,
             mReflection->capability_count)) {
        if (cap.value == SpvCapabilityRuntimeDescriptorArray
            && !features.runtimeBindGroupArray) {
            mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                "Runtime descriptor arrays");
            return false;
        }
        if (cap.value == SpvCapabilitySampledImageArrayNonUniformIndexing
            && !features.shaderSampledImageArrayNonUniformIndexing) {
            mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                "Non-uniform sampled image indexing");
            return false;
        }
        if (cap.value == SpvCapabilityStorageBufferArrayNonUniformIndexing
            && !features.shaderStorageBufferArrayNonUniformIndexing) {
            mMessages.insert(mItemId, MessageType::FeatureNotSupported,
                "Non-uniform storage buffer indexing");
            return false;
        }
    }

    mShaderModule = device.createShaderModule(spirv);
    return mShaderModule.isValid();
}

KDGpu::ShaderStage VKShader::getShaderStage() const
{
    const auto entryPoint =
        (mSession.shaderCompiler == Session::ShaderCompiler::Slang
                ? QStringLiteral("main")
                : mEntryPoint);
    return KDGpu::ShaderStage{
        .shaderModule = mShaderModule,
        .stage = getStageFlags(mType),
        .entryPoint = entryPoint.toStdString(),
    };
}

QStringList VKShader::preprocessorDefinitions() const
{
    auto definitions = ShaderBase::preprocessorDefinitions();
    definitions.append("GPUPAD_VULKAN 1");
    return definitions;
}
