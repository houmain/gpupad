#include "GLCall.h"
#include "render/EvaluatedProperties.h"
#include "render/Inspector.h"
#include "GLBuffer.h"
#include "GLDevice.h"
#include "GLProgram.h"
#include "GLStream.h"
#include "GLTarget.h"
#include "GLTexture.h"
#include <cmath>

namespace {
    QStringView getBaseName(QStringView name)
    {
        if (!name.endsWith(']'))
            return name;
        if (auto bracket = name.lastIndexOf('['))
            return getBaseName(name.left(bracket));
        return { };
    }

    std::vector<int> getArrayIndices(QStringView name)
    {
        auto result = std::vector<int>();
        while (name.endsWith(']')) {
            const auto pos = name.lastIndexOf('[');
            if (pos < 0)
                break;
            const auto index = name.mid(pos + 1, name.size() - pos - 2).toInt();
            result.insert(result.begin(), index);
            name = name.left(pos);
        }
        return result;
    }

    std::pair<int, int> getValuesOffsetCount(
        const std::vector<int> &uniformIndices,
        const std::vector<int> &bindingIndices, int arraySize)
    {
        // bindings can only less specific (contain more values)
        if (bindingIndices.size() >= uniformIndices.size())
            return { };

        // but the specified indices must match
        if (!std::equal(bindingIndices.begin(), bindingIndices.end(),
                uniformIndices.begin()))
            return { };

        auto offset = 0;
        auto count = 1;
        if (uniformIndices.size() == 2 && bindingIndices.size() == 1) {
            offset += uniformIndices[1];
        } else if (uniformIndices.size() == 2 && bindingIndices.size() == 0) {
            offset += uniformIndices[0] * arraySize + uniformIndices[1];
        } else if (uniformIndices.size() == 1 && bindingIndices.size() == 0) {
            offset += uniformIndices[0];
        } else {
            Q_ASSERT(!"higher dimensions are not supported yet");
            return { };
        }
        return { offset, count };
    }

    GLint getMinFilter(const Sampler &sampler)
    {
        const auto linear = (sampler.minFilter == Sampler::Filter::Linear);
        switch (sampler.mipFilter) {
        case Sampler::MipFilter::Disabled: return linear ? GL_LINEAR : GL_NEAREST;
        case Sampler::MipFilter::Nearest:
            return linear ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
        case Sampler::MipFilter::Linear:
            return linear ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR;
        }
        Q_UNREACHABLE();
    }
} // namespace

GLCall::GLCall(const Call &call, const Session &session)
    : PipelineBase(call.id)
    , mCall(call)
    , mKind(getKind(call))
{
    Q_UNUSED(session)
}

GLCall::~GLCall() = default;

void GLCall::setProgram(GLProgram *program)
{
    if (mKind.draw || mKind.compute)
        mProgram = program;

    if (mProgram)
        mUsedItems += mProgram->usedItems();
}

void GLCall::setTarget(GLTarget *target)
{
    mTarget = target;
}

void GLCall::setVextexStream(GLStream *stream)
{
    mVertexStream = stream;
}

void GLCall::setIndexBuffer(GLBuffer *indices, const Block &block,
    BlockLayout layout)
{
    mIndices = IndexLayout(block, layout, mUsedItems);
    if (!getIndexType()) {
        mMessages.insert(block.id, MessageType::InvalidIndexType,
            QStringLiteral("%1 bytes").arg(mIndices.indexSize));
        return;
    }
    mIndexBuffer = indices;
}

GLenum GLCall::getIndexType() const
{
    switch (mIndices.indexSize) {
    case 1:  return GL_UNSIGNED_BYTE;
    case 2:  return GL_UNSIGNED_SHORT;
    case 4:  return GL_UNSIGNED_INT;
    default: return GL_NONE;
    }
}

int GLCall::getMaxElementCount() const
{
    if (mKind.indexed)
        return mIndices.count;
    if (mVertexStream)
        return mVertexStream->maxElementCount();
    return -1;
}

void GLCall::setIndirectBuffer(GLBuffer *commands, const Block &block,
    int offset)
{
    if (!mKind.indirect)
        return;

    mUsedItems += block.id;
    mUsedItems += block.parent->id;
    for (auto field : block.items)
        mUsedItems += field->id;

    mIndirectStride = getBlockStride(block);
    const auto expectedStride = getIndirectCommandSize(mCall.callType);
    if (mIndirectStride != expectedStride) {
        mMessages.insert(block.id, MessageType::InvalidIndirectStride,
            QStringLiteral("%1/%2 bytes")
                .arg(mIndirectStride)
                .arg(expectedStride));
        return;
    }

    mIndirectBuffer = commands;
    mIndirectOffset = std::max(0, offset);
}

void GLCall::setBuffers(GLBuffer *buffer, GLBuffer *fromBuffer)
{
    mBuffer = buffer;
    mFromBuffer = fromBuffer;
}

void GLCall::setTextures(GLTexture *texture, GLTexture *fromTexture)
{
    mTexture = texture;
    mFromTexture = fromTexture;
}

void GLCall::execute(GLContext &context, Bindings &&bindings,
    MessageList &messages, ScriptEngine &scriptEngine)
{
    if (mProgram) {
        if (validateShaderTypes() && mProgram->bind(context)) {
            if (auto inspected = InspectedCall::current;
                inspected && inspected->programInterface.isEmpty()) {
                inspected->addReflection(mProgram->reflection());
                auto uniforms = QJsonArray();
                for (const auto &uniform : mProgram->uniforms())
                    uniforms.append(QJsonObject{ { "name", uniform.name },
                        { "dataType", static_cast<int>(uniform.dataType) },
                        { "arraySize", uniform.arraySize } });
                inspected->programInterface["uniforms"] = uniforms;
            }
            // Creating a target attachment may bind its texture on the active
            // texture unit. Do that before sampler bindings are installed.
            if (mKind.draw && mTarget
                && (!bindings.resolveAttachments(mTarget->attachments(), scriptEngine, messages)
                    || !mTarget->bind(context))) {
                mProgram->unbind(context);
                return;
            }
            setBindings(std::move(bindings));
            if (updateBindings(context, scriptEngine))
                execute(context, messages, scriptEngine);
            mProgram->unbind(context);
        } else if (auto inspected = InspectedCall::current) {
            inspected->status = "Failed";
        }
    } else {
        execute(context, messages, scriptEngine);
    }
}

void GLCall::execute(GLContext &gl, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    if (mKind.draw || mKind.compute) {
        if (!mProgram) {
            messages.insert(mCall.id, MessageType::ProgramNotAssigned);
            return;
        }
    }

    if (mKind.draw) {
        if (!mTarget) {
            messages.insert(mCall.id, MessageType::TargetNotAssigned);
            return;
        }
        mUsedItems += mTarget->usedItems();
    }

    if (mKind.indexed && !mIndexBuffer) {
        messages.insert(mCall.id, MessageType::IndexBufferNotAssigned);
        return;
    }

    if (mKind.indirect && !mIndirectBuffer) {
        messages.insert(mCall.id, MessageType::IndirectBufferNotAssigned);
        return;
    }

    switch (mCall.callType) {
    case Call::CallType::Invoke:
    case Call::CallType::Evaluate: Q_UNREACHABLE();
    case Call::CallType::Draw:
    case Call::CallType::DrawIndexed:
    case Call::CallType::DrawIndirect:
    case Call::CallType::DrawIndexedIndirect:
    case Call::CallType::DrawMeshTasks:
    case Call::CallType::DrawMeshTasksIndirect:
        executeDraw(gl, messages, scriptEngine);
        break;
    case Call::CallType::Compute:
    case Call::CallType::ComputeIndirect:
    case Call::CallType::ComputeSound:
        executeCompute(gl, messages, scriptEngine);
        break;
    case Call::CallType::TraceRays:
    case Call::CallType::TraceRaysIndirect:
        messages.insert(mCall.id, MessageType::RayTracingNotAvailable);
        break;
    case Call::CallType::GenerateMipmaps:
        if (!mTexture) {
            messages.insert(mCall.id, MessageType::TextureNotAssigned);
        } else {
            if (!mTexture->generateMipmaps(gl))
                messages.insert(mCall.id, MessageType::GeneratingMipmapsFailed);
            mUsedItems += mTexture->usedItems();
        }
        break;
    case Call::CallType::ClearTexture: executeClearTexture(gl, messages); break;
    case Call::CallType::CopyTexture:  executeCopyTexture(gl, messages); break;
    case Call::CallType::ClearBuffer:  executeClearBuffer(gl, messages); break;
    case Call::CallType::CopyBuffer:   executeCopyBuffer(gl, messages); break;
    case Call::CallType::SwapTextures: executeSwapTextures(gl, messages); break;
    case Call::CallType::SwapBuffers:  executeSwapBuffers(messages); break;
    }

    gl.glMemoryBarrier(GL_ALL_BARRIER_BITS);

    if (auto errorMessage = gl.getLastGLError(); !errorMessage.isEmpty())
        messages.insert(mCall.id, MessageType::CallFailed, errorMessage);
}

void GLCall::executeDraw(GLContext &gl, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    const auto first = scriptEngine.evaluateUInt(mCall.first, mCall.id);
    const auto maxElementCount = getMaxElementCount();
    const auto count = (mKind.indirect || mKind.mesh ? 1
            : !mCall.count.isEmpty()
            ? scriptEngine.evaluateUInt(mCall.count, mCall.id)
            : std::max(maxElementCount - static_cast<int>(first), 0));
    const auto instanceCount =
        scriptEngine.evaluateUInt(mCall.instanceCount, mCall.id);
    const auto baseVertex =
        scriptEngine.evaluateUInt(mCall.baseVertex, mCall.id);
    const auto baseInstance =
        scriptEngine.evaluateUInt(mCall.baseInstance, mCall.id);
    const auto drawCount = scriptEngine.evaluateUInt(mCall.drawCount, mCall.id);
    if (auto inspected = InspectedCall::current)
        inspected->setDrawParameters(first, count, instanceCount, baseVertex,
            baseInstance, drawCount);
    const auto indexType = getIndexType();

    if (!count)
        return;

    if (maxElementCount >= 0
        && first + count > static_cast<uint32_t>(maxElementCount)) {
        mMessages.insert(mCall.id, MessageType::CountExceeded,
            first ? QStringLiteral("%1 + %2 > %3")
                        .arg(first)
                        .arg(count)
                        .arg(maxElementCount)
                  : QStringLiteral("%1 > %2").arg(count).arg(maxElementCount));
        return;
    }

    if (!bindVertexStream(gl))
        return;

    selectSubroutines(gl);

    if (!mTarget->bind(gl)) {
        unbindVertexStream(gl);
        return;
    }

    if (mIndexBuffer)
        mIndexBuffer->bindReadOnly(gl, GL_ELEMENT_ARRAY_BUFFER);

    if (mIndirectBuffer)
        mIndirectBuffer->bindReadOnly(gl, GL_DRAW_INDIRECT_BUFFER);

    if (mCall.primitiveType == Call::PrimitiveType::Patches)
        gl.glPatchParameteri(GL_PATCH_VERTICES,
            inspectParameter(CallParameter::PatchVertices, scriptEngine.evaluateInt(mCall.patchVertices, mCall.id)));

    if (mCall.callType == Call::CallType::Draw) {
        // DrawArrays(InstancedBaseInstance)
        if (!baseInstance) {
            gl.glDrawArraysInstanced(mCall.primitiveType, first, count,
                instanceCount);
        } else {
            gl.glDrawArraysInstancedBaseInstance(mCall.primitiveType, first,
                count, instanceCount, static_cast<GLuint>(baseInstance));
        }
    } else if (mCall.callType == Call::CallType::DrawIndexed && indexType) {
        // DrawElements(InstancedBaseVertexBaseInstance)
        const auto offset = reinterpret_cast<void *>(static_cast<intptr_t>(
            mIndices.offset + first * mIndices.indexSize));
        if (!baseVertex && !baseInstance) {
            gl.glDrawElementsInstanced(mCall.primitiveType, count, indexType,
                offset, instanceCount);
        } else {
            gl.glDrawElementsInstancedBaseVertexBaseInstance(
                mCall.primitiveType, count, indexType, offset, instanceCount,
                baseVertex, static_cast<GLuint>(baseInstance));
        }
    } else if (mCall.callType == Call::CallType::DrawIndirect) {
        // (Multi)DrawArraysIndirect
        const auto offset =
            reinterpret_cast<void *>(static_cast<intptr_t>(mIndirectOffset));
        if (drawCount == 1) {
            gl.glDrawArraysIndirect(mCall.primitiveType, offset);
        } else {
            gl.glMultiDrawArraysIndirect(mCall.primitiveType, offset, drawCount,
                mIndirectStride);
        }
    } else if (mCall.callType == Call::CallType::DrawIndexedIndirect
        && indexType) {
        // (Multi)DrawElementsIndirect
        const auto offset =
            reinterpret_cast<void *>(static_cast<intptr_t>(mIndirectOffset));
        if (drawCount == 1) {
            gl.glDrawElementsIndirect(mCall.primitiveType, indexType, offset);
        } else {
            gl.glMultiDrawElementsIndirect(mCall.primitiveType, indexType,
                offset, drawCount, mIndirectStride);
        }
    } else if (mCall.callType == Call::CallType::DrawMeshTasks) {
        static auto glDrawMeshTasksNV =
            gl.getProcAddress<PFNGLDRAWMESHTASKSNVPROC>("glDrawMeshTasksNV");
        const auto [x, y, z] =
            evaluateDispatch(mCall, scriptEngine, mProgram->localSize());
        if (!x || !y || !z) {
            // A zero-sized dimension dispatches no work.
        } else if (glDrawMeshTasksNV && y == 1 && z == 1) {
            glDrawMeshTasksNV(0, x);
        } else {
            messages.insert(mCall.id, MessageType::UnsupportedShaderType);
        }
    } else if (mCall.callType == Call::CallType::DrawMeshTasksIndirect) {
        // NV_mesh_shader uses a two-field, one-dimensional command that cannot
        // represent GPUpad's three-dimensional mesh-task command.
        messages.insert(mCall.id, MessageType::UnsupportedShaderType);
    }

    unbindVertexStream(gl);

    if (mIndirectBuffer)
        mIndirectBuffer->unbind(gl, GL_DRAW_INDIRECT_BUFFER);

    if (mIndexBuffer)
        mIndexBuffer->unbind(gl, GL_ELEMENT_ARRAY_BUFFER);
}

void GLCall::executeCompute(GLContext &gl, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    if (mIndirectBuffer)
        mIndirectBuffer->bindReadOnly(gl, GL_DISPATCH_INDIRECT_BUFFER);

    if (mCall.callType == Call::CallType::ComputeSound) {
        gl.glDispatchCompute(gl.soundWorkGroupCount, 1, 1);
    } else if (mCall.callType == Call::CallType::Compute) {
        const auto [x, y, z] =
            evaluateDispatch(mCall, scriptEngine, mProgram->localSize());
        gl.glDispatchCompute(x, y, z);
    } else if (mCall.callType == Call::CallType::ComputeIndirect) {
        gl.glDispatchComputeIndirect(mIndirectOffset);
    }

    if (mIndirectBuffer)
        mIndirectBuffer->unbind(gl, GL_DISPATCH_INDIRECT_BUFFER);
}

void GLCall::executeClearTexture(GLContext &gl, MessageList &messages)
{
    if (!mTexture) {
        messages.insert(mCall.id, MessageType::TextureNotAssigned);
        return;
    }

    auto color = std::array<double, 4>{ mCall.clearColor.redF(),
        mCall.clearColor.greenF(), mCall.clearColor.blueF(),
        mCall.clearColor.alphaF() };

    const auto sampleType = getTextureSampleType(mTexture->format());
    if (sampleType == TextureSampleType::Float) {
        const auto srgbToLinear = [](double s) {
            if (s > 0.0031308)
                return 1.055 * (std::pow(s, (1.0 / 2.4))) - 0.055;
            return 12.92 * s;
        };
        color[0] = srgbToLinear(color[0]);
        color[1] = srgbToLinear(color[1]);
        color[2] = srgbToLinear(color[2]);
    }

    if (!mTexture->clear(gl, color, mCall.clearDepth, mCall.clearStencil))
        messages.insert(mCall.id, MessageType::ClearingTextureFailed);

    mUsedItems += mTexture->usedItems();
}

void GLCall::executeCopyTexture(GLContext &gl, MessageList &messages)
{
    if (!mTexture || !mFromTexture) {
        messages.insert(mCall.id, MessageType::TextureNotAssigned);
        return;
    }
    if (!mTexture->copy(gl, *mFromTexture))
        messages.insert(mCall.id, MessageType::CopyingTextureFailed);

    mUsedItems += mTexture->usedItems();
    mUsedItems += mFromTexture->usedItems();
}

void GLCall::executeClearBuffer(GLContext &gl, MessageList &messages)
{
    if (!mBuffer) {
        messages.insert(mCall.id, MessageType::BufferNotAssigned);
        return;
    }
    mBuffer->clear(gl);
    mUsedItems += mBuffer->usedItems();
}

void GLCall::executeCopyBuffer(GLContext &gl, MessageList &messages)
{
    if (!mBuffer || !mFromBuffer) {
        messages.insert(mCall.id, MessageType::BufferNotAssigned);
        return;
    }
    mBuffer->copy(gl, *mFromBuffer);
    mUsedItems += mBuffer->usedItems();
    mUsedItems += mFromBuffer->usedItems();
}

void GLCall::executeSwapTextures(GLContext &gl, MessageList &messages)
{
    if (!mTexture || !mFromTexture) {
        messages.insert(mCall.id, MessageType::TextureNotAssigned);
        return;
    }
    if (!mTexture->swap(gl, *mFromTexture))
        messages.insert(mCall.id, MessageType::SwappingTexturesFailed);

    mUsedItems += mTexture->itemId();
    mUsedItems += mFromTexture->itemId();
}

void GLCall::executeSwapBuffers(MessageList &messages)
{
    if (!mBuffer || !mFromBuffer) {
        messages.insert(mCall.id, MessageType::BufferNotAssigned);
        return;
    }
    if (!mBuffer->swap(*mFromBuffer))
        messages.insert(mCall.id, MessageType::SwappingBuffersFailed);

    mUsedItems += mBuffer->itemId();
    mUsedItems += mFromBuffer->itemId();
}

bool GLCall::validateShaderTypes()
{
    if (!mProgram)
        return false;
    for (const auto &shader : mProgram->shaders())
        if (!callTypeSupportsShaderType(mCall.callType, shader.type())) {
            mMessages.insert(mCall.id, MessageType::InvalidShaderTypeForCall);
            return false;
        }
    return true;
}

bool GLCall::updateBindings(GLContext &gl, ScriptEngine &scriptEngine)
{
    if (!mProgram)
        return false;

    const auto &reflection = mProgram->reflection();

    auto canRender = true;
    for (const auto &desc : reflection.descriptorBindings()) {
        if (!desc.accessed)
            continue;

        auto arrayElement = uint32_t{ };
        forEachArrayElementRec(desc, 0, arrayElement,
            [&](SpvReflectDescriptorBinding desc, uint32_t arrayElement,
                bool *variableLengthArrayDone) {
                if (auto call = InspectedCall::current) {
                    using Type = Binding::BindingType;
                    if (isBufferBinding(desc.descriptor_type)) {
                        // Each array element has its own block binding point.
                        if (desc.array.dims_count)
                            desc.binding = mProgram->getDescriptorBindingPoint(desc, arrayElement).index;
                        call->addDescriptor(Type::Buffer, desc.type_description->type_name,
                            reflection, desc);
                    } else {
                        call->addDescriptor(desc.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE
                                ? Type::Image : Type::Texture,
                            desc.name, reflection, desc, arrayElement);
                    }
                }
                const auto message = applyBinding(desc, arrayElement,
                    (variableLengthArrayDone ? true : false), gl, scriptEngine);

                const auto failed = (message != MessageType::None);
                if (variableLengthArrayDone && failed) {
                    *variableLengthArrayDone = true;
                    if (message == MessageType::TextureNotSet
                        || message == MessageType::SamplerNotSet
                        || message == MessageType::BufferNotSet)
                        return;
                }

                if (failed) {
                    auto name = desc.name;
                    if (isBufferBinding(desc.descriptor_type))
                        name = desc.type_description->type_name;
                    mMessages.insert(mItemId, message, name);
                    canRender = false;
                }
            });
    }

    for (const auto &uniform : mProgram->uniforms())
        applyUniformBindings(uniform, gl, scriptEngine);

    selectSubroutines(gl);

    return canRender;
}

MessageType GLCall::applyBinding(const SpvReflectDescriptorBinding &desc,
    uint32_t arrayElement, bool isVariableLengthArray, GLContext &gl,
    ScriptEngine &scriptEngine)
{
    switch (desc.descriptor_type) {
    case SPV_REFLECT_DESCRIPTOR_TYPE_UNIFORM_BUFFER:
        if (const auto bufferBinding =
                find(mBindings.buffers, desc.type_description->type_name)) {
            if (!bufferBinding->buffer)
                return MessageType::BufferNotSet;
            auto &buffer = static_cast<GLBuffer &>(*bufferBinding->buffer);
            useBinding(bufferBinding->bindingItemId);
            mUsedItems += bufferBinding->blockItemId;
            mUsedItems += buffer.usedItems();

            const auto [offset, size] =
                getBufferBindingOffsetSize(*bufferBinding);

            const auto [target, bindingPoint] =
                mProgram->getDescriptorBindingPoint(desc, arrayElement);
            buffer.bindIndexedRange(gl, target, bindingPoint, offset, size,
                true);
        } else {
            auto &buffer = mProgram->getDynamicUniformBuffer(
                desc.type_description->type_name, desc.block.size);

            Q_ASSERT(desc.block.size == static_cast<uint32_t>(buffer.size()));
            if (desc.block.size != static_cast<uint32_t>(buffer.size()))
                return MessageType::BufferNotSet;

            auto bufferData = std::span<std::byte>(
                reinterpret_cast<std::byte *>(buffer.writableData().data()),
                buffer.size());
            if (!applyBufferMemberBindings(bufferData, desc.block, arrayElement,
                    mProgram->reflection(), scriptEngine, desc.set, desc.binding))
                return MessageType::BufferNotSet;

            const auto [target, bindingPoint] =
                mProgram->getDescriptorBindingPoint(desc);
            buffer.bindIndexedRange(gl, target, bindingPoint, 0, buffer.size(),
                true);
        }
        break;

    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER: {
        const auto &name = desc.type_description->type_name;
        auto buffer = std::add_pointer_t<GLBuffer>();
        auto offset = uint32_t{ };
        auto size = uint32_t{ };
        if (name == PrintfBase::bufferBindingName()) {
            buffer = &mProgram->printf().getInitializedBuffer(gl);
        } else if (const auto bufferBinding = find(mBindings.buffers, name)) {
            buffer = static_cast<GLBuffer *>(bufferBinding->buffer);
            std::tie(offset, size) =
                getBufferBindingOffsetSize(*bufferBinding);
            useBinding(bufferBinding->bindingItemId);
            mUsedItems += buffer->usedItems();
        }
        if (!buffer)
            return MessageType::BufferNotSet;

        const auto readonly =
            (desc.decoration_flags & SPV_REFLECT_DECORATION_NON_WRITABLE);

        const auto [target, bindingPoint] =
            mProgram->getDescriptorBindingPoint(desc, arrayElement);
        buffer->bindIndexedRange(gl, target, bindingPoint, offset, size,
            readonly);
    } break;

    case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLER:
        return MessageType::OpenGLRequiresCombinedTextureSamplers;

    case SPV_REFLECT_DESCRIPTOR_TYPE_SAMPLED_IMAGE:
    case SPV_REFLECT_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER: {
        const auto binding = find(mBindings.textures, desc.name);
        if (!binding || !binding->texture)
            return MessageType::TextureNotSet;
        if (!binding->sampler)
            return MessageType::TextureSamplerNotSet;

        auto &texture = static_cast<GLTexture &>(*binding->texture);
        mUsedItems += texture.itemId();
        useSampler(binding->bindingItemId, *binding->sampler);

        const auto unit = desc.binding + arrayElement;
        gl.glActiveTexture(GL_TEXTURE0 + unit);
        auto view = binding->view;
        if (!mBindings.useView(binding->bindingItemId, texture, view, false, mMessages))
            return MessageType::TextureNotSet;
        gl.glBindTexture(texture.target(), texture.getView(gl, view));
        gl.glBindSampler(unit, getSampler(gl, *binding->sampler));
        const auto location =
            mProgram->getDescriptorBindingPoint(desc, arrayElement).index;
        gl.glUniform1i(location, static_cast<GLint>(unit));
        break;
    }

    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_IMAGE: {
        const auto imageBinding = find(mBindings.images, desc.name);
        if (!imageBinding)
            return MessageType::ImageNotSet;
        useBinding(imageBinding->bindingItemId);

        if (!imageBinding->texture)
            return MessageType::TextureNotAssigned;
        mUsedItems += imageBinding->texture->itemId();

        if (!applyImageBinding(desc, arrayElement, gl, *imageBinding))
            return MessageType::TextureNotAssigned;
        break;
    }

    case SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER:
        return MessageType::NotImplemented;

    default:
        Q_ASSERT(!"descriptor type not handled");
        return MessageType::NotImplemented;
    }
    return MessageType::None;
}

void GLCall::applyUniformBindings(const GLProgram::Uniform &uniform,
    GLContext &gl, ScriptEngine &scriptEngine)
{
    const auto inspect = [&](const QString &key) {
        if (auto call = InspectedCall::current)
            call->addVariable(Binding::BindingType::Uniform, key, {
                .stage = QStringLiteral("Linked"),
                .location = uniform.location,
                .dataType = static_cast<int>(uniform.dataType),
                .arraySize = uniform.arraySize,
            });
    };
    const auto &uniforms = mBindings.uniforms;
    if (const auto binding = uniforms.find(uniform.name);
        binding != uniforms.end()) {
        inspect(binding.key());
        applyUniformBinding(uniform, *binding, -1, uniform.arraySize, gl,
            scriptEngine);
        useBinding(binding->bindingItemId);
        return;
    }

    // compare array uniforms also by basename
    auto bindingSet = false;
    const auto baseName = getBaseName(uniform.name).toString();
    const auto uniformIndices = getArrayIndices(uniform.name);
    for (auto it = uniforms.begin(); it != uniforms.end(); ++it)
        if (getBaseName(it.key()) == baseName) {
            const auto bindingIndices = getArrayIndices(it.key());
            const auto [offset, count] = getValuesOffsetCount(uniformIndices,
                bindingIndices, uniform.arraySize);
            if (count) {
                inspect(it.key());
                applyUniformBinding(uniform, *it, offset, count, gl,
                    scriptEngine);
                useBinding(it->bindingItemId);
            }
            bindingSet = true;
        }

    if (!bindingSet) {
        inspect(baseName);
        mMessages.insert(mCall.id, MessageType::UniformNotSet, baseName);
    }
}

void GLCall::applyUniformBinding(const GLProgram::Uniform &uniform,
    const UniformBinding &binding, int offset, int count, GLContext &gl,
    ScriptEngine &scriptEngine)
{
    const auto itemId = binding.bindingItemId;
    switch (uniform.dataType) {
#define ADD(TYPE, DATATYPE, COUNT, FUNCTION)                                  \
    case TYPE:                                                                \
        FUNCTION(uniform.location, uniform.arraySize,                         \
            getValues<DATATYPE>(scriptEngine, binding.values, COUNT * offset, \
                COUNT * count, itemId)                                        \
                .data());                                                     \
        break

#define ADD_MATRIX(TYPE, DATATYPE, COUNT, FUNCTION)                           \
    case TYPE:                                                                \
        FUNCTION(uniform.location, uniform.arraySize, GL_FALSE,               \
            getValues<DATATYPE>(scriptEngine, binding.values, COUNT * offset, \
                COUNT * count, itemId)                                        \
                .data());                                                     \
        break

        ADD(GL_FLOAT, GLfloat, 1, gl.glUniform1fv);
        ADD(GL_FLOAT_VEC2, GLfloat, 2, gl.glUniform2fv);
        ADD(GL_FLOAT_VEC3, GLfloat, 3, gl.glUniform3fv);
        ADD(GL_FLOAT_VEC4, GLfloat, 4, gl.glUniform4fv);
        ADD(GL_DOUBLE, GLdouble, 1, gl.glUniform1dv);
        ADD(GL_DOUBLE_VEC2, GLdouble, 2, gl.glUniform2dv);
        ADD(GL_DOUBLE_VEC3, GLdouble, 3, gl.glUniform3dv);
        ADD(GL_DOUBLE_VEC4, GLdouble, 4, gl.glUniform4dv);
        ADD(GL_INT, GLint, 1, gl.glUniform1iv);
        ADD(GL_INT_VEC2, GLint, 2, gl.glUniform2iv);
        ADD(GL_INT_VEC3, GLint, 3, gl.glUniform3iv);
        ADD(GL_INT_VEC4, GLint, 4, gl.glUniform4iv);
        ADD(GL_UNSIGNED_INT, GLuint, 1, gl.glUniform1uiv);
        ADD(GL_UNSIGNED_INT_VEC2, GLuint, 2, gl.glUniform2uiv);
        ADD(GL_UNSIGNED_INT_VEC3, GLuint, 3, gl.glUniform3uiv);
        ADD(GL_UNSIGNED_INT_VEC4, GLuint, 4, gl.glUniform4uiv);
        ADD(GL_BOOL, GLint, 1, gl.glUniform1iv);
        ADD(GL_BOOL_VEC2, GLint, 2, gl.glUniform2iv);
        ADD(GL_BOOL_VEC3, GLint, 3, gl.glUniform3iv);
        ADD(GL_BOOL_VEC4, GLint, 4, gl.glUniform4iv);
        ADD_MATRIX(GL_FLOAT_MAT2, GLfloat, 4, gl.glUniformMatrix2fv);
        ADD_MATRIX(GL_FLOAT_MAT3, GLfloat, 9, gl.glUniformMatrix3fv);
        ADD_MATRIX(GL_FLOAT_MAT4, GLfloat, 16, gl.glUniformMatrix4fv);
        ADD_MATRIX(GL_FLOAT_MAT2x3, GLfloat, 6, gl.glUniformMatrix2x3fv);
        ADD_MATRIX(GL_FLOAT_MAT3x2, GLfloat, 6, gl.glUniformMatrix3x2fv);
        ADD_MATRIX(GL_FLOAT_MAT2x4, GLfloat, 8, gl.glUniformMatrix2x4fv);
        ADD_MATRIX(GL_FLOAT_MAT4x2, GLfloat, 8, gl.glUniformMatrix4x2fv);
        ADD_MATRIX(GL_FLOAT_MAT3x4, GLfloat, 12, gl.glUniformMatrix3x4fv);
        ADD_MATRIX(GL_FLOAT_MAT4x3, GLfloat, 12, gl.glUniformMatrix4x3fv);
        ADD_MATRIX(GL_DOUBLE_MAT2, GLdouble, 4, gl.glUniformMatrix2dv);
        ADD_MATRIX(GL_DOUBLE_MAT3, GLdouble, 9, gl.glUniformMatrix3dv);
        ADD_MATRIX(GL_DOUBLE_MAT4, GLdouble, 16, gl.glUniformMatrix4dv);
        ADD_MATRIX(GL_DOUBLE_MAT2x3, GLdouble, 6, gl.glUniformMatrix2x3dv);
        ADD_MATRIX(GL_DOUBLE_MAT3x2, GLdouble, 6, gl.glUniformMatrix3x2dv);
        ADD_MATRIX(GL_DOUBLE_MAT2x4, GLdouble, 8, gl.glUniformMatrix2x4dv);
        ADD_MATRIX(GL_DOUBLE_MAT4x2, GLdouble, 8, gl.glUniformMatrix4x2dv);
        ADD_MATRIX(GL_DOUBLE_MAT3x4, GLdouble, 12, gl.glUniformMatrix3x4dv);
        ADD_MATRIX(GL_DOUBLE_MAT4x3, GLdouble, 12, gl.glUniformMatrix4x3dv);
#undef ADD
#undef ADD_MATRIX
    }
}

GLuint GLCall::getSampler(GLContext &gl, const Sampler &sampler)
{
    auto &object = mSamplers[sampler.id];
    if (object)
        return object;

    auto id = GLuint{ };
    gl.glGenSamplers(1, &id);
    object = GLObject(&gl, id, [](GLContext &gl, GLuint id) {
        gl.glDeleteSamplers(1, &id);
    });
    gl.glSamplerParameteri(id, GL_TEXTURE_MIN_FILTER, getMinFilter(sampler));
    gl.glSamplerParameteri(id, GL_TEXTURE_MAG_FILTER, sampler.magFilter);
    gl.glSamplerParameteri(id, GL_TEXTURE_WRAP_S, sampler.wrapModeX);
    gl.glSamplerParameteri(id, GL_TEXTURE_WRAP_T, sampler.wrapModeY);
    gl.glSamplerParameteri(id, GL_TEXTURE_WRAP_R, sampler.wrapModeZ);
    const auto &color = sampler.borderColor;
    const float border[] = { color.redF(), color.greenF(), color.blueF(),
        color.alphaF() };
    gl.glSamplerParameterfv(id, GL_TEXTURE_BORDER_COLOR, border);
    if (sampler.comparisonFunc) {
        gl.glSamplerParameteri(id, GL_TEXTURE_COMPARE_MODE,
            GL_COMPARE_REF_TO_TEXTURE);
        gl.glSamplerParameteri(id, GL_TEXTURE_COMPARE_FUNC,
            sampler.comparisonFunc);
    }
    if (sampler.anisotropy != 1
        && (gl.hasExtension("GL_EXT_texture_filter_anisotropic")
            || gl.hasExtension("GL_ARB_texture_filter_anisotropic"))) {
        auto limit = 1.0f;
        gl.glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &limit);
        gl.glSamplerParameterf(id, GL_TEXTURE_MAX_ANISOTROPY_EXT,
            sampler.maxAnisotropy(limit));
    }
    gl.glSamplerParameterf(id, GL_TEXTURE_LOD_BIAS,
        static_cast<float>(sampler.lodBias));
    gl.glSamplerParameterf(id, GL_TEXTURE_MIN_LOD, sampler.minLodClamp());
    gl.glSamplerParameterf(id, GL_TEXTURE_MAX_LOD, sampler.maxLodClamp());
    return object;
}

bool GLCall::applyImageBinding(const SpvReflectDescriptorBinding &desc,
    uint32_t arrayElement, GLContext &gl, const ImageBinding &binding)
{
    Q_ASSERT(static_cast<GLint>(desc.binding) >= 0);
    Q_ASSERT(binding.texture);

    auto &texture = static_cast<GLTexture &>(*binding.texture);
    auto view = TextureView::image(binding.level, binding.layer);
    if (!mBindings.useView(binding.bindingItemId, texture, view, true, mMessages))
        return false;
    // Reflection assigns distinct units to images and samplers. A first
    // upload may bind the image on the active unit, overwriting a sampler.
    const auto imageUnit = desc.binding + arrayElement;
    gl.glActiveTexture(GL_TEXTURE0 + imageUnit);
    const auto target = texture.target();
    const auto textureId = texture.getReadWriteTextureId(gl);
    const auto format = (binding.format
            ? static_cast<GLenum>(binding.format)
            : static_cast<GLenum>(texture.format()));

    auto formatSupported = GLint();
    gl.glGetInternalformativ(target, format, GL_SHADER_IMAGE_LOAD, 1,
        &formatSupported);
    if (formatSupported == GL_NONE) {
        mMessages.insert(binding.bindingItemId,
            MessageType::ImageFormatNotBindable);
        return false;
    }
    const auto location =
        mProgram->getDescriptorBindingPoint(desc, arrayElement).index;
    gl.glUniform1i(location, static_cast<GLint>(imageUnit));
    gl.glBindImageTexture(imageUnit, textureId,
        binding.level, (binding.layer < 0), std::max(binding.layer, 0),
        GL_READ_WRITE, format);

    return true;
}

void GLCall::selectSubroutines(GLContext &gl)
{
    for (const auto &[stage, subroutines] : mProgram->stageSubroutines()) {
        auto subroutineIndices = std::vector<GLuint>();
        for (const auto &subroutine : subroutines) {
            if (auto call = InspectedCall::current)
                call->addVariable(Binding::BindingType::Subroutine, subroutine.name,
                    { .stage = QStringLiteral("Linked"), .type = QStringLiteral("subroutine") });
            const auto binding = [&]() -> const SubroutineBinding * {
                for (const auto &[name, binding] : mBindings.subroutines)
                    if (name == subroutine.name)
                        return &binding;
                return nullptr;
            }();

            auto index = 0;
            if (binding) {
                useBinding(binding->bindingItemId);

                index = subroutine.subroutines.indexOf(binding->subroutine);
                if (index < 0) {
                    index = 0;
                    mMessages.insert(binding->bindingItemId,
                        MessageType::InvalidSubroutine, binding->subroutine);
                }
            } else {
                mMessages.insert(mCall.id, MessageType::SubroutineNotSet,
                    subroutine.name);
            }
            subroutineIndices.push_back(index);
        }

        gl.glUniformSubroutinesuiv(stage,
            static_cast<GLsizei>(subroutineIndices.size()),
            subroutineIndices.data());
    }
}

bool GLCall::bindVertexStream(GLContext &gl)
{
    if (mVertexStream)
        mUsedItems += mVertexStream->itemId();

    auto canRender = true;
    for (const auto *input : mProgram->reflection().inputVariables()) {
        if (isBuiltIn(*input))
            continue;

        const auto name = (input->semantic ? input->semantic : input->name);
        const auto *attributePtr =
            (mVertexStream ? mVertexStream->findAttribute(name) : nullptr);
        if (attributePtr)
            mUsedItems += attributePtr->usedItems;

        if (!attributePtr || !attributePtr->buffer) {
            mMessages.insert(mCall.id, MessageType::AttributeNotSet, name);
            canRender = false;
            continue;
        }

        const auto location = input->location;
        Q_ASSERT(static_cast<int32_t>(location) >= 0);

        const auto &attribute = *attributePtr;
        auto &buffer = *attribute.buffer;
        buffer.bindReadOnly(gl, GL_ARRAY_BUFFER);

        switch (attribute.type) {
        case GL_BYTE:
        case GL_UNSIGNED_BYTE:
        case GL_SHORT:
        case GL_UNSIGNED_SHORT:
        case GL_INT:
        case GL_UNSIGNED_INT:
            // normalized integer types fall through to glVertexAttribPointer
            if (!attribute.normalize) {
                gl.glVertexAttribIPointer(location, attribute.count,
                    attribute.type, attribute.stride,
                    reinterpret_cast<void *>(
                        static_cast<intptr_t>(attribute.offset)));
                break;
            }
            [[fallthrough]];

        default:
            gl.glVertexAttribPointer(location, attribute.count, attribute.type,
                attribute.normalize, attribute.stride,
                reinterpret_cast<void *>(
                    static_cast<intptr_t>(attribute.offset)));
            break;

        case GL_DOUBLE:
            gl.glVertexAttribLPointer(location, attribute.count, attribute.type,
                attribute.stride,
                reinterpret_cast<void *>(
                    static_cast<intptr_t>(attribute.offset)));
            break;
        }

        gl.glVertexAttribDivisor(location,
            static_cast<GLuint>(attribute.divisor));

        gl.glEnableVertexAttribArray(location);
        attribute.buffer->unbind(gl, GL_ARRAY_BUFFER);
    }
    return canRender;
}

void GLCall::unbindVertexStream(GLContext &gl)
{
    for (const auto *input : mProgram->reflection().inputVariables())
        if (!isBuiltIn(*input))
            gl.glDisableVertexAttribArray(input->location);
}
