#pragma once

#include <QString>
#include <memory>

using ItemId = int;
using MessageId = qulonglong;

enum class MessageType {
    None,
    NotImplemented,
    OpenGLVersionNotAvailable,
    VulkanNotAvailable,
    Direct3DNotAvailable,
    LoadingFileFailed,
    ConvertingFileFailed,
    UnsupportedShaderType,
    ProgramHasNoShader,
    UnsupportedTextureFormat,
    CreatingTargetFailed,
    CreatingTextureFailed,
    UploadingImageFailed,
    DownloadingImageFailed,
    UniformNotSet,
    BufferNotSet,
    TextureNotSet,
    TextureSamplerNotSet,
    SamplerNotSet,
    ImageNotSet,
    SubroutineNotSet,
    AttributeNotSet,
    ShaderInfo,
    ShaderWarning,
    ShaderError,
    CallFailed,
    InvalidMipLevels,
    InvalidHistoryIndex,
    InvalidHistoryLength,
    InvalidTextureView,
    OverlappingTextureViews,
    GeneratingMipmapsFailed,
    ClearingTextureFailed,
    CopyingTextureFailed,
    ScriptError,
    ScriptWarning,
    ScriptMessage,
    ProgramNotAssigned,
    TargetNotAssigned,
    IndexBufferNotAssigned,
    IndirectBufferNotAssigned,
    AccelerationStructureNotAssigned,
    ResourceNotAssigned,
    IncompatibleResources,
    TextureNotAssigned,
    BufferNotAssigned,
    SwappingTexturesFailed,
    SwappingBuffersFailed,
    InvalidAttribute,
    InvalidBindingSet,
    InvalidCallGroup,
    InvalidSubroutine,
    InvalidIndexType,
    InvalidIndirectStride,
    InvalidGeometryStride,
    InvalidShaderTypeForCall,
    ImageFormatNotBindable,
    CountExceeded,
    UniformComponentMismatch,
    InvalidIncludeDirective,
    IncludableNotFound,
    RecursiveInclude,
    TooManyPrintfCalls,
    RenderingFailed,
    MoreThanOneDepthStencilAttachment,
    TooManyColorAttachments,
    IncompatibleBindings,
    CreatingPipelineFailed,
    OpenGLRendererRequiresGLSL,
    OpenGLRequiresCombinedTextureSamplers,
    CantSampleAttachment,
    SampleCountMismatch,
    MaxSampleCountExceeded,
    MaxPushConstantSizeExceeded,
    MaxVariableBindGroupEntriesExceeded,
    OnlyLastBindingMayBeUnsizedArray,
    RayTracingNotAvailable,
    FeatureNotSupported,
    MeshShadersNotAvailable,
    SpirvCrossError,
    ShaderCompilerNotAvailable,
    InvalidCommandlineArguments,
};

struct Message
{
    MessageId id;
    MessageType type;
    QString text;
    ItemId itemId;
    QString fileName;
    int line;
    QString callPath;
};

using MessagePtr = std::shared_ptr<const Message>;

enum class MessageSeverity {
    Error,
    Warning,
    Info,
};

MessageSeverity getMessageSeverity(const Message &message);
QString getMessageSeverityText(const Message &message);
QString getMessageText(const Message &message);
