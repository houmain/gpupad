#pragma once

#include "JSON.h"
#include "Item.h"
#include <QMetaEnum>

#define ADD_EACH_COLUMN_TYPE()                                                \
    ADD(SessionRenderer, Session, renderer)                                   \
    ADD(SessionApiVersion, Session, apiVersion)                               \
    ADD(SessionShaderLanguage, Session, shaderLanguage)                       \
    ADD(SessionShaderCompiler, Session, shaderCompiler)                       \
    ADD(SessionShaderCompilerSettings, Session, shaderCompilerSettings)       \
    ADD(SessionShaderPreamble, Session, shaderPreamble)                       \
    ADD(SessionShaderIncludePaths, Session, shaderIncludePaths)               \
    ADD(SessionLibraries, Session, libraries)                                 \
    ADD(SessionFlipViewport, Session, flipViewport)                           \
    ADD(SessionReverseCulling, Session, reverseCulling)                       \
    ADD(SessionAudioBufferSize, Session, audioBufferSize)                     \
    ADD(SessionAudioChunkSize, Session, audioChunkSize)                       \
    ADD(SessionAudioSampleRate, Session, audioSampleRate)                     \
    ADD(GroupInlineScope, Group, inlineScope)                                 \
    ADD(GroupDynamic, Group, dynamic)                                         \
    ADD(GroupIterations, Group, iterations)                                   \
    ADD(GroupCondition, Group, condition)                                     \
    ADD(GroupCacheKey, Group, cacheKey)                                       \
    ADD(BlockOffset, Block, offset)                                           \
    ADD(BlockRowCount, Block, rowCount)                                       \
    ADD(FieldDataType, Field, dataType)                                       \
    ADD(FieldCount, Field, count)                                             \
    ADD(FieldPadding, Field, padding)                                         \
    ADD(TextureSourceType, Texture, sourceType)                               \
    ADD(TextureAudioVolume, Texture, audioVolume)                             \
    ADD(TextureTarget, Texture, target)                                       \
    ADD(TextureFormat, Texture, format)                                       \
    ADD(TextureWidth, Texture, width)                                         \
    ADD(TextureHeight, Texture, height)                                       \
    ADD(TextureDepth, Texture, depth)                                         \
    ADD(TextureLevels, Texture, levels)                                       \
    ADD(TextureLayers, Texture, layers)                                       \
    ADD(TextureSamples, Texture, samples)                                     \
    ADD(TextureFlipVertically, Texture, flipVertically)                       \
    ADD(ScriptExecuteOn, Script, executeOn)                                   \
    ADD(ShaderType, Shader, shaderType)                                       \
    ADD(ShaderEntryPoint, Shader, entryPoint)                                 \
    ADD(ShaderPreamble, Shader, preamble)                                     \
    ADD(ShaderIncludePaths, Shader, includePaths)                             \
    ADD(ShaderTableProgramId, ShaderTable, programId)                         \
    ADD(RecordType, Record, recordType)                                       \
    ADD(RecordShaderId, Record, shaderId)                                     \
    ADD(RecordIntersectionShaderId, Record, intersectionShaderId)             \
    ADD(RecordAnyHitShaderId, Record, anyHitShaderId)                         \
    ADD(RecordClosestHitShaderId, Record, closestHitShaderId)                 \
    ADD(SamplerMinFilter, Sampler, minFilter)                                 \
    ADD(SamplerMagFilter, Sampler, magFilter)                                 \
    ADD(SamplerMipFilter, Sampler, mipFilter)                                 \
    ADD(SamplerAnisotropy, Sampler, anisotropy)                               \
    ADD(SamplerWrapModeX, Sampler, wrapModeX)                                 \
    ADD(SamplerWrapModeY, Sampler, wrapModeY)                                 \
    ADD(SamplerWrapModeZ, Sampler, wrapModeZ)                                 \
    ADD(SamplerBorderColor, Sampler, borderColor)                             \
    ADD(SamplerComparisonFunc, Sampler, comparisonFunc)                       \
    ADD(SamplerLodBias, Sampler, lodBias)                                     \
    ADD(SamplerMinLod, Sampler, minLod)                                       \
    ADD(SamplerMaxLod, Sampler, maxLod)                                       \
    ADD(BindingType, Binding, bindingType)                                    \
    ADD(BindingEditor, Binding, editor)                                       \
    ADD(BindingValues, Binding, values)                                       \
    ADD(BindingTextureId, Binding, textureId)                                 \
    ADD(BindingSamplerId, Binding, samplerId)                                 \
    ADD(BindingBufferId, Binding, bufferId)                                   \
    ADD(BindingBlockId, Binding, blockId)                                     \
    ADD(BindingAccelerationStructureId, Binding, accelerationStructureId)     \
    ADD(BindingBindingSetId, Binding, bindingSetId)                           \
    ADD(BindingBaseLevel, Binding, baseLevel)                                 \
    ADD(BindingLevelCount, Binding, levelCount)                               \
    ADD(BindingBaseLayer, Binding, baseLayer)                                 \
    ADD(BindingLayerCount, Binding, layerCount)                               \
    ADD(BindingLevel, Binding, level)                                         \
    ADD(BindingLayer, Binding, layer)                                         \
    ADD(BindingImageFormat, Binding, imageFormat)                             \
    ADD(BindingSubroutine, Binding, subroutine)                               \
    ADD(AttributeFieldId, Attribute, fieldId)                                 \
    ADD(AttributeNormalize, Attribute, normalize)                             \
    ADD(AttributeDivisor, Attribute, divisor)                                 \
    ADD(AttachmentTextureId, Attachment, textureId)                           \
    ADD(AttachmentLevel, Attachment, level)                                   \
    ADD(AttachmentLayer, Attachment, layer)                                   \
    ADD(AttachmentBlendColorEq, Attachment, blendColorEq)                     \
    ADD(AttachmentBlendColorSource, Attachment, blendColorSource)             \
    ADD(AttachmentBlendColorDest, Attachment, blendColorDest)                 \
    ADD(AttachmentBlendAlphaEq, Attachment, blendAlphaEq)                     \
    ADD(AttachmentBlendAlphaSource, Attachment, blendAlphaSource)             \
    ADD(AttachmentBlendAlphaDest, Attachment, blendAlphaDest)                 \
    ADD(AttachmentColorWriteMask, Attachment, colorWriteMask)                 \
    ADD(AttachmentDepthComparisonFunc, Attachment, depthComparisonFunc)       \
    ADD(AttachmentDepthOffsetSlope, Attachment, depthOffsetSlope)             \
    ADD(AttachmentDepthOffsetConstant, Attachment, depthOffsetConstant)       \
    ADD(AttachmentDepthClamp, Attachment, depthClamp)                         \
    ADD(AttachmentDepthWrite, Attachment, depthWrite)                         \
    ADD(AttachmentStencilFrontComparisonFunc, Attachment,                     \
        stencilFrontComparisonFunc)                                           \
    ADD(AttachmentStencilFrontReference, Attachment, stencilFrontReference)   \
    ADD(AttachmentStencilFrontReadMask, Attachment, stencilFrontReadMask)     \
    ADD(AttachmentStencilFrontFailOp, Attachment, stencilFrontFailOp)         \
    ADD(AttachmentStencilFrontDepthFailOp, Attachment,                        \
        stencilFrontDepthFailOp)                                              \
    ADD(AttachmentStencilFrontDepthPassOp, Attachment,                        \
        stencilFrontDepthPassOp)                                              \
    ADD(AttachmentStencilFrontWriteMask, Attachment, stencilFrontWriteMask)   \
    ADD(AttachmentStencilBackComparisonFunc, Attachment,                      \
        stencilBackComparisonFunc)                                            \
    ADD(AttachmentStencilBackReference, Attachment, stencilBackReference)     \
    ADD(AttachmentStencilBackReadMask, Attachment, stencilBackReadMask)       \
    ADD(AttachmentStencilBackFailOp, Attachment, stencilBackFailOp)           \
    ADD(AttachmentStencilBackDepthFailOp, Attachment, stencilBackDepthFailOp) \
    ADD(AttachmentStencilBackDepthPassOp, Attachment, stencilBackDepthPassOp) \
    ADD(AttachmentStencilBackWriteMask, Attachment, stencilBackWriteMask)     \
    ADD(TargetFrontFace, Target, frontFace)                                   \
    ADD(TargetCullMode, Target, cullMode)                                     \
    ADD(TargetPolygonMode, Target, polygonMode)                               \
    ADD(TargetLogicOperation, Target, logicOperation)                         \
    ADD(TargetBlendConstant, Target, blendConstant)                           \
    ADD(TargetDefaultWidth, Target, defaultWidth)                             \
    ADD(TargetDefaultHeight, Target, defaultHeight)                           \
    ADD(TargetDefaultLayers, Target, defaultLayers)                           \
    ADD(TargetDefaultSamples, Target, defaultSamples)                         \
    ADD(CallGroupProgramId, CallGroup, programId)                             \
    ADD(CallGroupTargetId, CallGroup, targetId)                               \
    ADD(CallGroupVertexStreamId, CallGroup, vertexStreamId)                   \
    ADD(CallGroupIndexBufferBlockId, CallGroup, indexBufferBlockId)           \
    ADD(CallGroupId, Call, callGroupId)                                       \
    ADD(CallChecked, Call, checked)                                           \
    ADD(CallType, Call, callType)                                             \
    ADD(CallCode, Call, code)                                                 \
    ADD(CallProgramId, Call, programId)                                       \
    ADD(CallShaderTableId, Call, shaderTableId)                               \
    ADD(CallTargetId, Call, targetId)                                         \
    ADD(CallVertexStreamId, Call, vertexStreamId)                             \
    ADD(CallPrimitiveType, Call, primitiveType)                               \
    ADD(CallPatchVertices, Call, patchVertices)                               \
    ADD(CallCount, Call, count)                                               \
    ADD(CallFirst, Call, first)                                               \
    ADD(CallIndexBufferBlockId, Call, indexBufferBlockId)                     \
    ADD(CallBaseVertex, Call, baseVertex)                                     \
    ADD(CallInstanceCount, Call, instanceCount)                               \
    ADD(CallBaseInstance, Call, baseInstance)                                 \
    ADD(CallIndirectBufferBlockId, Call, indirectBufferBlockId)               \
    ADD(CallDrawCount, Call, drawCount)                                       \
    ADD(CallWorkGroups, Call, workGroups)                                     \
    ADD(CallLaunchSize, Call, launchSize)                                     \
    ADD(CallBufferId, Call, bufferId)                                         \
    ADD(CallFromBufferId, Call, fromBufferId)                                 \
    ADD(CallTextureId, Call, textureId)                                       \
    ADD(CallFromTextureId, Call, fromTextureId)                               \
    ADD(CallClearColor, Call, clearColor)                                     \
    ADD(CallClearDepth, Call, clearDepth)                                     \
    ADD(CallClearStencil, Call, clearStencil)                                 \
    ADD(CallExecuteOn, Call, executeOn)                                       \
    ADD(CallCondition, Call, condition)                                       \
    ADD(InstanceGeometrySetId, Instance, geometrySetId)                       \
    ADD(InstanceTransform, Instance, transform)                               \
    ADD(InstanceShaderInstanceId, Instance, shaderInstanceId)                 \
    ADD(InstanceVisibilityMask, Instance, visibilityMask)                     \
    ADD(InstanceHitGroupRecordOffset, Instance, hitGroupRecordOffset)         \
    ADD(InstanceTriangleCulling, Instance, triangleCulling)                   \
    ADD(InstanceFrontFace, Instance, frontFace)                               \
    ADD(InstanceOpacityMode, Instance, opacityMode)                           \
    ADD(GeometryType, Geometry, geometryType)                                 \
    ADD(GeometryVertexBufferBlockId, Geometry, vertexBufferBlockId)           \
    ADD(GeometryIndexBufferBlockId, Geometry, indexBufferBlockId)             \
    ADD(GeometryTransformBufferBlockId, Geometry, transformBufferBlockId)     \
    ADD(GeometryCount, Geometry, count)                                       \
    ADD(GeometryOffset, Geometry, offset)                                     \
    ADD(GeometryOpaque, Geometry, opaque)                                     \
    ADD(GeometryNoDuplicateAnyHitInvocation, Geometry,                        \
        noDuplicateAnyHitInvocation)

template <typename T>
auto fromVariant(const QVariant &v)
    -> std::enable_if_t<std::is_enum<T>::value, T>
{
    // check if it is a valid key string
    const auto metaEnum = QMetaEnum::fromType<T>();
    const auto string = v.toString();
    auto ok = false;
    auto value = metaEnum.keyToValue(qPrintable(string), &ok);
    if (ok)
        return static_cast<T>(value);

    // check if it is already a valid value
    if (metaEnum.valueToKey(v.toInt()))
        return static_cast<T>(v.toInt());

    Q_ASSERT(!"not a valid enum value");
    return static_cast<T>(metaEnum.value(0));
}

template <typename T>
auto fromVariant(const QVariant &v)
    -> std::enable_if_t<!std::is_enum<T>::value, T>;

template <>
inline int fromVariant<int>(const QVariant &v)
{
    return v.toInt();
}

template <>
inline unsigned int fromVariant<unsigned int>(const QVariant &v)
{
    return v.toUInt();
}

template <>
inline double fromVariant<double>(const QVariant &v)
{
    return v.toDouble();
}

template <>
inline bool fromVariant<bool>(const QVariant &v)
{
    return v.toBool();
}

template <>
inline QString fromVariant<QString>(const QVariant &v)
{
    return v.toString();
}

template <>
inline QStringList fromVariant<QStringList>(const QVariant &v)
{
    return v.toStringList();
}

template <>
inline QVariantMap fromVariant<QVariantMap>(const QVariant &v)
{
    return v.toMap();
}

template <>
inline QColor fromVariant<QColor>(const QVariant &v)
{
    return QColor(v.toString());
}

template <typename F>
void forEachItem(const Item &item, const F &function)
{
    function(item);
    for (const auto *child : std::as_const(item.items))
        forEachItem(*child, function);
}

template <typename T>
auto toJsonValue(const T &v)
    -> std::enable_if_t<!std::is_enum<T>::value, JsonValue>
{
    return v;
}

template <typename T>
auto toJsonValue(const T &v)
    -> std::enable_if_t<std::is_enum<T>::value, JsonValue>
{
    return QMetaEnum::fromType<T>().valueToKey(static_cast<int>(v));
}

template <>
inline JsonValue toJsonValue(const QStringList &v)
{
    auto array = JsonArray();
    for (const auto &value : v)
        array.push_back(value);
    return array;
}

template <>
inline JsonValue toJsonValue(const unsigned int &v)
{
    return static_cast<int>(v);
}

template <>
inline JsonValue toJsonValue(const QColor &v)
{
    return v.name(QColor::HexArgb);
}

template <>
inline JsonValue toJsonValue(const QVariantMap &v)
{
    return jsonFromVariant(v);
}
