#include "Item.h"
#include "ItemEnums.h"
#include <QMetaEnum>
#include <cstdint>
#include <limits>

QString getItemTypeName(Item::Type type)
{
    return QMetaEnum::fromType<Item::Type>().valueToKey(static_cast<int>(type));
}

Item::Type getItemTypeByName(const QString &name, bool *ok)
{
    const auto metaType = QMetaEnum::fromType<ItemEnums::ItemType>();
    const auto index = metaType.keyToValue(qUtf8Printable(name));
    if (ok)
        *ok = (index >= 0);
    return (index < 0 ? Item::Type::Group : static_cast<Item::Type>(index));
}

int getDataTypeSize(Field::DataType dataType)
{
    switch (dataType) {
    case Field::DataType::Int8:   return 1;
    case Field::DataType::Int16:  return 2;
    case Field::DataType::Int32:  return 4;
    case Field::DataType::Int64:  return 8;
    case Field::DataType::Uint8:  return 1;
    case Field::DataType::Uint16: return 2;
    case Field::DataType::Uint32: return 4;
    case Field::DataType::Uint64: return 8;
    case Field::DataType::Float:  return 4;
    case Field::DataType::Double: return 8;
    }
    return 0;
}

int getFieldSize(const Field &field)
{
    return getDataTypeSize(field.dataType);
}

int getFieldEndOffset(const Field &field, int offset)
{
    const auto size = qint64(field.count) * getFieldSize(field);
    const auto end = offset + size + field.padding;
    if (size <= 0 || field.padding < 0 || end > std::numeric_limits<int>::max())
        return 0;
    return static_cast<int>(end);
}

namespace {
    int rowOffset(const Block &block, const Field *stop)
    {
        auto offset = 0;
        for (const auto *item : block.items) {
            if (item == stop)
                break;
            offset = getFieldEndOffset(*castItem<Field>(item), offset);
            if (!offset)
                break;
        }
        return offset;
    }
} // namespace

int getFieldRowOffset(const Field &field)
{
    return rowOffset(*castItem<Block>(field.parent), &field);
}

int getBlockStride(const Block &block)
{
    return rowOffset(block, nullptr);
}

int CallKind::indirectCommandSize() const
{
    if (!indirect)
        return 0;
    if (draw && !mesh)
        return (indexed ? 5 : 4) * sizeof(uint32_t);
    return 3 * sizeof(uint32_t);
}

bool isBlendingEnabled(const Attachment &attachment)
{
    using BE = Attachment::BlendEquation;
    using BF = Attachment::BlendFactor;
    return attachment.blendColorEq != BE::Add
        || attachment.blendColorSource != BF::One
        || attachment.blendColorDest != BF::Zero
        || attachment.blendAlphaEq != BE::Add
        || attachment.blendAlphaSource != BF::One
        || attachment.blendAlphaDest != BF::Zero;
}

TextureKind getKind(Texture::Target target, Texture::Format format)
{
    auto kind = TextureKind{ };

    switch (target) {
    case Texture::Target::Target1D:
    case Texture::Target::Target1DArray: kind.dimensions = 1; break;
    case Texture::Target::Target3D:      kind.dimensions = 3; break;
    default:                             kind.dimensions = 2;
    }

    switch (target) {
    case Texture::Target::Target1DArray:
    case Texture::Target::Target2DArray:
    case Texture::Target::TargetCubeMapArray:
    case Texture::Target::Target2DMultisampleArray: kind.array = true; break;
    default:                                        break;
    }

    switch (target) {
    case Texture::Target::TargetCubeMap:
    case Texture::Target::TargetCubeMapArray: kind.cubeMap = true; break;
    default:                                  break;
    }

    switch (format) {
    case Texture::Format::D16:
    case Texture::Format::D24:
    case Texture::Format::D32:
    case Texture::Format::D32F:      kind.depth = true; break;
    case Texture::Format::D24S8:
    case Texture::Format::D32FS8X24: kind.depth = kind.stencil = true; break;
    case Texture::Format::S8:        kind.stencil = true; break;
    default:                         kind.color = true;
    }
    return kind;
}

TextureKind getKind(const Texture &texture)
{
    return getKind(texture.target, texture.format);
}

void ResolvedCallResources::apply(const CallResources &resources, ItemId source)
{
    apply({ resources, { source, source, source, source } });
}

void ResolvedCallResources::apply(const ResolvedCallResources &overrides)
{
    for (auto field : { &CallResources::programId, &CallResources::targetId,
             &CallResources::vertexStreamId, &CallResources::indexBufferBlockId })
        if (overrides.values.*field) {
            values.*field = overrides.values.*field;
            sources.*field = overrides.sources.*field;
        }
}

CallKind getKind(const Call &call, const CallResources &resources)
{
    auto kind = CallKind{ };

    switch (call.callType) {
    case Call::CallType::Copy:
    case Call::CallType::Swap: kind.resource = kind.fromResource = true; break;
    case Call::CallType::Clear:
    case Call::CallType::GenerateMipmaps:
    case Call::CallType::AdvanceHistory: kind.resource = true; break;
    case Call::CallType::Invoke:       kind.invoke = true; break;
    case Call::CallType::Draw:
    case Call::CallType::DrawIndirect:
        kind.draw = true;
        kind.indirect = call.callType == Call::CallType::DrawIndirect;
        kind.indexed = resources.indexBufferBlockId != 0;
        break;
    case Call::CallType::DrawMeshTasks: kind.draw = kind.mesh = true; break;
    case Call::CallType::DrawMeshTasksIndirect:
        kind.draw = kind.mesh = kind.indirect = true;
        break;
    case Call::CallType::Compute: kind.compute = true; break;
    case Call::CallType::ComputeIndirect:
        kind.compute = kind.indirect = true;
        break;
    case Call::CallType::ComputeSound: kind.compute = kind.sound = true; break;
    case Call::CallType::TraceRays:    kind.trace = true; break;
    case Call::CallType::TraceRaysIndirect:
        kind.trace = kind.indirect = true;
        break;
    default:                           break;
    }

    if (call.primitiveType == Call::PrimitiveType::Patches)
        kind.patches = true;

    return kind;
}

bool callTypeSupportsShaderType(Call::CallType callType,
    Shader::ShaderType shaderType)
{
    if (shaderType == Shader::ShaderType::Includable)
        return true;

    switch (callType) {
    case Call::CallType::Draw:
    case Call::CallType::DrawIndirect:
        switch (shaderType) {
        case Shader::ShaderType::Vertex:
        case Shader::ShaderType::Fragment:
        case Shader::ShaderType::Geometry:
        case Shader::ShaderType::TessControl:
        case Shader::ShaderType::TessEvaluation: return true;
        default:                                 return false;
        }
    case Call::CallType::DrawMeshTasks:
    case Call::CallType::DrawMeshTasksIndirect:
        switch (shaderType) {
        case Shader::ShaderType::Task:
        case Shader::ShaderType::Mesh:
        case Shader::ShaderType::Fragment: return true;
        default:                           return false;
        }
    case Call::CallType::Compute:
    case Call::CallType::ComputeIndirect:
    case Call::CallType::ComputeSound:
        return (shaderType == Shader::ShaderType::Compute);

    case Call::CallType::TraceRays:
    case Call::CallType::TraceRaysIndirect:
        return isRayTracingShaderType(shaderType);
    default:                        return false;
    }
}

bool shouldExecute(Call::ExecuteOn executeOn, EvaluationType evaluationType)
{
    switch (executeOn) {
    case Call::ExecuteOn::ResetEvaluation:
        return (evaluationType == EvaluationType::Reset);

    case Call::ExecuteOn::ManualEvaluation:
        return (evaluationType == EvaluationType::Reset
            || evaluationType == EvaluationType::Manual);

    case Call::ExecuteOn::EveryEvaluation: break;
    }
    return true;
}

bool isAudioSource(Texture::SourceType sourceType)
{
    return (sourceType == Texture::SourceType::AudioSpectrum
        || sourceType == Texture::SourceType::AudioSamples);
}

bool initializeTextureSource(Texture &texture)
{
    switch (texture.sourceType) {
    case Texture::SourceType::NoSource: return false;
    case Texture::SourceType::Video:
        texture.target = Texture::Target::Target2D;
        texture.format = Texture::Format::RGBA8_UNorm;
        break;
    case Texture::SourceType::AudioSpectrum:
    case Texture::SourceType::AudioSamples:
        texture.target = Texture::Target::Target1D;
        texture.format =
            (texture.sourceType == Texture::SourceType::AudioSpectrum
                    ? Texture::Format::R32F
                    : Texture::Format::RG32F);
        texture.height = "1";
        break;
    }
    texture.depth = "1";
    texture.layers = "1";
    texture.samples = 1;
    return true;
}

bool shaderCompilerHasSetting(const Session &session,
    Session::ShaderCompilerSetting setting)
{
    return shaderCompilerHasSetting(session.shaderCompiler, session.renderer,
        setting);
}

bool shaderCompilerHasSetting(Session::ShaderCompiler compiler,
    Session::Renderer renderer, Session::ShaderCompilerSetting setting)
{
    using SC = Session::ShaderCompiler;
    using R = Session::Renderer;
    using SCS = Session::ShaderCompilerSetting;
    switch (setting) {
    case SCS::COUNT:               break;
    case SCS::spirvVersion:        return (compiler == SC::glslang);
    case SCS::autoMapBindings:     return (compiler == SC::glslang);
    case SCS::autoMapLocations:    return (compiler == SC::glslang);
    case SCS::autoSampledTextures: return (compiler == SC::glslang);
    case SCS::shaderModel:
        return (compiler == SC::DXC || compiler == SC::D3DCompiler);
    case SCS::vulkanRulesRelaxed:
        return (compiler == SC::glslang && renderer != R::OpenGL);
    }
    return false;
}

QVariant getShaderCompilerSetting(const Session &session,
    Session::ShaderCompilerSetting setting)
{
    const auto metaEnum = QMetaEnum::fromType<Session::ShaderCompilerSetting>();
    const auto column = static_cast<int>(setting);
    return session.shaderCompilerSettings[metaEnum.key(column)];
}

void setShaderCompilerSetting(Session &session,
    Session::ShaderCompilerSetting setting, QVariant value)
{
    const auto metaEnum = QMetaEnum::fromType<Session::ShaderCompilerSetting>();
    const auto column = static_cast<int>(setting);
    session.shaderCompilerSettings[metaEnum.key(column)] = value;
}
