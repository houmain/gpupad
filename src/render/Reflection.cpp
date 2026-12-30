
#include "Reflection.h"

// HLSL matrices are transposed in SPIR-V, including when linked by OpenGL.
// Restore the logical shape and packing together, preserving byte strides.
void restoreHlslMatrix(SpvReflectNumericTraits &numeric,
    SpvReflectDecorationFlags &flags)
{
    std::swap(numeric.matrix.row_count, numeric.matrix.column_count);
    const auto rowMajor = flags & SPV_REFLECT_DECORATION_ROW_MAJOR;
    flags &= ~(SPV_REFLECT_DECORATION_ROW_MAJOR | SPV_REFLECT_DECORATION_COLUMN_MAJOR);
    flags |= rowMajor ? SPV_REFLECT_DECORATION_COLUMN_MAJOR
                      : SPV_REFLECT_DECORATION_ROW_MAJOR;
}

namespace {
    void restoreHlslMatrices(SpvReflectBlockVariable &block)
    {
        if (block.numeric.matrix.column_count) {
            restoreHlslMatrix(block.numeric, block.decoration_flags);
            block.type_description->traits.numeric.matrix = block.numeric.matrix;
        }
        for (auto i = 0u; i < block.member_count; ++i)
            restoreHlslMatrices(block.members[i]);
    }

    // Slang lowers a matrix to a struct containing an array of row or
    // column vectors. Arrays of matrices have an additional array wrapper.
    void restoreSlangMatrices(SpvReflectBlockVariable &block)
    {
        for (auto i = 0u; i < block.member_count; ++i)
            restoreSlangMatrices(block.members[i]);

        if (block.member_count != 1 || !block.type_description->type_name)
            return;
        auto &type = *block.type_description;
        const auto name = std::string_view(type.type_name);
        const auto &data = block.members[0];
        if (!data.name || std::string_view(data.name) != "data")
            return;
        if (name.starts_with("_MatrixStorage_") && data.array.dims_count == 1
            && data.numeric.vector.component_count && data.array.stride) {
            const auto columns = name.find("_ColMajor") != std::string_view::npos;
            block.numeric = data.numeric;
            auto &matrix = block.numeric.matrix;
            matrix.row_count = data.array.dims[0];
            matrix.column_count = data.numeric.vector.component_count;
            if (columns)
                std::swap(matrix.row_count, matrix.column_count);
            matrix.stride = data.array.stride;
            block.decoration_flags |= columns ? SPV_REFLECT_DECORATION_COLUMN_MAJOR
                                              : SPV_REFLECT_DECORATION_ROW_MAJOR;
        } else if (name.starts_with("_Array_") && data.numeric.matrix.column_count) {
            block.numeric = data.numeric;
            block.array = data.array;
            block.decoration_flags |= data.decoration_flags;
        } else {
            return;
        }

        // Keep the storage members intact for SPIRV-Reflect to release.
        type.type_flags = SPV_REFLECT_TYPE_FLAG_MATRIX
            | (data.type_description->type_flags & (SPV_REFLECT_TYPE_FLAG_FLOAT
                | SPV_REFLECT_TYPE_FLAG_INT));
        if (block.array.dims_count)
            type.type_flags |= SPV_REFLECT_TYPE_FLAG_ARRAY;
        type.traits.numeric = block.numeric;
        type.traits.array = block.array;
    }

    std::shared_ptr<const SpvReflectShaderModule> createModule(
        const std::vector<uint32_t> &spirv)
    {
        auto module = std::make_unique<SpvReflectShaderModule>();
        if (!spirv.empty()) {
            const auto result = spvReflectCreateShaderModule(
                spirv.size() * sizeof(uint32_t), spirv.data(), module.get());
            if (result != SPV_REFLECT_RESULT_SUCCESS)
                *module = {};
            const auto language = module->source_language;
            if (language == SpvSourceLanguageHLSL || language == SpvSourceLanguageSlang) {
                const auto restore = language == SpvSourceLanguageHLSL
                    ? restoreHlslMatrices : restoreSlangMatrices;
                for (auto i = 0u; i < module->descriptor_binding_count; ++i)
                    restore(module->descriptor_bindings[i].block);
                for (auto i = 0u; i < module->push_constant_block_count; ++i)
                    restore(module->push_constant_blocks[i]);
            }
        }

        return std::shared_ptr<SpvReflectShaderModule>(module.release(),
            [](SpvReflectShaderModule *module) {
                if (module)
                    spvReflectDestroyShaderModule(module);
                delete module;
            });
    }

    std::vector<uint32_t> remapShaderRecordStorageClass(
        const std::vector<uint32_t> &spirv)
    {
        // SpvReflect exposes full block layout only for descriptors and push
        // constants. Reflect a copy with shader-record variables remapped to
        // push constants so it supplies the same SpvReflectBlockVariable data.
        auto storageClassOperands = std::vector<size_t>();
        auto foundVariable = false;
        const auto remember = [&](size_t index) {
            if (spirv[index] == SpvStorageClassShaderRecordBufferKHR)
                storageClassOperands.push_back(index);
        };
        for (auto offset = 5u; offset < spirv.size();) {
            const auto instruction = spirv[offset];
            const auto wordCount = instruction >> 16;
            const auto operation = instruction & 0xffff;
            if (!wordCount || offset + wordCount > spirv.size())
                return {};

            switch (operation) {
            case SpvOpTypePointer:
            case SpvOpTypeForwardPointer:
                if (wordCount >= 3)
                    remember(offset + 2);
                break;
            case SpvOpVariable:
            case SpvOpUntypedVariableKHR:
                if (wordCount >= 4
                    && spirv[offset + 3]
                        == SpvStorageClassShaderRecordBufferKHR) {
                    foundVariable = true;
                    remember(offset + 3);
                }
                break;
            }
            offset += wordCount;
        }
        if (!foundVariable)
            return {};

        auto result = spirv;
        for (const auto index : storageClassOperands)
            result[index] = SpvStorageClassPushConstant;
        return result;
    }
} // namespace

Reflection::Reflection(const std::vector<uint32_t> &spirv)
    : mModule(createModule(spirv))
{
    const auto remappedSpirv = remapShaderRecordStorageClass(spirv);
    if (remappedSpirv.empty())
        return;

    mShaderRecordModule = createModule(remappedSpirv);
    for (auto i = 0u; i < mShaderRecordModule->push_constant_block_count; ++i) {
        const auto block = &mShaderRecordModule->push_constant_blocks[i];
        auto isOriginalPushConstant = false;
        for (const auto &original : pushConstantBlocks())
            isOriginalPushConstant |= (original.spirv_id == block->spirv_id);
        if (!isOriginalPushConstant)
            mShaderRecordBlocks.push_back(block);
    }
}

Reflection::~Reflection() = default;

Reflection::operator bool() const
{
    return static_cast<bool>(mModule);
}

const SpvReflectShaderModule &Reflection::operator*() const
{
    Q_ASSERT(mModule);
    return *mModule;
}

const SpvReflectShaderModule *Reflection::operator->() const
{
    Q_ASSERT(mModule);
    return mModule.get();
}

//-------------------------------------------------------------------------

bool isGlobalUniformBlockName(const char *name_)
{
    if (!name_)
        return false;
    const auto name = std::string_view(name_);
    return (name == "$Globals" || name == "$Global" || name == "_Global"
        || name == "type.$Globals");
}

bool isGlobalUniformBlockName(const QString &name)
{
    return isGlobalUniformBlockName(qUtf8Printable(name));
}

QString removeGlobalUniformBlockName(QString string)
{
    if (string.startsWith(globalUniformBlockName))
        return string.mid(sizeof(globalUniformBlockName));
    return string;
}

bool isBufferBinding(SpvReflectDescriptorType type)
{
    return (type == SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER
        || type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER);
}

SpvReflectShaderStageFlagBits getShaderStage(Shader::ShaderType shaderType)
{
    using enum Shader::ShaderType;
    switch (shaderType) {
    case Includable:  break;
    case Vertex:      return SPV_REFLECT_SHADER_STAGE_VERTEX_BIT;
    case Fragment:    return SPV_REFLECT_SHADER_STAGE_FRAGMENT_BIT;
    case Geometry:    return SPV_REFLECT_SHADER_STAGE_GEOMETRY_BIT;
    case TessControl: return SPV_REFLECT_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
    case TessEvaluation:
        return SPV_REFLECT_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
    case Compute:         return SPV_REFLECT_SHADER_STAGE_COMPUTE_BIT;
    case Task:            return SPV_REFLECT_SHADER_STAGE_TASK_BIT_EXT;
    case Mesh:            return SPV_REFLECT_SHADER_STAGE_MESH_BIT_EXT;
    case RayGeneration:   return SPV_REFLECT_SHADER_STAGE_RAYGEN_BIT_KHR;
    case RayIntersection: return SPV_REFLECT_SHADER_STAGE_INTERSECTION_BIT_KHR;
    case RayAnyHit:       return SPV_REFLECT_SHADER_STAGE_ANY_HIT_BIT_KHR;
    case RayClosestHit:   return SPV_REFLECT_SHADER_STAGE_CLOSEST_HIT_BIT_KHR;
    case RayMiss:         return SPV_REFLECT_SHADER_STAGE_MISS_BIT_KHR;
    case RayCallable:     return SPV_REFLECT_SHADER_STAGE_CALLABLE_BIT_KHR;
    }
    return {};
}

QString getBufferBlockTypeName(const SpvReflectBlockVariable &block)
{
    const auto typeDescription = block.type_description;
    auto name = QString::fromUtf8(
        typeDescription && typeDescription->type_name
            ? typeDescription->type_name
            : "");
    if (name.startsWith("type."))
        name.remove(0, 5);
    return name;
}

bool isBuiltIn(const SpvReflectInterfaceVariable &variable)
{
    return (variable.decoration_flags & SPV_REFLECT_DECORATION_BUILT_IN) != 0;
}

uint32_t getBindingArraySize(const SpvReflectBindingArrayTraits &array)
{
    auto count = 1u;
    for (auto i = 0u; i < array.dims_count; ++i)
        count *= array.dims[i];
    return count;
}

static Field::DataType getBufferMemberDataType(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    if (type_desc.traits.numeric.scalar.width == 32) {
        if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_FLOAT)
            return Field::DataType::Float;
        return (type_desc.traits.numeric.scalar.signedness
                ? Field::DataType::Int32
                : Field::DataType::Uint32);
    } else if (type_desc.traits.numeric.scalar.width == 64) {
        if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_FLOAT)
            return Field::DataType::Double;
    }
    Q_ASSERT(!"variable type not handled");
    return Field::DataType::Float;
}

static int getBufferMemberArraySize(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    auto count = 1u;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_ARRAY)
        for (auto i = 0u; i < variable.array.dims_count; ++i)
            count *= variable.array.dims[i];
    return static_cast<int>(count);
}

static int getBufferMemberArrayStride(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_ARRAY)
        return variable.array.stride;
    return 0;
}

static UniformBlockMember getBufferMemberLayout(const SpvReflectBlockVariable &member)
{
    const auto type = getBufferMemberDataType(member);
    const auto scalarSize = getDataTypeSize(type);
    const auto &matrix = member.numeric.matrix;
    const auto rows = static_cast<int>(matrix.row_count ? matrix.row_count
        : std::max(1u, member.numeric.vector.component_count));
    const auto columns = static_cast<int>(std::max(1u, matrix.column_count));
    const auto rowMajor = member.decoration_flags & SPV_REFLECT_DECORATION_ROW_MAJOR;
    const auto arrayStride = getBufferMemberArrayStride(member);
    auto stride = static_cast<int>(matrix.stride);
    // SPIRV-Reflect can omit MatrixStride for arrays of matrices.
    if (!stride && matrix.column_count && arrayStride)
        stride = arrayStride / (rowMajor ? rows : columns);
    if (!stride)
        stride = scalarSize * (rowMajor ? columns : rows);
    return {
        .description = member.type_description,
        .type = type,
        .offset = static_cast<int>(member.offset),
        .rows = rows,
        .columns = columns,
        .rowStride = rowMajor ? stride : scalarSize,
        .columnStride = rowMajor ? scalarSize : stride,
        .arraySize = getBufferMemberArraySize(member),
        .arrayStride = arrayStride,
        .dimensions = { member.array.dims, member.array.dims_count },
    };
}

// Slang matrices retain their storage members, but are logical leaves.
// Only Uniforms need names. Shader records consume all leaves in declaration order.
static void visitBufferMember(const SpvReflectBlockVariable &member,
    int parentOffset, const QString &name, const auto &visit)
{
    if (!member.member_count || member.numeric.matrix.column_count) {
        auto layout = getBufferMemberLayout(member);
        layout.name = name;
        layout.offset += parentOffset;
        visit(layout);
        return;
    }

    const auto offset = parentOffset + member.offset;
    const auto arraySize = getBufferMemberArraySize(member);
    const auto arrayStride = getBufferMemberArrayStride(member);
    for (auto a = 0; a < arraySize; ++a) {
        auto prefix = QString();
        if (!name.isNull())
            prefix = member.array.dims_count
                ? QStringLiteral("%1[%2].").arg(name).arg(a) : name + '.';
        for (auto i = 0u; i < member.member_count; ++i) {
            const auto &child = member.members[i];
            visitBufferMember(child, offset + a * arrayStride,
                name.isNull() ? QString() : prefix + child.name, visit);
        }
    }
}

ShaderRecordLayout getShaderRecordLayout(const SpvReflectBlockVariable &block)
{
    auto result = ShaderRecordLayout{ .size = block.padded_size };
    const auto add = [&](const UniformBlockMember &member) {
        const auto size = getDataTypeSize(member.type);
        for (auto a = 0; a < member.arraySize; ++a)
            for (auto c = 0; c < member.columns; ++c)
                for (auto r = 0; r < member.rows; ++r) {
                    const auto offset = static_cast<uint32_t>(member.offset
                        + a * member.arrayStride + c * member.columnStride + r * member.rowStride);
                    result.elements.push_back({ offset, member.type });
                    result.size = std::max(result.size, offset + size);
                }
    };
    for (auto i = 0u; i < block.member_count; ++i)
        visitBufferMember(block.members[i], 0, {}, add);
    return result;
}

std::span<const UniformBlockMember> Reflection::uniformBlockMembers(
    const SpvReflectBlockVariable &block, uint32_t arrayElement) const
{
    if (!block.member_count)
        return {};
    const auto key = BlockKey{ block.members, arrayElement };
    if (const auto it = mUniformBlocks.constFind(key); it != mUniformBlocks.cend())
        return *it;

    auto &members = mUniformBlocks[key];
    members.reserve(block.member_count);
    auto prefix = getBufferBlockTypeName(block);
    if (mModule->source_language == SpvSourceLanguageSlang && block.name)
        prefix = prefix.startsWith("GlobalParams_") ? globalUniformBlockName : block.name;
    if (isGlobalUniformBlockName(prefix)) {
        prefix.clear();
    } else {
        if (block.type_description->type_flags & SPV_REFLECT_TYPE_FLAG_ARRAY)
            prefix += QStringLiteral("[%1]").arg(arrayElement);
        prefix += '.';
    }
    for (auto i = 0u; i < block.member_count; ++i) {
        const auto &member = block.members[i];
        if (!(member.flags & SPV_REFLECT_VARIABLE_FLAGS_UNUSED))
            visitBufferMember(member, 0, prefix + member.name,
                [&](const UniformBlockMember &layout) { members.push_back(layout); });
    }
    return members;
}
