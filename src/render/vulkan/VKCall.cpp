
#include "VKCall.h"
#include "render/EvaluatedProperties.h"
#include "render/Inspector.h"
#include "message/MessageCapture.h"
#include "VKBuffer.h"
#include "VKProgram.h"
#include "VKStream.h"
#include "VKTarget.h"
#include "VKTexture.h"
#include <QScopeGuard>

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

void VKCall::setIndexBuffer(VKBuffer *indices, const Block &block,
    BlockLayout layout)
{
    mIndices = IndexLayout(block, layout, mUsedItems);
    const auto indexType = getKDIndexType(mIndices.indexSize);
    if (!indexType) {
        mMessages.insert(block.id, MessageType::InvalidIndexType,
            QStringLiteral("%1 bytes").arg(mIndices.indexSize));
        return;
    }
    mIndexType = *indexType;
    mIndexBuffer = indices;
}

void VKCall::setIndirectBuffer(VKBuffer *commands, const Block &block,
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

    if (!mPipeline) {
        if (!validateShaderTypes() || !mProgram->link(context)) {
            MessageCapture::recordFailure();
            return;
        }

        if (mVertexStream)
            mUsedItems += mVertexStream->usedItems();

        mPipeline =
            std::make_unique<VKPipeline>(mCall.id, mProgram, mShaderTable);
    }

    if (auto inspected = InspectedCall::current;
        inspected && inspected->programInterface.isEmpty())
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

    mPipeline->setBindings(std::move(bindings));

    if (mKind.draw)
        executeDraw(context, messages, scriptEngine);
    else if (mKind.compute)
        executeCompute(context, messages, scriptEngine);
    else if (mKind.indirect)
        messages.insert(mCall.id, MessageType::NotImplemented,
            "Indirect ray dispatch");
    else
        executeTraceRays(context, messages, scriptEngine);
}

int VKCall::getMaxElementCount() const
{
    if (mKind.indexed)
        return mIndices.count;
    if (mVertexStream)
        return mVertexStream->maxElementCount();
    return -1;
}

void VKCall::executeDraw(VKContext &context, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    const auto first = scriptEngine.evaluateUInt(mCall.first, mCall.id);
    const auto maxElementCount = getMaxElementCount();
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
        renderPass.setIndexBuffer(mIndexBuffer->buffer(), mIndices.offset,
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
            .offset = mIndirectOffset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirectStride),
        });
    } else if (mCall.callType == Call::CallType::DrawIndexedIndirect) {
        renderPass.drawIndexedIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = mIndirectOffset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirectStride),
        });
    } else if (mCall.callType == Call::CallType::DrawMeshTasks) {
        const auto [x, y, z] =
            mPipeline->evaluateDispatch(mCall, scriptEngine, mProgram->localSize());
        renderPass.drawMeshTasks({
            .workGroupX = x,
            .workGroupY = y,
            .workGroupZ = z,
        });
    } else if (mCall.callType == Call::CallType::DrawMeshTasksIndirect) {
        renderPass.drawMeshTasksIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = mIndirectOffset,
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
            .offset = mIndirectOffset,
        });
    } else if (mCall.callType == Call::CallType::ComputeSound) {
        computePass.dispatchCompute({ context.soundWorkGroupCount, 1u, 1u });
    } else {
        const auto [x, y, z] =
            mPipeline->evaluateDispatch(mCall, scriptEngine, mProgram->localSize());
        computePass.dispatchCompute({ x, y, z });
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

    if (!mPipeline->createRayTracing(context)
        || !mPipeline->updateBindings(context, scriptEngine))
        return;

    auto rayTracingPass = mPipeline->beginRayTracingPass(context);
    if (!rayTracingPass.isValid())
        return;

    if (!mPipeline->updatePushConstants(rayTracingPass, scriptEngine))
        return;

    const auto [x, y, z] = mPipeline->evaluateDispatch(mCall, scriptEngine);
    if (x && y && z) {
        const auto &sbt = mPipeline->rayTracingShaderBindingTable();
        rayTracingPass.traceRays(KDGpu::RayTracingCommand{
            .raygenShaderBindingTable = sbt.rayGenShaderRegion(),
            .missShaderBindingTable = sbt.missShaderRegion(),
            .hitShaderBindingTable = sbt.hitShaderRegion(),
            .callableShaderBindingTable = {},
            .extent = { x, y, z },
        });
    }
    rayTracingPass.end();
    mPipeline->markBufferWrites();
}
