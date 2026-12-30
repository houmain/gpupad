
#include "Reflection.h"
#include "JSON.h"

namespace {
    struct TypeDesc
    {
        const char *prefix;
        const char *single;
        const char *dims;
    };

    const char *getStageName(SpvReflectShaderStageFlagBits stage)
    {
        switch (stage) {
        case SPV_REFLECT_SHADER_STAGE_VERTEX_BIT: return "Vertex";
        case SPV_REFLECT_SHADER_STAGE_TESSELLATION_CONTROL_BIT:
            return "TessControl";
        case SPV_REFLECT_SHADER_STAGE_TESSELLATION_EVALUATION_BIT:
            return "TessEvaluation";
        case SPV_REFLECT_SHADER_STAGE_GEOMETRY_BIT:    return "Geometry";
        case SPV_REFLECT_SHADER_STAGE_FRAGMENT_BIT:    return "Fragment";
        case SPV_REFLECT_SHADER_STAGE_COMPUTE_BIT:     return "Compute";
        case SPV_REFLECT_SHADER_STAGE_TASK_BIT_EXT:    return "Task";
        case SPV_REFLECT_SHADER_STAGE_MESH_BIT_EXT:    return "Mesh";
        case SPV_REFLECT_SHADER_STAGE_RAYGEN_BIT_KHR:  return "RayGeneration";
        case SPV_REFLECT_SHADER_STAGE_ANY_HIT_BIT_KHR: return "RayAnyHit";
        case SPV_REFLECT_SHADER_STAGE_CLOSEST_HIT_BIT_KHR:
            return "RayClosestHit";
        case SPV_REFLECT_SHADER_STAGE_MISS_BIT_KHR: return "RayMiss";
        case SPV_REFLECT_SHADER_STAGE_INTERSECTION_BIT_KHR:
            return "RayIntersection";
        case SPV_REFLECT_SHADER_STAGE_CALLABLE_BIT_KHR: return "RayCallable";
        }
        return nullptr;
    }

    const char *getImageDims(const SpvReflectTypeDescription &type)
    {
        if (type.traits.image.ms) {
            if (type.traits.image.arrayed) {
                switch (type.traits.image.dim) {
                case SpvDim2D: return "2DMSArray";
                default:       break;
                }
            } else {
                switch (type.traits.image.dim) {
                case SpvDim2D: return "2DMS";
                default:       break;
                }
            }
        }
        if (type.traits.image.arrayed) {
            switch (type.traits.image.dim) {
            case SpvDim1D:   return "1DArray";
            case SpvDim2D:   return "2DArray";
            case SpvDimCube: return "CubeArray";
            default:         break;
            }
        } else {
            switch (type.traits.image.dim) {
            case SpvDim1D:     return "1D";
            case SpvDim2D:     return "2D";
            case SpvDim3D:     return "3D";
            case SpvDimCube:   return "Cube";
            case SpvDimRect:   return "Rect";
            case SpvDimBuffer: return "Buffer";
            default:           break;
            }
        }
        Q_ASSERT(!"unhandled dimensions");
        return "";
    }

    const char *getImageFormat(const SpvReflectTypeDescription &type)
    {
        switch (type.traits.image.image_format) {
        case SpvImageFormatUnknown:
        case SpvImageFormatMax:          break;
        case SpvImageFormatRgba32f:      return "rgba32f";
        case SpvImageFormatRgba16f:      return "rgba16f";
        case SpvImageFormatR32f:         return "r32f";
        case SpvImageFormatRgba8:        return "rgba8";
        case SpvImageFormatRgba8Snorm:   return "rgba8snorm";
        case SpvImageFormatRg32f:        return "rg32f";
        case SpvImageFormatRg16f:        return "rg16f";
        case SpvImageFormatR11fG11fB10f: return "r11fg11fb10f";
        case SpvImageFormatR16f:         return "r16f";
        case SpvImageFormatRgba16:       return "rgba16";
        case SpvImageFormatRgb10A2:      return "rgb10a2";
        case SpvImageFormatRg16:         return "rg16";
        case SpvImageFormatRg8:          return "rg8";
        case SpvImageFormatR16:          return "r16";
        case SpvImageFormatR8:           return "r8";
        case SpvImageFormatRgba16Snorm:  return "rgba16snorm";
        case SpvImageFormatRg16Snorm:    return "rg16snorm";
        case SpvImageFormatRg8Snorm:     return "rg8snorm";
        case SpvImageFormatR16Snorm:     return "r16snorm";
        case SpvImageFormatR8Snorm:      return "r8snorm";
        case SpvImageFormatRgba32i:      return "rgba32i";
        case SpvImageFormatRgba16i:      return "rgba16i";
        case SpvImageFormatRgba8i:       return "rgba8i";
        case SpvImageFormatR32i:         return "r32i";
        case SpvImageFormatRg32i:        return "rg32i";
        case SpvImageFormatRg16i:        return "rg16i";
        case SpvImageFormatRg8i:         return "rg8i";
        case SpvImageFormatR16i:         return "r16i";
        case SpvImageFormatR8i:          return "r8i";
        case SpvImageFormatRgba32ui:     return "rgba32ui";
        case SpvImageFormatRgba16ui:     return "rgba16ui";
        case SpvImageFormatRgba8ui:      return "rgba8ui";
        case SpvImageFormatR32ui:        return "r32ui";
        case SpvImageFormatRgb10a2ui:    return "rgb10a2ui";
        case SpvImageFormatRg32ui:       return "rg32ui";
        case SpvImageFormatRg16ui:       return "rg16ui";
        case SpvImageFormatRg8ui:        return "rg8ui";
        case SpvImageFormatR16ui:        return "r16ui";
        case SpvImageFormatR8ui:         return "r8ui";
        case SpvImageFormatR64ui:        return "r64ui";
        case SpvImageFormatR64i:         return "r64i";
        }
        return nullptr;
    }

    const char *getVectorMatrixDims(const SpvReflectTypeDescription &type)
    {
        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_MATRIX) {
            switch (type.traits.numeric.matrix.column_count) {
            case 2:
                switch (type.traits.numeric.matrix.row_count) {
                case 2: return "2";
                case 3: return "2x3";
                case 4: return "2x4";
                }
            case 3:
                switch (type.traits.numeric.matrix.row_count) {
                case 2: return "3x2";
                case 3: return "3";
                case 4: return "3x4";
                }
            case 4:
                switch (type.traits.numeric.matrix.row_count) {
                case 2: return "4x2";
                case 3: return "4x3";
                case 4: return "4";
                }
            }
        }
        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_VECTOR)
            switch (type.traits.numeric.vector.component_count) {
            case 1: return "1";
            case 2: return "2";
            case 3: return "3";
            case 4: return "4";
            }
        return "";
    }

    TypeDesc getTypeDesc(const SpvReflectTypeDescription &type)
    {
        if (type.type_flags
            & (SPV_REFLECT_TYPE_FLAG_EXTERNAL_SAMPLED_IMAGE
                | SPV_REFLECT_TYPE_FLAG_EXTERNAL_IMAGE
                | SPV_REFLECT_TYPE_FLAG_EXTERNAL_SAMPLER)) {
            const auto dims = getImageDims(type);
            if (type.type_flags & SPV_REFLECT_TYPE_FLAG_FLOAT)
                return { "", "", dims };
            if (type.traits.numeric.scalar.signedness == 0)
                return { "u", "", dims };
            return { "i", "", dims };
        }

        const auto dims = getVectorMatrixDims(type);
        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_BOOL)
            return { "b", "bool", dims };

        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_INT) {
            if (type.traits.numeric.scalar.signedness == 0)
                return { "u", "uint", dims };
            return { "i", "int", dims };
        }
        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_FLOAT) {
            if (type.traits.numeric.scalar.width == 64)
                return { "d", "double", dims };
            return { "", "float", dims };
        }
        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_EXTERNAL_MASK)
            return { "", "", "" };

        Q_ASSERT(!"unhandled type");
        return { "", "", "" };
    }

    QString getItemTypeName(const SpvReflectTypeDescription &type)
    {
        const auto [prefix, single, dims] = getTypeDesc(type);
        const auto kind = [&]() -> const char * {
            if (type.type_flags & SPV_REFLECT_TYPE_FLAG_EXTERNAL_SAMPLED_IMAGE)
                return "sampler";
            if (type.type_flags & SPV_REFLECT_TYPE_FLAG_EXTERNAL_SAMPLER)
                return "sampler";
            if (type.type_flags & SPV_REFLECT_TYPE_FLAG_EXTERNAL_IMAGE)
                return "image";
            if (type.type_flags & SPV_REFLECT_TYPE_FLAG_MATRIX)
                return "mat";
            if (type.type_flags & SPV_REFLECT_TYPE_FLAG_VECTOR)
                return "vec";
            return nullptr;
        }();
        if (!kind)
            return single;
        return QStringLiteral("%1%2%3").arg(prefix).arg(kind).arg(dims);
    }

    JsonObject getJson(const SpvReflectBlockVariable &variable,
        bool isUniform = false);

    JsonArray getMembersJson(const SpvReflectBlockVariable &variable,
        bool isUniform = false)
    {
        auto json = JsonArray();
        for (auto i = 0u; i < variable.member_count; ++i) {
            const auto &member = variable.members[i];
            auto jsonMember = getJson(member, isUniform);
            json.push_back(jsonMember);
        }
        return json;
    }

    JsonObject getJson(const SpvReflectTypeDescription &type)
    {
        auto json = JsonObject();
        if (type.struct_member_name)
            json["name"] = type.struct_member_name;
        if (type.type_flags
            & (SPV_REFLECT_TYPE_FLAG_STRUCT
                | SPV_REFLECT_TYPE_FLAG_EXTERNAL_BLOCK)) {
            json["type"] = type.type_name;
        } else {
            Q_ASSERT(!type.member_count || type.traits.numeric.matrix.column_count);
            if (auto typeName = getItemTypeName(type); !typeName.isEmpty())
                json["type"] = typeName;
            if (auto imageFormat = getImageFormat(type))
                json["imageFormat"] = imageFormat;
        }

        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_ARRAY) {
            auto array = JsonArray();
            for (auto i = 0u; i < type.traits.array.dims_count; ++i)
                array.push_back(static_cast<int>(type.traits.array.dims[i]));
            json["array"] = array;
            json["arrayStride"] = static_cast<int>(type.traits.array.stride);
        }
        return json;
    }

    JsonArray getMembersJson(const SpvReflectTypeDescription &type)
    {
        auto json = JsonArray();
        for (auto i = 0u; i < type.member_count; ++i) {
            const auto &member = type.members[i];
            auto jsonMember = getJson(member);
            json.push_back(jsonMember);
        }
        return json;
    }

    JsonObject getJson(const SpvReflectBlockVariable &variable, bool isUniform)
    {
        auto json = getJson(*variable.type_description);
        if (variable.name)
            json["name"] = variable.name;
        if (!isUniform) {
            json["offset"] = static_cast<int>(variable.offset);
            json["size"] = static_cast<int>(variable.size);
        }
        const auto &type = *variable.type_description;
        if (type.type_flags
            & (SPV_REFLECT_TYPE_FLAG_STRUCT
                | SPV_REFLECT_TYPE_FLAG_EXTERNAL_BLOCK))
            json["members"] = getMembersJson(variable);
        return json;
    }

    JsonObject getJson(const SpvReflectInterfaceVariable &variable)
    {
        auto json = JsonObject();
        const auto &type = *variable.type_description;
        if (variable.name)
            json["name"] = variable.name;
        json["type"] = getItemTypeName(type);
        if (type.type_flags & SPV_REFLECT_TYPE_FLAG_STRUCT)
            json["members"] = getMembersJson(type);
        if (variable.semantic)
            json["semantic"] = variable.semantic;
        if (auto location = static_cast<int>(variable.location); location >= 0)
            json["location"] = location;
        if (variable.decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN)
            json["builtin"] = true;
        return json;
    }

    JsonObject getJson(const SpvReflectDescriptorBinding &binding)
    {
        auto json = binding.block.type_description
            ? getJson(binding.block)
            : getJson(*binding.type_description);
        if (binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE
            || binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER)
            json["type"] = getReflectionType(binding);
        if (binding.name && *binding.name)
            json["name"] = binding.name;
        if (!static_cast<bool>(binding.accessed))
            json["unused"] = true;
        json["binding"] = static_cast<int>(binding.binding);
        if (binding.set > 0)
            json["set"] = static_cast<int>(binding.set);
        return json;
    }

    JsonObject getJson(const SpvReflectShaderModule &module)
    {
        auto json = JsonObject();
        json["stage"] = getStageName(module.shader_stage);

        auto jsonInputs = JsonArray();
        for (auto i = 0u; i < module.input_variable_count; ++i)
            if (const auto input = module.input_variables[i])
                if (!isBuiltIn(*input))
                    jsonInputs.push_back(getJson(*input));
        if (!jsonInputs.empty())
            json["inputs"] = jsonInputs;

        auto jsonOutputs = JsonArray();
        for (auto i = 0u; i < module.output_variable_count; ++i)
            if (const auto output = module.output_variables[i])
                if (!isBuiltIn(*output))
                    jsonOutputs.push_back(getJson(*output));
        if (!jsonOutputs.empty())
            json["outputs"] = jsonOutputs;

        auto jsonUniforms = JsonArray();
        auto jsonBuffers = JsonArray();
        auto jsonAccelerationStructures = JsonArray();
        for (auto i = 0u; i < module.descriptor_binding_count; ++i)
            if (const auto &binding = module.descriptor_bindings[i]; true) {
                switch (binding.descriptor_type) {
                case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER:
                case SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER:
                case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
                case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE:
                    jsonUniforms.push_back(getJson(binding));
                    break;

                case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER:
                case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
                case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER:
                case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
                    if (isGlobalUniformBlockName(
                            binding.type_description->type_name)) {
                        for (const auto &member :
                            getMembersJson(binding.block, true))
                            jsonUniforms.push_back(member);
                    } else {
                        jsonBuffers.push_back(getJson(binding));
                    }
                    break;

                case SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR:
                    jsonAccelerationStructures.push_back(getJson(binding));
                    break;

                default: Q_ASSERT(!"not handled descriptor type");
                }
            }
        if (!jsonUniforms.empty())
            json["uniforms"] = jsonUniforms;
        if (!jsonBuffers.empty())
            json["buffers"] = jsonBuffers;
        if (!jsonAccelerationStructures.empty())
            json["accelerationStructures"] = jsonAccelerationStructures;
        return json;
    }

} // namespace

QString getReflectionStage(const Reflection &reflection)
{
    return QString::fromLatin1(getStageName(reflection->shader_stage));
}

QString getReflectionType(const SpvReflectDescriptorBinding &binding)
{
    if (binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER)
        return QStringLiteral("sampler");
    if (binding.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE) {
        const auto type = getTypeDesc(*binding.type_description);
        return QStringLiteral("%1texture%2").arg(type.prefix, type.dims);
    }
    return getItemTypeName(*binding.type_description);
}

QString getReflectionType(const SpvReflectTypeDescription &type)
{
    return getItemTypeName(type);
}

QString getJsonString(const Reflection &reflection)
{
    if (!reflection)
        return {};
    return serializeJson(getJson(*reflection));
}
