
#include "Reflection.h"

namespace {
    std::shared_ptr<const SpvReflectShaderModule> createModule(
        const std::vector<uint32_t> &spirv)
    {
        auto module = std::make_unique<SpvReflectShaderModule>();
        if (!spirv.empty()) {
            const auto result = spvReflectCreateShaderModule(
                spirv.size() * sizeof(uint32_t), spirv.data(), module.get());
            if (result != SPV_REFLECT_RESULT_SUCCESS)
                *module = {};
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

Field::DataType getBufferMemberDataType(const SpvReflectBlockVariable &variable)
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

int getBufferMemberColumnCount(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_MATRIX)
        return variable.numeric.matrix.column_count;
    return 1;
}

int getBufferMemberRowCount(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_MATRIX)
        return variable.numeric.matrix.row_count;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_VECTOR)
        return variable.numeric.vector.component_count;
    return 1;
}

int getBufferMemberColumnStride(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_MATRIX)
        return variable.numeric.matrix.stride;
    return 0;
}

int getBufferMemberArraySize(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    auto count = 1u;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_ARRAY)
        for (auto i = 0u; i < variable.array.dims_count; ++i)
            count *= variable.array.dims[i];
    return static_cast<int>(count);
}

int getBufferMemberArrayStride(const SpvReflectBlockVariable &variable)
{
    const auto &type_desc = *variable.type_description;
    if (type_desc.type_flags & SPV_REFLECT_TYPE_FLAG_ARRAY)
        return variable.array.stride;
    return 0;
}

namespace {
    void addUniformMembers(std::vector<UniformBlockMember> &members,
        const SpvReflectBlockVariable &member, const QString &name, int offset)
    {
        offset += member.offset;
        const auto arraySize = getBufferMemberArraySize(member);
        const auto arrayStride = getBufferMemberArrayStride(member);
        if (!member.member_count) {
            const auto type = getBufferMemberDataType(member);
            const auto scalarSize = getDataTypeSize(type);
            const auto stride = getBufferMemberColumnStride(member);
            const auto rowMajor = stride
                && (member.decoration_flags & SPV_REFLECT_DECORATION_ROW_MAJOR);
            const auto rows = getBufferMemberRowCount(member);
            const auto columns = getBufferMemberColumnCount(member);
            members.push_back({
                .name = name,
                .type = type,
                .offset = offset,
                .rows = rows,
                .columns = columns,
                .rowStride = rowMajor ? stride : scalarSize,
                .columnStride = rowMajor ? scalarSize
                                         : (stride ? stride : rows * scalarSize),
                .arraySize = arraySize,
                .arrayStride = arrayStride,
                .dimensions = { member.array.dims, member.array.dims_count },
            });
            return;
        }

        for (auto a = 0; a < arraySize; ++a) {
            const auto prefix = member.array.dims_count
                ? QStringLiteral("%1[%2].").arg(name).arg(a)
                : name + '.';
            for (auto i = 0u; i < member.member_count; ++i)
                addUniformMembers(members, member.members[i],
                    prefix + member.members[i].name, offset + a * arrayStride);
        }
    }
} // namespace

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
            addUniformMembers(members, member, prefix + member.name, 0);
    }
    return members;
}
