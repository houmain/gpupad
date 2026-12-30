
#include "D3DShader.h"
#include <algorithm>

namespace {
    uint32_t getTypeSize(D3D_SHADER_VARIABLE_TYPE type)
    {
        switch (type) {
        case D3D_SVT_BOOL:
        case D3D_SVT_INT:
        case D3D_SVT_FLOAT:
        case D3D_SVT_UINT:    return 4;
        case D3D_SVT_UINT8:   return 1;
        case D3D_SVT_INT16:
        case D3D_SVT_UINT16:
        case D3D_SVT_FLOAT16: return 2;
        case D3D_SVT_INT64:
        case D3D_SVT_UINT64:  return 8;
        default:              Q_ASSERT(!"not handled type");
        }
        return 0;
    }

    uint32_t getTypeSize(D3D12_SHADER_TYPE_DESC typeDesc)
    {
        const auto scalar = getTypeSize(typeDesc.Type);
        if (typeDesc.Class == D3D_SVC_MATRIX_ROWS)
            return (typeDesc.Rows - 1) * 16 + typeDesc.Columns * scalar;
        if (typeDesc.Class == D3D_SVC_MATRIX_COLUMNS)
            return (typeDesc.Columns - 1) * 16 + typeDesc.Rows * scalar;
        return scalar * typeDesc.Rows * typeDesc.Columns;
    }

    SpvReflectTypeFlags getTypeFlags(const D3D12_SHADER_TYPE_DESC &typeDesc)
    {
        auto typeFlags = SpvReflectTypeFlags{ };
        switch (typeDesc.Class) {
        case D3D_SVC_VECTOR: typeFlags |= SPV_REFLECT_TYPE_FLAG_VECTOR; break;
        case D3D_SVC_MATRIX_ROWS:
            typeFlags |= SPV_REFLECT_TYPE_FLAG_MATRIX;
            break;
        case D3D_SVC_MATRIX_COLUMNS:
            typeFlags |= SPV_REFLECT_TYPE_FLAG_MATRIX;
            break;
        case D3D_SVC_STRUCT: typeFlags |= SPV_REFLECT_TYPE_FLAG_STRUCT; break;
        default:             break;
        }

        switch (typeDesc.Type) {
        case D3D_SVT_VOID:   typeFlags |= SPV_REFLECT_TYPE_FLAG_VOID; break;
        case D3D_SVT_BOOL:   typeFlags |= SPV_REFLECT_TYPE_FLAG_BOOL; break;
        case D3D_SVT_INT:    typeFlags |= SPV_REFLECT_TYPE_FLAG_INT; break;
        case D3D_SVT_UINT:   typeFlags |= SPV_REFLECT_TYPE_FLAG_INT; break;
        case D3D_SVT_FLOAT:  typeFlags |= SPV_REFLECT_TYPE_FLAG_FLOAT; break;
        case D3D_SVC_STRUCT:
        default:             break;
        }

        if (typeDesc.Elements > 0)
            typeFlags |= SPV_REFLECT_TYPE_FLAG_ARRAY;

        return typeFlags;
    }

    SpvReflectNumericTraits getNumericTraits(
        const D3D12_SHADER_TYPE_DESC &typeDesc)
    {
        auto numeric = SpvReflectNumericTraits{ };
        switch (typeDesc.Type) {
        case D3D_SVT_VOID:    break;
        case D3D_SVT_INT16:
        case D3D_SVT_UINT16:
        case D3D_SVT_FLOAT16: numeric.scalar.width = 16; break;
        case D3D_SVT_BOOL:
        case D3D_SVT_INT:
        case D3D_SVT_FLOAT:
        case D3D_SVT_UINT:    numeric.scalar.width = 32; break;
        case D3D_SVT_INT64:
        case D3D_SVT_UINT64:
        case D3D_SVT_DOUBLE:  numeric.scalar.width = 64; break;
        default:              Q_ASSERT(!"not handled type"); break;
        }

        switch (typeDesc.Type) {
        case D3D_SVT_VOID:   break;
        case D3D_SVT_UINT:
        case D3D_SVT_UINT16:
        case D3D_SVT_UINT64: numeric.scalar.signedness = 0; break;
        default:             numeric.scalar.signedness = 1; break;
        }

        switch (typeDesc.Class) {
        case D3D_SVC_MATRIX_ROWS:
        case D3D_SVC_MATRIX_COLUMNS:
            numeric.matrix.row_count = typeDesc.Rows;
            numeric.matrix.column_count = typeDesc.Columns;
            numeric.matrix.stride = 16;
            break;

        case D3D_SVC_VECTOR:
            numeric.vector.component_count = typeDesc.Columns;
            break;

        default: break;
        }
        return numeric;
    }

    SpvReflectFormat getFormat(D3D_REGISTER_COMPONENT_TYPE componentType,
        int componentCount)
    {
        constexpr auto mask = [](int count, D3D_REGISTER_COMPONENT_TYPE type) {
            return static_cast<int>(type) * 1000 + count;
        };
        switch (mask(componentCount, componentType)) {
#define ADD(COUNT, TYPE, FORMAT)                     \
    case mask(COUNT, D3D_REGISTER_COMPONENT_##TYPE): \
        return SPV_REFLECT_FORMAT_##FORMAT;
            ADD(1, UINT16, R16_UINT)
            ADD(1, SINT16, R16_SINT)
            ADD(1, FLOAT16, R16_SFLOAT)
            ADD(2, UINT16, R16G16_UINT)
            ADD(2, SINT16, R16G16_SINT)
            ADD(2, FLOAT16, R16G16_SFLOAT)
            ADD(3, UINT16, R16G16B16_UINT)
            ADD(3, SINT16, R16G16B16_SINT)
            ADD(3, FLOAT16, R16G16B16_SFLOAT)
            ADD(4, UINT16, R16G16B16A16_UINT)
            ADD(4, SINT16, R16G16B16A16_SINT)
            ADD(4, FLOAT16, R16G16B16A16_SFLOAT)
            ADD(1, UINT32, R32_UINT)
            ADD(1, SINT32, R32_SINT)
            ADD(1, FLOAT32, R32_SFLOAT)
            ADD(2, UINT32, R32G32_UINT)
            ADD(2, SINT32, R32G32_SINT)
            ADD(2, FLOAT32, R32G32_SFLOAT)
            ADD(3, UINT32, R32G32B32_UINT)
            ADD(3, SINT32, R32G32B32_SINT)
            ADD(3, FLOAT32, R32G32B32_SFLOAT)
            ADD(4, UINT32, R32G32B32A32_UINT)
            ADD(4, SINT32, R32G32B32A32_SINT)
            ADD(4, FLOAT32, R32G32B32A32_SFLOAT)
            ADD(1, UINT64, R64_UINT)
            ADD(1, SINT64, R64_SINT)
            ADD(1, FLOAT64, R64_SFLOAT)
            ADD(2, UINT64, R64G64_UINT)
            ADD(2, SINT64, R64G64_SINT)
            ADD(2, FLOAT64, R64G64_SFLOAT)
            ADD(3, UINT64, R64G64B64_UINT)
            ADD(3, SINT64, R64G64B64_SINT)
            ADD(3, FLOAT64, R64G64B64_SFLOAT)
            ADD(4, UINT64, R64G64B64A64_UINT)
            ADD(4, SINT64, R64G64B64A64_SINT)
            ADD(4, FLOAT64, R64G64B64A64_SFLOAT)
#undef ADD
        }
        return SPV_REFLECT_FORMAT_UNDEFINED;
    }

    int getBuiltIn(D3D_NAME systemValueType)
    {
        if (systemValueType == D3D_NAME_UNDEFINED)
            return -1;
        // TODO:
        return systemValueType;
    }

    SpvReflectImageTraits getImageTraits(
        const D3D12_SHADER_INPUT_BIND_DESC &bindDesc)
    {
        const auto make = [&](SpvDim dim, bool arrayed = false, bool ms = false) {
            return SpvReflectImageTraits{
                .dim = dim,
                .arrayed = arrayed,
                .ms = ms,
                .sampled = bindDesc.Type == D3D_SIT_TEXTURE ? 1u : 2u,
                .image_format = SpvImageFormatUnknown,
            };
        };
        switch (bindDesc.Dimension) {
        case D3D_SRV_DIMENSION_BUFFER: return make(SpvDimBuffer);
        case D3D_SRV_DIMENSION_TEXTURE1D: return make(SpvDim1D);
        case D3D_SRV_DIMENSION_TEXTURE1DARRAY: return make(SpvDim1D, true);
        case D3D_SRV_DIMENSION_TEXTURE2D: return make(SpvDim2D);
        case D3D_SRV_DIMENSION_TEXTURE2DARRAY: return make(SpvDim2D, true);
        case D3D_SRV_DIMENSION_TEXTURE2DMS: return make(SpvDim2D, false, true);
        case D3D_SRV_DIMENSION_TEXTURE2DMSARRAY: return make(SpvDim2D, true, true);
        case D3D_SRV_DIMENSION_TEXTURE3D: return make(SpvDim3D);
        case D3D_SRV_DIMENSION_TEXTURECUBE: return make(SpvDimCube);
        case D3D_SRV_DIMENSION_TEXTURECUBEARRAY: return make(SpvDimCube, true);
        }
        Q_ASSERT(!"not handled");
        return { };
    }

    SpvReflectArrayTraits getArrayTraits(
        const D3D12_SHADER_INPUT_BIND_DESC &bindDesc)
    {
        auto array = SpvReflectArrayTraits{ };
        if (bindDesc.BindCount != 1) {
            array.dims_count = 1;
            array.dims[0] = bindDesc.BindCount;
        }
        return array;
    }

    SpvReflectDecorationFlags getDecorationFlags(
        const D3D12_SHADER_INPUT_BIND_DESC &bindDesc,
        const SpvReflectDescriptorBinding *spirvBinding)
    {
        switch (bindDesc.Type) {
        case D3D_SIT_STRUCTURED:
        case D3D_SIT_BYTEADDRESS: return SPV_REFLECT_DECORATION_NON_WRITABLE;
        default: break;
        }
        // UAV reflection loses the original shader's access qualifiers.
        if (!spirvBinding)
            return {};
        return spirvBinding->decoration_flags
            & (SPV_REFLECT_DECORATION_NON_READABLE | SPV_REFLECT_DECORATION_NON_WRITABLE);
    }

    SpvReflectDescriptorType getDescriptorType(
        const D3D12_SHADER_INPUT_BIND_DESC &bindDesc)
    {
        switch (bindDesc.Type) {
        case D3D_SIT_CBUFFER: return SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        case D3D_SIT_TBUFFER:
            return SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER;
        case D3D_SIT_SAMPLER: return SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER;
        case D3D_SIT_TEXTURE: return SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        case D3D_SIT_UAV_RWTYPED:
            return SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        case D3D_SIT_STRUCTURED:
        case D3D_SIT_UAV_RWSTRUCTURED:
        case D3D_SIT_BYTEADDRESS:
        case D3D_SIT_UAV_RWBYTEADDRESS:
        case D3D_SIT_UAV_APPEND_STRUCTURED:
        case D3D_SIT_UAV_CONSUME_STRUCTURED:
        case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
            return SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        case D3D_SIT_RTACCELERATIONSTRUCTURE:
            return SPV_REFLECT_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR;
        default: return SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        }
    }

    SpvReflectUserType getUserType(const D3D12_SHADER_INPUT_BIND_DESC &bindDesc)
    {
        switch (bindDesc.Type) {
        case D3D_SIT_CBUFFER:    return SPV_REFLECT_USER_TYPE_CBUFFER;
        case D3D_SIT_TBUFFER:    return SPV_REFLECT_USER_TYPE_TBUFFER;
        case D3D_SIT_STRUCTURED: return SPV_REFLECT_USER_TYPE_STRUCTURED_BUFFER;
        case D3D_SIT_UAV_RWSTRUCTURED:
        case D3D_SIT_UAV_RWSTRUCTURED_WITH_COUNTER:
            return SPV_REFLECT_USER_TYPE_RW_STRUCTURED_BUFFER;
        case D3D_SIT_BYTEADDRESS:
            return SPV_REFLECT_USER_TYPE_BYTE_ADDRESS_BUFFER;
        case D3D_SIT_UAV_RWBYTEADDRESS:
            return SPV_REFLECT_USER_TYPE_RW_BYTE_ADDRESS_BUFFER;
        case D3D_SIT_UAV_APPEND_STRUCTURED:
            return SPV_REFLECT_USER_TYPE_APPEND_STRUCTURED_BUFFER;
        case D3D_SIT_UAV_CONSUME_STRUCTURED:
            return SPV_REFLECT_USER_TYPE_CONSUME_STRUCTURED_BUFFER;
        case D3D_SIT_RTACCELERATIONSTRUCTURE:
            return SPV_REFLECT_USER_TYPE_RAYTRACING_ACCELERATION_STRUCTURE;
        default: return SPV_REFLECT_USER_TYPE_INVALID;
        }
    }

    SpvReflectTypeFlags getDescriptorTypeFlags(
        SpvReflectDescriptorType descriptorType)
    {
        switch (descriptorType) {
        case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER:
            return SPV_REFLECT_TYPE_FLAG_EXTERNAL_BLOCK;
        case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER:
            return SPV_REFLECT_TYPE_FLAG_EXTERNAL_SAMPLER;
        case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
            return SPV_REFLECT_TYPE_FLAG_EXTERNAL_SAMPLED_IMAGE;
        case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE:
            return SPV_REFLECT_TYPE_FLAG_EXTERNAL_IMAGE;
        default: return { };
        }
    }

    const SpvReflectDescriptorBinding *findSpirvDescriptorBinding(
        const Reflection &reflection, const char *name)
    {
        if (!reflection)
            return nullptr;

        if (isGlobalUniformBlockName(name))
            for (const auto &binding : reflection.descriptorBindings())
                if (binding.type_description
                    && isGlobalUniformBlockName(
                        binding.type_description->type_name))
                    return &binding;

        for (const auto &binding : reflection.descriptorBindings())
            if (binding.name && !std::strcmp(binding.name, name))
                return &binding;

        for (const auto &binding : reflection.descriptorBindings())
            if (binding.type_description && binding.type_description->type_name
                && !std::strcmp(binding.type_description->type_name, name))
                return &binding;

        if (name && name[0] == '_') {
            auto end = std::add_pointer_t<char>{ };
            const auto spirvId = std::strtoul(name + 1, &end, 10);
            if (end != name + 1 && *end == '\0')
                for (const auto &binding : reflection.descriptorBindings())
                    if (binding.spirv_id == spirvId)
                        return &binding;
        }
        return nullptr;
    }
} // namespace

Reflection generateSpirvReflection(Shader::ShaderType shaderType,
    const Reflection &spirvReflection, ID3D12ShaderReflection *reflection)
{
    using BlockVariable = Reflection::Builder::BlockVariable;
    using InterfaceVariable = Reflection::Builder::InterfaceVariable;
    using DescriptorBinding = Reflection::Builder::DescriptorBinding;

    auto builder = std::make_unique<Reflection::Builder>();
    builder->shaderStage = getShaderStage(shaderType);

    auto shaderDesc = D3D12_SHADER_DESC{ };
    reflection->GetDesc(&shaderDesc);

    const auto createInterfaceVariable =
        [](const D3D12_SIGNATURE_PARAMETER_DESC &paramDesc) {
            return InterfaceVariable{
                .semantic = (paramDesc.SemanticIndex == 0
                        ? paramDesc.SemanticName
                        : std::format("{}{}", paramDesc.SemanticName,
                              paramDesc.SemanticIndex)),
                .builtIn = getBuiltIn(paramDesc.SystemValueType),
                .format = getFormat(paramDesc.ComponentType,
                    std::popcount(paramDesc.Mask)),
                .location = paramDesc.Register,
            };
        };

    for (auto i = 0u; i < shaderDesc.InputParameters; ++i) {
        auto paramDesc = D3D12_SIGNATURE_PARAMETER_DESC{ };
        reflection->GetInputParameterDesc(i, &paramDesc);
        builder->inputs.push_back(createInterfaceVariable(paramDesc));
    }

    for (auto i = 0u; i < shaderDesc.OutputParameters; ++i) {
        auto paramDesc = D3D12_SIGNATURE_PARAMETER_DESC{ };
        reflection->GetOutputParameterDesc(i, &paramDesc);
        builder->outputs.push_back(createInterfaceVariable(paramDesc));
    }

    for (auto i = 0u; i < shaderDesc.BoundResources; ++i) {
        auto bindDesc = D3D12_SHADER_INPUT_BIND_DESC{ };
        reflection->GetResourceBindingDesc(i, &bindDesc);
        const auto array = getArrayTraits(bindDesc);
        switch (bindDesc.Type) {
        case D3D_SIT_CBUFFER: {
            const auto spirvBinding =
                findSpirvDescriptorBinding(spirvReflection, bindDesc.Name);
            auto cbuffer = reflection->GetConstantBufferByName(bindDesc.Name);
            auto cbufferDesc = D3D12_SHADER_BUFFER_DESC{ };
            cbuffer->GetDesc(&cbufferDesc);

            auto variables = std::vector<BlockVariable>();
            for (auto j = 0u; j < cbufferDesc.Variables; ++j) {
                auto var = cbuffer->GetVariableByIndex(j);
                auto varDesc = D3D12_SHADER_VARIABLE_DESC{ };
                var->GetDesc(&varDesc);

                auto varType = var->GetType();
                auto varTypeDesc = D3D12_SHADER_TYPE_DESC{ };
                varType->GetDesc(&varTypeDesc);

                const auto createTypeMembers =
                    [](const auto &createTypeMembers,
                        ID3D12ShaderReflectionType *type)
                    -> std::vector<BlockVariable> {
                    auto typeDesc = D3D12_SHADER_TYPE_DESC{ };
                    type->GetDesc(&typeDesc);

                    auto members = std::vector<BlockVariable>();
                    for (auto i = 0u; i < typeDesc.Members; ++i) {
                        auto memberType = type->GetMemberTypeByIndex(i);
                        auto memberTypeDesc = D3D12_SHADER_TYPE_DESC{ };
                        memberType->GetDesc(&memberTypeDesc);

                        // https://maraneshi.github.io/HLSL-ConstantBufferLayoutVisualizer/
                        auto subMembers =
                            createTypeMembers(createTypeMembers, memberType);
                        const auto elementSize = (!subMembers.empty()
                                ? subMembers.back().offset
                                    + subMembers.back().size
                                : getTypeSize(memberTypeDesc));
                        const auto arrayStride = (memberTypeDesc.Elements
                                ? alignUp(elementSize, 16)
                                : 0);

                        auto size = elementSize;
                        if (memberTypeDesc.Elements > 1)
                            size += arrayStride * (memberTypeDesc.Elements - 1);

                        auto& member = members.emplace_back(BlockVariable{
                            .name = "m" + std::to_string(i),
                            .offset = memberTypeDesc.Offset,
                            .size = size,
                            .typeName = memberTypeDesc.Name,
                            .typeFlags = getTypeFlags(memberTypeDesc),
                            .numeric = getNumericTraits(memberTypeDesc),
                            .array = {
                                .dims_count = (memberTypeDesc.Elements ? 1u : 0u),
                                .dims = { static_cast<uint32_t>(memberTypeDesc.Elements) },
                                .stride = arrayStride,
                            },
                            .members = std::move(subMembers),
                        });
                    }
                    return members;
                };

                auto members = createTypeMembers(createTypeMembers, varType);
                const auto isUserType = (varTypeDesc.Type == D3D_SVT_VOID);
                auto& variable = variables.emplace_back(BlockVariable{
                    .name = varDesc.Name,
                    .offset = varDesc.StartOffset,
                    .size = varDesc.Size,
                    .typeName = (isUserType ? varTypeDesc.Name : ""),
                    .typeFlags = getTypeFlags(varTypeDesc),
                    .numeric = getNumericTraits(varTypeDesc),
                    .array = {
                        .dims_count = (varTypeDesc.Elements ? 1u : 0u),
                        .dims = { static_cast<uint32_t>(varTypeDesc.Elements) },
                        .stride = (varTypeDesc.Elements
                            ? alignUp(varDesc.Size, 16) / varTypeDesc.Elements : 0),
                    },
                    .members = std::move(members)
                });
            }

            // ConstantBuffer
            auto blockArray = SpvReflectArrayTraits{ };
            if (variables.size() == 1 && !variables.front().members.empty()) {
                auto first = std::move(variables.front());
                blockArray = first.array;
                variables = std::move(first.members);
            }

            // Recover the original names and shapes while keeping D3D byte strides.
            const auto fixupMember =
                [](const auto &fixupMember, BlockVariable &variable,
                    const SpvReflectBlockVariable &original) -> void {
                variable.name = original.type_description->struct_member_name;
                if (variable.typeFlags & SPV_REFLECT_TYPE_FLAG_MATRIX) {
                    variable.decorationFlags = original.decoration_flags;
                    auto &matrix = variable.numeric.matrix;
                    matrix.row_count = original.numeric.matrix.row_count;
                    matrix.column_count = original.numeric.matrix.column_count;
                }
                const auto &array = original.array;
                if (array.dims_count > 1 && variable.array.dims_count == 1) {
                    auto count = 1u;
                    for (auto i = 0u; i < array.dims_count; ++i)
                        count *= array.dims[i];
                    if (count == variable.array.dims[0]) {
                        variable.array.dims_count = array.dims_count;
                        std::copy_n(array.dims, array.dims_count, variable.array.dims);
                    }
                }
                for (auto i = 0u; i < variable.members.size(); ++i)
                    if (i < original.member_count)
                        fixupMember(fixupMember, variable.members[i],
                            original.members[i]);
            };
            if (spirvBinding)
                for (auto i = 0u; i < variables.size(); ++i)
                    if (i < spirvBinding->block.member_count)
                        fixupMember(fixupMember, variables[i],
                            spirvBinding->block.members[i]);

            builder->descriptorsBindings.push_back(DescriptorBinding{
                .descriptorType = SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                .typeFlags = SPV_REFLECT_TYPE_FLAG_EXTERNAL_BLOCK |
                    (blockArray.dims_count > 0 || array.dims_count > 0
                            ? SPV_REFLECT_TYPE_FLAG_ARRAY
                            : 0u),
                .name = cbufferDesc.Name,
                .typeName = cbufferDesc.Name,
                .array = array,
                .userType = getUserType(bindDesc),
                .block = {
                    .size = cbufferDesc.Size,
                    .array = blockArray,
                    .members = std::move(variables),
                },
                .binding = bindDesc.BindPoint,
                .set = bindDesc.Space,
                .count = bindDesc.BindCount,
            });
        } break;

        default: {
            const auto descriptorType = getDescriptorType(bindDesc);
            const auto spirvBinding =
                findSpirvDescriptorBinding(spirvReflection, bindDesc.Name);
            const auto mappedTypeName = (spirvBinding && spirvBinding->name
                        && std::strcmp(spirvBinding->name, bindDesc.Name)
                        && spirvBinding->type_description
                        && spirvBinding->type_description->type_name
                    ? spirvBinding->type_description->type_name
                    : bindDesc.Name);
            builder->descriptorsBindings.push_back(DescriptorBinding{
                .descriptorType = descriptorType,
                .typeFlags = getDescriptorTypeFlags(descriptorType)
                    | (array.dims_count > 0 ? SPV_REFLECT_TYPE_FLAG_ARRAY : 0u),
                .name = bindDesc.Name,
                .typeName = mappedTypeName,
                .decorationFlags = getDecorationFlags(bindDesc, spirvBinding),
                .array = array,
                .userType = getUserType(bindDesc),
                .block = { .size = bindDesc.NumSamples },
                .binding = bindDesc.BindPoint,
                .set = bindDesc.Space,
                .count = bindDesc.BindCount,
            });
            break;
        }

        case D3D_SIT_SAMPLER:
            builder->descriptorsBindings.push_back(DescriptorBinding{
                .descriptorType = SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER,
                .typeFlags = SPV_REFLECT_TYPE_FLAG_EXTERNAL_SAMPLER
                    | (array.dims_count > 0 ? SPV_REFLECT_TYPE_FLAG_ARRAY : 0u),
                .name = bindDesc.Name,
                .array = array,
                .userType = getUserType(bindDesc),
                .binding = bindDesc.BindPoint,
                .set = bindDesc.Space,
                .count = bindDesc.BindCount,
            });
            break;

        case D3D_SIT_TEXTURE:
        case D3D_SIT_UAV_RWTYPED: {
            const auto descriptorType = getDescriptorType(bindDesc);
            const auto spirvBinding =
                findSpirvDescriptorBinding(spirvReflection, bindDesc.Name);
            const auto integer = bindDesc.ReturnType == D3D_RETURN_TYPE_UINT
                || bindDesc.ReturnType == D3D_RETURN_TYPE_SINT;
            const auto signedness = bindDesc.ReturnType == D3D_RETURN_TYPE_SINT ? 1u : 0u;
            builder->descriptorsBindings.push_back(DescriptorBinding{
                .descriptorType = descriptorType,
                .typeFlags = getDescriptorTypeFlags(descriptorType)
                    | (integer ? SPV_REFLECT_TYPE_FLAG_INT : SPV_REFLECT_TYPE_FLAG_FLOAT)
                    | (array.dims_count > 0 ? SPV_REFLECT_TYPE_FLAG_ARRAY : 0u),
                .name = bindDesc.Name,
                .decorationFlags = getDecorationFlags(bindDesc, spirvBinding),
                .numeric = { .scalar = { .signedness = signedness } },
                .image = getImageTraits(bindDesc),
                .array = array,
                .userType = getUserType(bindDesc),
                .binding = bindDesc.BindPoint,
                .set = bindDesc.Space,
                .count = bindDesc.BindCount,
            });
            break;
        }
        }
    }
    return Reflection(std::move(builder));
}
