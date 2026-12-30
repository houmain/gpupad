#pragma once

#include "../session/Item.h"
#include "spirv_reflect.h"
#include <QHash>
#include <memory>
#include <span>

struct UniformBlockMember
{
    QString name;
    const SpvReflectTypeDescription *description;
    Field::DataType type;
    int offset;
    int rows;
    int columns;
    int rowStride;
    int columnStride;
    int arraySize;
    int arrayStride;
    std::span<const uint32_t> dimensions;
};

struct ShaderRecordElement
{
    uint32_t offset{};
    Field::DataType dataType{};

    bool operator==(const ShaderRecordElement &) const = default;
};

struct ShaderRecordLayout
{
    uint32_t size{};
    std::vector<ShaderRecordElement> elements;

    bool operator==(const ShaderRecordLayout &) const = default;
};

ShaderRecordLayout getShaderRecordLayout(
    const SpvReflectBlockVariable &block);

class Reflection
{
public:
    struct Builder
    {
        struct BlockVariable
        {
            std::string name;
            uint32_t offset;
            uint32_t size;
            std::string typeName;
            SpvReflectTypeFlags typeFlags;
            SpvReflectDecorationFlags decorationFlags;
            SpvReflectNumericTraits numeric;
            SpvReflectImageTraits image;
            SpvReflectArrayTraits array;
            std::vector<BlockVariable> members;
        };

        struct DescriptorBinding
        {
            SpvReflectDescriptorType descriptorType;
            SpvReflectTypeFlags typeFlags;
            std::string name;
            std::string typeName;
            SpvReflectDecorationFlags decorationFlags;
            SpvReflectNumericTraits numeric;
            SpvReflectImageTraits image;
            SpvReflectArrayTraits array;
            SpvReflectUserType userType;
            BlockVariable block;
            uint32_t binding;
            uint32_t set;
            uint32_t count{ 1 };
        };

        struct InterfaceVariable
        {
            std::string name;
            std::string semantic;
            int builtIn;
            SpvReflectFormat format;
            uint32_t location;
        };

        SpvReflectShaderStageFlagBits shaderStage;
        std::vector<InterfaceVariable> inputs;
        std::vector<InterfaceVariable> outputs;
        std::vector<DescriptorBinding> descriptorsBindings;
    };

    Reflection() = default;
    explicit Reflection(const std::vector<uint32_t> &spirv);
    explicit Reflection(std::unique_ptr<Builder> builder);
    ~Reflection();

    explicit operator bool() const;
    const SpvReflectShaderModule &operator*() const;
    const SpvReflectShaderModule *operator->() const;
    std::span<const UniformBlockMember> uniformBlockMembers(
        const SpvReflectBlockVariable &block, uint32_t arrayElement) const;

    std::span<const SpvReflectDescriptorBinding> descriptorBindings() const
    {
        return std::span(mModule->descriptor_bindings,
            mModule->descriptor_binding_count);
    }

    std::span<const SpvReflectBlockVariable> pushConstantBlocks() const
    {
        return std::span(mModule->push_constant_blocks,
            mModule->push_constant_block_count);
    }

    std::span<const SpvReflectBlockVariable *const> shaderRecordBlocks() const
    {
        return mShaderRecordBlocks;
    }

    std::span<const SpvReflectInterfaceVariable *const> inputVariables() const
    {
        return std::span(mModule->input_variables,
            mModule->input_variable_count);
    }

private:
    std::shared_ptr<const Builder> mBuilder;
    std::shared_ptr<const SpvReflectShaderModule> mModule;
    std::shared_ptr<const SpvReflectShaderModule> mShaderRecordModule;
    std::vector<const SpvReflectBlockVariable *> mShaderRecordBlocks;
    // Descriptor traversal copies the block, but its members belong to the module.
    using BlockKey = std::pair<const SpvReflectBlockVariable *, uint32_t>;
    mutable QHash<BlockKey, std::vector<UniformBlockMember>> mUniformBlocks;
};

constexpr const char globalUniformBlockName[]{ "$Global" };
bool isGlobalUniformBlockName(const char *name);
bool isGlobalUniformBlockName(const QString &name);
QString removeGlobalUniformBlockName(QString string);
bool isBufferBinding(SpvReflectDescriptorType type);
bool isBuiltIn(const SpvReflectInterfaceVariable &variable);
uint32_t getBindingArraySize(const SpvReflectBindingArrayTraits &array);
SpvReflectShaderStageFlagBits getShaderStage(Shader::ShaderType shaderType);
QString getBufferBlockTypeName(const SpvReflectBlockVariable &block);
void restoreHlslMatrix(SpvReflectNumericTraits &numeric,
    SpvReflectDecorationFlags &flags);

QString getReflectionStage(const Reflection &reflection);
QString getReflectionType(const SpvReflectDescriptorBinding &binding);
QString getReflectionType(const SpvReflectTypeDescription &type);
QString getJsonString(const Reflection &reflection);

inline uint32_t alignUp(uint32_t offset, uint32_t align)
{
    return (offset + (align - 1)) & ~(align - 1);
}
