#include "Message.h"
#include "FileDialog.h"
#include <QApplication>

MessageSeverity getMessageSeverity(const Message &message)
{
    using enum MessageType;
    switch (message.type) {
    case UniformNotSet:
    case UniformComponentMismatch:
    case ShaderWarning:
    case ScriptWarning:
    case TooManyPrintfCalls:       return MessageSeverity::Warning;

    case ShaderInfo:
    case ScriptMessage: return MessageSeverity::Info;

    default: return MessageSeverity::Error;
    }
}

QString getMessageSeverityText(const Message &message)
{
    switch (getMessageSeverity(message)) {
    case MessageSeverity::Error:   return "ERROR";
    case MessageSeverity::Warning: return "WARNING";
    case MessageSeverity::Info:    return "INFO";
    }
    return "";
}

static QString messageText(const Message &message)
{
#define tr qApp->tr
    using enum MessageType;
    switch (message.type) {
    case None:
    case ShaderInfo:
    case ShaderWarning:
    case ShaderError:
    case ScriptError:
    case ScriptWarning:
    case ScriptMessage: return message.text;

    case NotImplemented:
        return tr("Not implemented")
            + (!message.text.isEmpty()
                    ? QStringLiteral(": %1").arg(message.text)
                    : "");
    case SpirvCrossError: return tr("Spirv-Cross Error: %1").arg(message.text);
    case OpenGLVersionNotAvailable:
        return tr("The required OpenGL version %1 is not available")
            .arg(message.text);
    case VulkanNotAvailable:
        return tr("Vulkan is not available")
            + (!message.text.isEmpty()
                    ? QStringLiteral(" (%1)").arg(message.text)
                    : "");
    case Direct3DNotAvailable:
        return tr("Direct3D is not available")
            + (!message.text.isEmpty()
                    ? QStringLiteral(" (%1)").arg(message.text)
                    : "");
    case LoadingFileFailed:
        if (!message.fileName.isEmpty())
            return tr("Loading file failed")
                + (!message.text.isEmpty()
                        ? tr(": %1").arg(message.text)
                        : QString());
        if (message.text.isEmpty())
            return tr("No file set");
        return tr("Loading file '%1' failed")
            .arg(FileDialog::getFileTitle(message.text));
    case ConvertingFileFailed:
        return tr("Converting file '%1' failed")
            .arg(FileDialog::getFileTitle(message.text));
    case UnsupportedShaderType:    return tr("Unsupported shader type");
    case ProgramHasNoShader:       return tr("Program has no shader");
    case UnsupportedTextureFormat: return tr("Unsupported texture format");
    case CreatingTargetFailed:
        return tr("Creating target failed")
            + (!message.text.isEmpty() ? " (" + message.text + ")" : QString());
    case CreatingTextureFailed:  return tr("Creating texture failed");
    case UploadingImageFailed:   return tr("Uploading image failed");
    case DownloadingImageFailed: return tr("Downloading image failed");
    case UniformNotSet:          return tr("Uniform '%1' not set").arg(message.text);
    case BufferNotSet:           return tr("Buffer '%1' not set").arg(message.text);
    case TextureSamplerNotSet:
        return tr("Sampler for texture '%1' not set").arg(message.text);
    case TextureNotSet:          return tr("Texture '%1' not set").arg(message.text);
    case SamplerNotSet:          return tr("Sampler '%1' not set").arg(message.text);
    case CantSampleAttachment:
        return tr("Cannot sample attachment '%1'").arg(message.text);
    case ImageNotSet: return tr("Image '%1' not set").arg(message.text);
    case SubroutineNotSet:
        return tr("Subroutine '%1' not set").arg(message.text);
    case AttributeNotSet:           return tr("Attribute '%1' not set").arg(message.text);
    case CallFailed:                return tr("Call failed: %1").arg(message.text);
    case InvalidHistoryIndex: return tr("History index outside the configured range");
    case InvalidHistoryLength: return tr("History length must be 1 to 1000 and agree across all advances of this resource");
    case InvalidTextureView: return tr("Invalid mip level or array layer range");
    case OverlappingTextureViews: return tr("Texture view overlaps a writable view in this call");
    case InvalidMipLevels: return tr("Invalid mip level count (expected 0 to %1)").arg(message.text);
    case GeneratingMipmapsFailed: return tr("Generating mipmaps failed or is unsupported for this format");
    case ClearingTextureFailed:     return tr("Clearing texture failed");
    case CopyingTextureFailed:      return tr("Copying texture failed");
    case SwappingTexturesFailed:    return tr("Swapping textures failed");
    case SwappingBuffersFailed:     return tr("Swapping buffers failed");
    case ProgramNotAssigned:        return tr("No program set");
    case TargetNotAssigned:         return tr("No target set");
    case IndexBufferNotAssigned:    return tr("No index buffer set");
    case IndirectBufferNotAssigned: return tr("No indirect buffer set");
    case AccelerationStructureNotAssigned:
        return tr("No acceleration structure set");
    case ResourceNotAssigned: return tr("Select a texture or buffer");
    case IncompatibleResources: return tr("Select two different textures or two different buffers");
    case TextureNotAssigned: return tr("No texture set");
    case BufferNotAssigned:  return tr("No buffer set");
    case InvalidSubroutine:
        return tr("Invalid subroutine '%1'").arg(message.text);
    case ImageFormatNotBindable: return tr("Image format not bindable");
    case UniformComponentMismatch:
        return tr("Uniform component mismatch %1").arg(message.text);
    case InvalidIncludeDirective: return tr("Invalid #include directive");
    case IncludableNotFound:
        return tr("Includable shader '%1' not found").arg(message.text);
    case RecursiveInclude:
        return tr("Recursive #include '%1'").arg(message.text);
    case InvalidCallGroup:
        return tr("Call group must refer to an earlier group in scope");
    case InvalidBindingSet:
        return tr("Binding set must refer to an earlier set in scope");
    case InvalidAttribute: return tr("Invalid stream attribute");
    case InvalidIndexType:
        return tr("Invalid index type (%1)").arg(message.text);
    case InvalidIndirectStride:
        return tr("Invalid indirect stride (%1)").arg(message.text);
    case InvalidGeometryStride:
        return tr("Invalid geometry stride (%1)").arg(message.text);
    case InvalidShaderTypeForCall: return tr("Invalid shader type for call");
    case CountExceeded:
        return tr("Maximum count exceeded (%1)").arg(message.text);
    case TooManyPrintfCalls: return tr("Too many printf calls");
    case RenderingFailed:    return tr("Rendering failed: %1").arg(message.text);
    case MoreThanOneDepthStencilAttachment:
        return tr("Only a single depth or stencil attachment is supported");
    case TooManyColorAttachments: return tr("Too many color attachments");
    case IncompatibleBindings:
        return tr("Incompatible assignment to the same set/binding %1")
            .arg(message.text);
    case CreatingPipelineFailed: return tr("Creating pipeline failed");
    case OpenGLRendererRequiresGLSL:
        return tr("The OpenGL driver can only compile GLSL shaders");
    case OpenGLRequiresCombinedTextureSamplers:
        return tr("OpenGL requires combined texture/samplers");
    case SampleCountMismatch:
        return tr("Sample count of attachments does not match");
    case MaxSampleCountExceeded:
        return tr("Maximum sample count exceeded (%1)").arg(message.text);
    case MaxPushConstantSizeExceeded:
        return tr("Maximum push constant size exceeded (%1)").arg(message.text);
    case MaxVariableBindGroupEntriesExceeded:
        return tr("Maximum variable binding group entries exceeded (%1)")
            .arg(message.text);
    case OnlyLastBindingMayBeUnsizedArray:
        return tr("Only the last binding may be an unsized array (%1)")
            .arg(message.text);
    case RayTracingNotAvailable:     return tr("Raytracing not available");
    case FeatureNotSupported:
        return tr("Feature not supported: %1").arg(message.text);
    case MeshShadersNotAvailable:    return tr("Mesh Shaders not available");
    case ShaderCompilerNotAvailable: return tr("Shader compiler not available");
    case InvalidCommandlineArguments:
        return tr("Invalid argument: %1").arg(message.text);
    }
    return message.text;
#undef tr
}

QString getMessageText(const Message &message)
{
    if (message.callPath.isEmpty())
        return messageText(message);
    return message.callPath + QStringLiteral(" / ") + messageText(message);
}
