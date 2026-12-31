#pragma once

#include "Evaluation.h"
#include "ItemEnums.h"
#include "SourceType.h"
#include <QColor>
#include <QVariantMap>
#include <QList>
#include <QVariant>
#include <algorithm>
#include <array>

using ItemId = int;
struct Item;

struct Item
{
    using Type = ItemEnums::ItemType;

    virtual ~Item() = default;

    ItemId id{ };
    Type type{ };
    Item *parent{ };
    QList<Item *> items;
    QString name;
    QVariantMap custom;
};

struct FileItem : Item
{
    QString fileName;
};

struct ScopeItem : Item
{
};

struct Root : ScopeItem
{
};

struct Session : ScopeItem
{
    using Renderer = ItemEnums::Renderer;
    using ShaderLanguage = ItemEnums::ShaderLanguage;
    using ShaderCompiler = ItemEnums2::ShaderCompiler;
    using ShaderCompilerSetting = ItemEnums2::ShaderCompilerSetting;

    Renderer renderer{ Renderer::OpenGL };
    QString apiVersion{ "1.2" };
    ShaderLanguage shaderLanguage{ ShaderLanguage::GLSL };
    ShaderCompiler shaderCompiler{ ShaderCompiler::Driver };
    QVariantMap shaderCompilerSettings;
    QString shaderPreamble;
    QString shaderIncludePaths;
    QStringList libraries;
    bool flipViewport{ true };
    bool reverseCulling{ };
    int audioBufferSize{ 250 };
    int audioChunkSize{ 800 };
    int audioSampleRate{ 48'000 };
};

struct Group : ScopeItem
{
    QString iterations{ "1" };
    QString condition;
    QString cacheKey;
    bool inlineScope{ };
    bool dynamic{ };
};

struct Buffer : FileItem
{
};

struct Block : Item
{
    QString offset{ "0" };
    QString rowCount{ "1" };
};

struct Field : Item
{
    using DataType = ItemEnums::DataType;

    DataType dataType{ DataType::Float };
    int count{ 1 };
    int padding{ 0 };
};

struct Texture : FileItem
{
    using Target = ItemEnums::TextureTarget;
    using SourceType = ItemEnums::TextureSourceType;
    using Format = ItemEnums::TextureFormat;

    SourceType sourceType{ SourceType::NoSource };
    int audioVolume{ 50 };
    Target target{ Target::Target2D };
    Format format{ Format::RGBA8_UNorm };
    QString width{ "256" };
    QString height{ "256" };
    QString depth{ "1" };
    QString layers{ "1" };
    QString levels;
    int samples{ 1 };
    bool flipVertically{ };
};

struct Program : Item
{
};

struct Shader : FileItem
{
    using ShaderType = ItemEnums::ShaderType;

    ShaderType shaderType{ ShaderType::Vertex };
    QString entryPoint;
    QString preamble;
    QString includePaths;
};

struct ShaderTable : Item
{
    ItemId programId{ };
};

struct Record : Item
{
    using RecordType = ItemEnums2::RecordType;

    RecordType recordType{ RecordType::RayGeneration };
    ItemId shaderId{ };
    ItemId intersectionShaderId{ };
    ItemId anyHitShaderId{ };
    ItemId closestHitShaderId{ };
};

struct BindingSet : Item
{
};

struct Sampler : Item
{
    using Filter = ItemEnums::TextureFilter;
    using MipFilter = ItemEnums2::MipFilter;
    using WrapMode = ItemEnums::TextureWrapMode;
    using ComparisonFunc = ItemEnums::ComparisonFunc;

    Filter minFilter{ Filter::Nearest };
    Filter magFilter{ Filter::Nearest };
    MipFilter mipFilter{ MipFilter::Disabled };
    int anisotropy{ 1 };
    WrapMode wrapModeX{ WrapMode::Repeat };
    WrapMode wrapModeY{ WrapMode::Repeat };
    WrapMode wrapModeZ{ WrapMode::Repeat };
    QColor borderColor{ Qt::black };
    ComparisonFunc comparisonFunc{ ComparisonFunc::NoComparisonFunc };
    double lodBias{ };
    double minLod{ };
    double maxLod{ 1000.0 };

    float maxAnisotropy(float limit) const
    {
        if (!anisotropy)
            return limit;
        return std::clamp(static_cast<float>(anisotropy), 1.0f, limit);
    }

    float minLodClamp() const
    {
        return mipFilter == MipFilter::Disabled ? 0.0f
                                                : static_cast<float>(minLod);
    }

    float maxLodClamp() const
    {
        if (mipFilter == MipFilter::Disabled)
            return 0.0f;
        return static_cast<float>(std::max(minLod, maxLod));
    }
};

struct Binding : Item
{
    using BindingType = ItemEnums::BindingType;
    using ImageFormat = ItemEnums::ImageBindingFormat;

    BindingType bindingType{ BindingType::Uniform };
    QVariantMap editor;
    QStringList values{ "0" };
    ItemId textureId{ };
    ItemId samplerId{ };
    ItemId bufferId{ };
    ItemId blockId{ };
    ItemId accelerationStructureId{ };
    ItemId bindingSetId{ };
    QString historyIndex{ "0" };
    QString baseLevel{ "0" };
    QString levelCount{ "0" };
    QString baseLayer{ "0" };
    QString layerCount{ "0" };
    QString level{ "0" };
    QString layer{ "-1" };
    QString subroutine;
    ImageFormat imageFormat{ ImageFormat::Internal };
};

struct Stream : Item
{
};

struct Attribute : Item
{
    ItemId fieldId{ };
    bool normalize{ };
    int divisor{ };
};

struct Target : Item
{
    using FrontFace = ItemEnums::FrontFace;
    using CullMode = ItemEnums::CullMode;
    using PolygonMode = ItemEnums::PolygonMode;
    using LogicOperation = ItemEnums::LogicOperation;

    FrontFace frontFace{ FrontFace::CCW };
    CullMode cullMode{ CullMode::NoCulling };
    PolygonMode polygonMode{ PolygonMode::Fill };
    LogicOperation logicOperation{ LogicOperation::NoLogicOperation };
    QColor blendConstant{ Qt::white };
    QString defaultWidth{ "1" };
    QString defaultHeight{ "1" };
    QString defaultLayers{ "1" };
    int defaultSamples{ 1 };
};

struct Attachment : Item
{
    using BlendEquation = ItemEnums::BlendEquation;
    using BlendFactor = ItemEnums::BlendFactor;
    using ComparisonFunc = ItemEnums::ComparisonFunc;
    using StencilOperation = ItemEnums2::StencilOperation;

    ItemId textureId{ };
    QString level{ "0" };
    QString layer{ "-1" };

    BlendEquation blendColorEq{ BlendEquation::Add };
    BlendFactor blendColorSource{ BlendFactor::One };
    BlendFactor blendColorDest{ BlendFactor::Zero };
    BlendEquation blendAlphaEq{ BlendEquation::Add };
    BlendFactor blendAlphaSource{ BlendFactor::One };
    BlendFactor blendAlphaDest{ BlendFactor::Zero };
    unsigned int colorWriteMask{ 0xF };

    ComparisonFunc depthComparisonFunc{ ComparisonFunc::Less };
    double depthOffsetSlope{ };
    double depthOffsetConstant{ };
    bool depthClamp{ };
    bool depthWrite{ true };

    ComparisonFunc stencilFrontComparisonFunc{ ComparisonFunc::Always };
    int stencilFrontReference{ };
    unsigned int stencilFrontReadMask{ 0xFF };
    StencilOperation stencilFrontFailOp{ StencilOperation::Keep };
    StencilOperation stencilFrontDepthFailOp{ StencilOperation::Keep };
    StencilOperation stencilFrontDepthPassOp{ StencilOperation::Keep };
    unsigned int stencilFrontWriteMask{ 0xFF };

    ComparisonFunc stencilBackComparisonFunc{ ComparisonFunc::Always };
    int stencilBackReference{ };
    unsigned int stencilBackReadMask{ 0xFF };
    StencilOperation stencilBackFailOp{ StencilOperation::Keep };
    StencilOperation stencilBackDepthFailOp{ StencilOperation::Keep };
    StencilOperation stencilBackDepthPassOp{ StencilOperation::Keep };
    unsigned int stencilBackWriteMask{ 0xFF };
};

struct CallResources
{
    ItemId programId{ };
    ItemId targetId{ };
    ItemId vertexStreamId{ };
    ItemId indexBufferBlockId{ };
};

struct ResolvedCallResources
{
    CallResources values;
    CallResources sources;

    void apply(const CallResources &resources, ItemId source);
    void apply(const ResolvedCallResources &overrides);
};

struct CallGroup : Item, CallResources
{
};

struct Call : Item, CallResources
{
    using CallType = ItemEnums2::CallType;
    using PrimitiveType = ItemEnums::PrimitiveType;
    using ExecuteOn = ItemEnums::ExecuteOn;

    ExecuteOn executeOn{ ExecuteOn::EveryEvaluation };
    QString condition;
    bool checked{ true };
    CallType callType{ };
    ItemId callGroupId{ };
    QString code;
    ItemId shaderTableId{ };

    PrimitiveType primitiveType{ PrimitiveType::Triangles };
    QString count;
    QString first{ "0" };

    QString baseVertex{ "0" };

    QString instanceCount{ "1" };
    QString baseInstance{ "0" };

    ItemId indirectBufferBlockId{ };
    QString drawCount{ "1" };

    QString patchVertices{ "3" };

    QString workGroups{ "1" };
    QString launchSize{ "1" };

    ItemId resourceId{ };
    ItemId fromResourceId{ };
    int historyLength{ 1 };
    QColor clearColor{ Qt::black };
    double clearDepth{ 1.0 };
    int clearStencil{ };
};

struct Script : FileItem
{
    using ExecuteOn = ItemEnums::ExecuteOn;

    ExecuteOn executeOn{ ExecuteOn::ManualEvaluation };
};

struct AccelerationStructure : Item
{
};

struct GeometrySet : Item
{
};

struct Instance : Item
{
    using FrontFace = ItemEnums::FrontFace;
    using OpacityMode = ItemEnums2::OpacityMode;

    ItemId geometrySetId{ };
    QString transform;
    QString shaderInstanceId;
    QString visibilityMask{ "255" };
    QString hitGroupRecordOffset{ "0" };
    bool triangleCulling{ };
    FrontFace frontFace{ FrontFace::CCW };
    OpacityMode opacityMode{ OpacityMode::GeometryDefault };
};

struct Geometry : Item
{
    using GeometryType = ItemEnums2::GeometryType;

    GeometryType geometryType{ };
    ItemId vertexBufferBlockId{ };
    ItemId indexBufferBlockId{ };
    ItemId transformBufferBlockId{ };
    QString count;
    QString offset{ "0" };
    bool opaque{ true };
    bool noDuplicateAnyHitInvocation{ };
};

struct TextureKind
{
    int dimensions;
    bool color;
    bool depth;
    bool stencil;
    bool array;
    bool cubeMap;
};

struct CallKind
{
    bool draw;
    bool indexed;
    bool indirect;
    bool mesh;
    bool patches;
    bool compute;
    bool sound;
    bool trace;
    bool invoke;
    bool resource;
    bool fromResource;

    int indirectCommandSize() const;
    bool usesWorkGroups() const { return (compute || mesh) && !indirect && !sound; }
    bool usesLaunchSize() const { return trace && !indirect; }
    bool usesBindings() const { return draw || compute || trace || invoke; }
};

QString getItemTypeName(Item::Type type);
Item::Type getItemTypeByName(const QString &name, bool *ok = nullptr);
int getDataTypeSize(Field::DataType dataType);
int getFieldSize(const Field &field);
int getFieldEndOffset(const Field &field, int offset);
int getFieldRowOffset(const Field &field);
int getBlockStride(const Block &block);
bool isBlendingEnabled(const Attachment &attachment);
TextureKind getKind(Texture::Target target, Texture::Format format);
TextureKind getKind(const Texture &texture);
CallKind getKind(const Call &call, const CallResources &resources);
inline CallKind getKind(const Call &call) { return getKind(call, call); }
bool callTypeSupportsShaderType(Call::CallType callType,
    Shader::ShaderType shaderType);
bool shouldExecute(Call::ExecuteOn executeOn, EvaluationType evaluationType);
bool isAudioSource(Texture::SourceType sourceType);
// Returns true when the source type determines the texture properties.
bool initializeTextureSource(Texture &texture);

SourceType getSourceType(Session::ShaderLanguage language,
    Shader::ShaderType type);
SourceType getSourceType(const Shader &shader);
Shader::ShaderType getShaderType(SourceType sourceType);
bool isRayTracingShaderType(Shader::ShaderType shaderType);
Session::ShaderLanguage getShaderLanguage(SourceType sourceType);
Session::ShaderLanguage getShaderLanguage(const Shader &shader);
bool shaderCompilerHasSetting(const Session &session,
    Session::ShaderCompilerSetting setting);
bool shaderCompilerHasSetting(Session::ShaderCompiler compiler,
    Session::Renderer renderer, Session::ShaderCompilerSetting setting);
QVariant getShaderCompilerSetting(const Session &session,
    Session::ShaderCompilerSetting setting);
void setShaderCompilerSetting(Session &session,
    Session::ShaderCompilerSetting setting, QVariant value);

inline QString getShaderCompilerString(const Session &session,
    Session::ShaderCompilerSetting setting)
{
    return getShaderCompilerSetting(session, setting).toString();
}

inline bool getShaderCompilerBool(const Session &session,
    Session::ShaderCompilerSetting setting)
{
    return getShaderCompilerSetting(session, setting).toBool();
}

inline int getShaderCompilerInt(const Session &session,
    Session::ShaderCompilerSetting setting)
{
    return getShaderCompilerSetting(session, setting).toInt();
}

template <typename T>
Item::Type getItemType();
template <>
inline Item::Type getItemType<Session>()
{
    return Item::Type::Session;
}
template <>
inline Item::Type getItemType<Group>()
{
    return Item::Type::Group;
}
template <>
inline Item::Type getItemType<Buffer>()
{
    return Item::Type::Buffer;
}
template <>
inline Item::Type getItemType<Block>()
{
    return Item::Type::Block;
}
template <>
inline Item::Type getItemType<Field>()
{
    return Item::Type::Field;
}
template <>
inline Item::Type getItemType<Texture>()
{
    return Item::Type::Texture;
}
template <>
inline Item::Type getItemType<Program>()
{
    return Item::Type::Program;
}
template <>
inline Item::Type getItemType<Shader>()
{
    return Item::Type::Shader;
}
template <>
inline Item::Type getItemType<ShaderTable>()
{
    return Item::Type::ShaderTable;
}
template <>
inline Item::Type getItemType<Record>()
{
    return Item::Type::Record;
}
template <>
inline Item::Type getItemType<Sampler>()
{
    return Item::Type::Sampler;
}

template <>
inline Item::Type getItemType<BindingSet>()
{
    return Item::Type::BindingSet;
}
template <>
inline Item::Type getItemType<Binding>()
{
    return Item::Type::Binding;
}
template <>
inline Item::Type getItemType<Stream>()
{
    return Item::Type::Stream;
}
template <>
inline Item::Type getItemType<Attribute>()
{
    return Item::Type::Attribute;
}
template <>
inline Item::Type getItemType<Target>()
{
    return Item::Type::Target;
}
template <>
inline Item::Type getItemType<Attachment>()
{
    return Item::Type::Attachment;
}
template <>
inline Item::Type getItemType<CallGroup>()
{
    return Item::Type::CallGroup;
}
template <>
inline Item::Type getItemType<Call>()
{
    return Item::Type::Call;
}
template <>
inline Item::Type getItemType<Script>()
{
    return Item::Type::Script;
}
template <>
inline Item::Type getItemType<AccelerationStructure>()
{
    return Item::Type::AccelerationStructure;
}
template <>
inline Item::Type getItemType<Instance>()
{
    return Item::Type::Instance;
}
template <>
inline Item::Type getItemType<Geometry>()
{
    return Item::Type::Geometry;
}
template <>
inline Item::Type getItemType<GeometrySet>()
{
    return Item::Type::GeometrySet;
}

template <typename T>
const T *castItem(const Item &item)
{
    if (item.type == getItemType<T>())
        return static_cast<const T *>(&item);
    return nullptr;
}

template <>
inline const FileItem *castItem<FileItem>(const Item &item)
{
    if (item.type == Item::Type::Buffer || item.type == Item::Type::Texture
        || item.type == Item::Type::Shader || item.type == Item::Type::Script)
        return static_cast<const FileItem *>(&item);
    return nullptr;
}

template <>
inline const ScopeItem *castItem<ScopeItem>(const Item &item)
{
    if (item.type == Item::Type::Root || item.type == Item::Type::Session
        || item.type == Item::Type::Group)
        return static_cast<const ScopeItem *>(&item);
    return nullptr;
}

template <typename T>
const T *castItem(const Item *item)
{
    return (item ? castItem<T>(*item) : nullptr);
}

// $() searches earlier siblings, nearest first, including the contents of
// inline Groups. Stop at the first match so names shadow outer definitions.
template <typename F>
const Item *findItemInScope(const Item *origin, const F &matches)
{
    const auto find = [&](auto &self, const Item &parent, qsizetype end) -> const Item * {
        while (end > 0) {
            const auto &child = *parent.items[--end];
            if (const auto group = castItem<Group>(child); group && group->inlineScope)
                if (const auto item = self(self, child, child.items.size()))
                    return item;
            if (matches(child))
                return &child;
        }
        return nullptr;
    };
    for (auto pos = origin; pos && pos->parent; pos = pos->parent) {
        const auto &parent = *pos->parent;
        if (const auto item = find(find, parent, parent.items.indexOf(pos)))
            return item;
    }
    return nullptr;
}
