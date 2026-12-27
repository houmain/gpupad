
#include "VKCall.h"
#include "render/Inspector.h"
#include "VKBuffer.h"
#include "VKProgram.h"
#include "VKStream.h"
#include "VKTarget.h"
#include "VKTexture.h"
#include <QScopeGuard>
#include <cmath>

VKCall::VKCall(const Call &call, const Session &session)
    : mCall(call)
    , mKind(getKind(mCall))
    , mSession(session)
{
    mUsedItems += session.id;
}

VKCall::~VKCall() = default;

void VKCall::setProgram(VKProgram *program)
{
    mProgram = program;
}

void VKCall::setShaderTable(const ShaderTable *shaderTable)
{
    mShaderTable = shaderTable;
}

void VKCall::setTarget(VKTarget *target)
{
    mTarget = target;
}

void VKCall::setVextexStream(VKStream *stream)
{
    mVertexStream = stream;
}

void VKCall::setIndexBuffer(VKBuffer *indices, const Block &block)
{
    if (!mKind.indexed)
        return;

    mUsedItems += block.id;
    mUsedItems += block.parent->id;
    auto indexSize = 0;
    for (auto item : block.items)
        if (auto field = castItem<Field>(item)) {
            indexSize += getFieldSize(*field);
            mUsedItems += field->id;
        }
    const auto indexType = getKDIndexType(indexSize);
    if (!indexType || !indexSize) {
        mMessages.insert(block.id, MessageType::InvalidIndexType,
            QStringLiteral("%1 bytes").arg(indexSize));
        return;
    }

    mIndexType = *indexType;
    mIndexBuffer = indices;
    mIndicesOffset = block.offset;
    mIndicesRowCount = block.rowCount;
    mIndicesPerRow = getBlockStride(block) / indexSize;
}

void VKCall::setIndirectBuffer(VKBuffer *commands, const Block &block)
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
    mIndirectOffset = block.offset;
}

void VKCall::setBuffers(VKBuffer *buffer, VKBuffer *fromBuffer)
{
    mBuffer = buffer;
    mFromBuffer = fromBuffer;
}

void VKCall::setTextures(VKTexture *texture, VKTexture *fromTexture)
{
    mTexture = texture;
    mFromTexture = fromTexture;
}

bool VKCall::validateShaderTypes()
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

void VKCall::execute(VKContext &context, Bindings &&bindings,
    MessageList &messages, ScriptEngine &scriptEngine)
{
    if (mKind.trace && !context.features().rayTracingPipeline) {
        mMessages.insert(mCall.id, MessageType::RayTracingNotAvailable);
        return;
    }

    if (mKind.mesh && !context.features().meshShader) {
        mMessages.insert(mCall.id, MessageType::MeshShadersNotAvailable);
        return;
    }

    if (mKind.draw || mKind.compute || mKind.trace) {
        if (mKind.trace && !mShaderTable) {
            messages.insert(mCall.id, MessageType::ScriptError,
                "No shader table set");
            return;
        }
        if (!mProgram) {
            messages.insert(mCall.id, MessageType::ProgramNotAssigned);
            return;
        }
        mUsedItems += mProgram->usedItems();
    }

    if (mProgram && !mPipeline) {
        if (!validateShaderTypes() || !mProgram->link(context)) {
            if (auto inspected = InspectedCall::current)
                inspected->status = "Failed";
            return;
        }

        if (mVertexStream)
            mUsedItems += mVertexStream->usedItems();

        mPipeline =
            std::make_unique<VKPipeline>(mCall.id, mProgram, mShaderTable);
    }

    if (auto inspected = InspectedCall::current;
        inspected && mProgram && inspected->programInterface.isEmpty())
        for (const auto &shader : mProgram->shaders())
            inspected->addReflection(shader.reflection());

    if (mKind.draw) {
        if (!mTarget) {
            messages.insert(mCall.id, MessageType::TargetNotAssigned);
            return;
        }
        if (!bindings.resolveAttachments(mTarget->attachments(), scriptEngine, messages))
            return;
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

    if (mPipeline)
        mPipeline->setBindings(std::move(bindings));

    switch (mCall.callType) {
    case Call::CallType::ExecuteCallGroup: Q_UNREACHABLE();
    case Call::CallType::Draw:
    case Call::CallType::DrawIndexed:
    case Call::CallType::DrawIndirect:
    case Call::CallType::DrawIndexedIndirect:
    case Call::CallType::DrawMeshTasks:
    case Call::CallType::DrawMeshTasksIndirect:
        executeDraw(context, messages, scriptEngine);
        break;
    case Call::CallType::Compute:
    case Call::CallType::ComputeIndirect:
    case Call::CallType::ComputeSound:
        executeCompute(context, messages, scriptEngine);
        break;
    case Call::CallType::TraceRays:
        executeTraceRays(context, messages, scriptEngine);
        break;
    case Call::CallType::TraceRaysIndirect:
        messages.insert(mCall.id, MessageType::NotImplemented,
            "Indirect ray dispatch");
        break;
    case Call::CallType::GenerateMipmaps:
        if (!mTexture) {
            messages.insert(mCall.id, MessageType::TextureNotAssigned);
        } else {
            if (!mTexture->generateMipmaps(context))
                messages.insert(mCall.id, MessageType::GeneratingMipmapsFailed);
            mUsedItems += mTexture->usedItems();
        }
        break;
    case Call::CallType::ClearTexture:
        executeClearTexture(context, messages);
        break;
    case Call::CallType::CopyTexture:
        executeCopyTexture(context, messages);
        break;
    case Call::CallType::ClearBuffer:
        executeClearBuffer(context, messages);
        break;
    case Call::CallType::CopyBuffer:
        executeCopyBuffer(context, messages);
        break;
    case Call::CallType::SwapTextures: executeSwapTextures(context, messages); break;
    case Call::CallType::SwapBuffers:  executeSwapBuffers(messages); break;
    }
}

int VKCall::getMaxElementCount(ScriptEngine &scriptEngine)
{
    if (mKind.indexed)
        return scriptEngine.evaluateInt(mIndicesRowCount, mCall.id)
            * mIndicesPerRow;
    if (mVertexStream)
        return mVertexStream->maxElementCount();
    return -1;
}

void VKCall::executeDraw(VKContext &context, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    const auto first = scriptEngine.evaluateUInt(mCall.first, mCall.id);
    const auto maxElementCount = getMaxElementCount(scriptEngine);
    const auto count = (!mCall.count.isEmpty()
            ? scriptEngine.evaluateUInt(mCall.count, mCall.id)
            : std::max(maxElementCount - static_cast<int>(first), 0));
    const auto instanceCount =
        scriptEngine.evaluateUInt(mCall.instanceCount, mCall.id);
    const auto baseVertex =
        scriptEngine.evaluateInt(mCall.baseVertex, mCall.id);
    const auto firstInstance =
        scriptEngine.evaluateUInt(mCall.baseInstance, mCall.id);
    const auto drawCount = scriptEngine.evaluateUInt(mCall.drawCount, mCall.id);
    if (auto inspected = InspectedCall::current)
        inspected->setDrawParameters(first, count, instanceCount, baseVertex,
            firstInstance, drawCount);
    const auto indirectOffset = (mKind.indirect
            ? scriptEngine.evaluateUInt(mIndirectOffset, mCall.id)
            : 0);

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

    auto primitiveOptions = mTarget->getPrimitiveOptions();
    //primitiveOptions.primitiveRestart = true;
    primitiveOptions.topology = toKDGpu(mCall.primitiveType);
    primitiveOptions.patchControlPoints =
        inspectParameter(CallParameter::PatchVertices, scriptEngine.evaluateUInt(mCall.patchVertices, mCall.id));

    if (!mPipeline
        || !mPipeline->createGraphics(context, primitiveOptions, mTarget,
            mVertexStream))
        return;

    const auto canRender = mPipeline->updateBindings(context, scriptEngine);
    if (!canRender) {
        mUsedItems += mPipeline->usedItems();
        return;
    }

    if (mIndirectBuffer)
        mIndirectBuffer->prepareIndirectBuffer(context);

    if (mIndexBuffer)
        mIndexBuffer->prepareIndexBuffer(context);

    auto optionalRenderPass =
        mPipeline->beginRenderPass(context, mSession.flipViewport);
    if (!optionalRenderPass || !optionalRenderPass->isValid())
        return;
    auto &renderPass = *optionalRenderPass;

    if (!mPipeline->updatePushConstants(renderPass, scriptEngine))
        return;

    if (mIndexBuffer) {
        const auto indicesOffset =
            scriptEngine.evaluateUInt(mIndicesOffset, mCall.id);
        renderPass.setIndexBuffer(mIndexBuffer->buffer(), indicesOffset,
            mIndexType);
    }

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

    if (mCall.callType == Call::CallType::Draw) {
        renderPass.draw({
            .vertexCount = count,
            .instanceCount = instanceCount,
            .firstVertex = first,
            .firstInstance = firstInstance,
        });
    } else if (mCall.callType == Call::CallType::DrawIndexed) {
        renderPass.drawIndexed({
            .indexCount = count,
            .instanceCount = instanceCount,
            .firstIndex = first,
            .vertexOffset = baseVertex,
            .firstInstance = firstInstance,
        });
    } else if (mCall.callType == Call::CallType::DrawIndirect) {
        renderPass.drawIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = indirectOffset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirectStride),
        });
    } else if (mCall.callType == Call::CallType::DrawIndexedIndirect) {
        renderPass.drawIndexedIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = indirectOffset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirectStride),
        });
    } else if (mCall.callType == Call::CallType::DrawMeshTasks) {
        renderPass.drawMeshTasks({
            .workGroupX =
                inspectParameter(CallParameter::WorkGroupsX, scriptEngine.evaluateUInt(mCall.workGroupsX, mCall.id)),
            .workGroupY =
                inspectParameter(CallParameter::WorkGroupsY, scriptEngine.evaluateUInt(mCall.workGroupsY, mCall.id)),
            .workGroupZ =
                inspectParameter(CallParameter::WorkGroupsZ, scriptEngine.evaluateUInt(mCall.workGroupsZ, mCall.id)),
        });
    } else if (mCall.callType == Call::CallType::DrawMeshTasksIndirect) {
        renderPass.drawMeshTasksIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = indirectOffset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirectStride),
        });
    }
    renderPass.end();
    mPipeline->markBufferWrites();
    mUsedItems += mPipeline->usedItems();
}

void VKCall::executeCompute(VKContext &context, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    if (!mPipeline || !mPipeline->createCompute(context))
        return;

    const auto canRender = mPipeline->updateBindings(context, scriptEngine);
    if (!canRender) {
        mUsedItems += mPipeline->usedItems();
        return;
    }

    const auto indirectOffset =
        (mCall.callType == Call::CallType::ComputeIndirect
                ? scriptEngine.evaluateUInt(mIndirectOffset, mCall.id)
                : 0);
    if (mIndirectBuffer)
        mIndirectBuffer->prepareIndirectBuffer(context);

    auto computePass = mPipeline->beginComputePass(context);
    if (!computePass.isValid())
        return;

    if (!mPipeline->updatePushConstants(computePass, scriptEngine))
        return;

    if (mCall.callType == Call::CallType::ComputeIndirect) {
        computePass.dispatchComputeIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = indirectOffset,
        });
    } else {
        const auto computeCommand = (mCall.callType
                    == Call::CallType::ComputeSound
                ? KDGpu::ComputeCommand{ context.soundWorkGroupCount, 1u, 1u }
                : KDGpu::ComputeCommand{
                      inspectParameter(CallParameter::WorkGroupsX, scriptEngine.evaluateUInt(mCall.workGroupsX, mCall.id)),
                      inspectParameter(CallParameter::WorkGroupsY, scriptEngine.evaluateUInt(mCall.workGroupsY, mCall.id)),
                      inspectParameter(CallParameter::WorkGroupsZ, scriptEngine.evaluateUInt(mCall.workGroupsZ, mCall.id)) });
        computePass.dispatchCompute(computeCommand);
    }
    computePass.end();
    mPipeline->markBufferWrites();
    mUsedItems += mPipeline->usedItems();
}

void VKCall::executeTraceRays(VKContext &context, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    if (!mPipeline)
        return;

    const auto usedItemsGuard =
        qScopeGuard([&]() { mUsedItems += mPipeline->usedItems(); });

    if (!mPipeline->createRayTracing(context, scriptEngine)
        || !mPipeline->updateRayTracingShaderBindingTable(scriptEngine)
        || !mPipeline->updateBindings(context, scriptEngine))
        return;

    auto rayTracingPass = mPipeline->beginRayTracingPass(context);
    if (!rayTracingPass.isValid())
        return;

    if (!mPipeline->updatePushConstants(rayTracingPass, scriptEngine))
        return;

    const auto &sbt = mPipeline->rayTracingShaderBindingTable();
    rayTracingPass.traceRays(KDGpu::RayTracingCommand{
        .raygenShaderBindingTable = sbt.rayGenShaderRegion(),
        .missShaderBindingTable = sbt.missShaderRegion(),
        .hitShaderBindingTable = sbt.hitShaderRegion(),
        .callableShaderBindingTable = {},
        .extent = {
            .width = inspectParameter(CallParameter::WorkGroupsX, scriptEngine.evaluateUInt(mCall.workGroupsX, mCall.id)),
            .height = inspectParameter(CallParameter::WorkGroupsY, scriptEngine.evaluateUInt(mCall.workGroupsY, mCall.id)),
            .depth = inspectParameter(CallParameter::WorkGroupsZ, scriptEngine.evaluateUInt(mCall.workGroupsZ, mCall.id)),
        },
    });

    rayTracingPass.end();
    mPipeline->markBufferWrites();
}

void VKCall::executeClearTexture(VKContext &context, MessageList &messages)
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

    if (!mTexture->clear(context, color, mCall.clearDepth, mCall.clearStencil))
        messages.insert(mCall.id, MessageType::ClearingTextureFailed);

    mUsedItems += mTexture->usedItems();
}

void VKCall::executeCopyTexture(VKContext &context, MessageList &messages)
{
    if (!mTexture || !mFromTexture) {
        messages.insert(mCall.id, MessageType::TextureNotAssigned);
        return;
    }
    if (!mTexture->copy(context, *mFromTexture))
        messages.insert(mCall.id, MessageType::CopyingTextureFailed);

    mUsedItems += mTexture->usedItems();
    mUsedItems += mFromTexture->usedItems();
}

void VKCall::executeClearBuffer(VKContext &context, MessageList &messages)
{
    if (!mBuffer) {
        messages.insert(mCall.id, MessageType::BufferNotAssigned);
        return;
    }
    mBuffer->clear(context);
    mUsedItems += mBuffer->usedItems();
}

void VKCall::executeCopyBuffer(VKContext &context, MessageList &messages)
{
    if (!mBuffer || !mFromBuffer) {
        messages.insert(mCall.id, MessageType::BufferNotAssigned);
        return;
    }
    mBuffer->copy(context, *mFromBuffer);
    mUsedItems += mBuffer->usedItems();
    mUsedItems += mFromBuffer->usedItems();
}

void VKCall::executeSwapTextures(VKContext &context, MessageList &messages)
{
    if (!mTexture || !mFromTexture) {
        messages.insert(mCall.id, MessageType::TextureNotAssigned);
        return;
    }
    if (!mTexture->swap(context, *mFromTexture))
        messages.insert(mCall.id, MessageType::SwappingTexturesFailed);

    mUsedItems += mTexture->itemId();
    mUsedItems += mFromTexture->itemId();
}

void VKCall::executeSwapBuffers(MessageList &messages)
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
