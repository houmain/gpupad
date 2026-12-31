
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
    BlockLayout layout)
{
    mIndirectBuffer = commands;
    mIndirect = IndirectLayout(block, layout, mUsedItems);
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

    if (mKind.indirect && !mIndirect.validate(mCall, mKind, mIndirectBuffer, messages))
        return;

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
    if (mKind.indirect)
        return mIndirect.count;
    if (mKind.indexed)
        return mIndices.count;
    if (mVertexStream)
        return mVertexStream->maxElementCount();
    return -1;
}

void VKCall::executeDraw(VKContext &context, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    const auto args = evaluateDrawParameters(mCall, mKind, getMaxElementCount(),
        scriptEngine, mMessages);
    if (!args)
        return;
    const auto &[first, count, instanceCount, baseVertex, baseInstance, drawCount] = *args;

    if (drawCount > 1 && !context.features().multiDrawIndirect) {
        mMessages.insert(mCall.id, MessageType::FeatureNotSupported,
            "Multiple indirect draws");
        return;
    }
    const auto limit = context.adapterLimits().maxDrawIndirectCount;
    if (drawCount > limit) {
        mMessages.insert(mCall.id, MessageType::CountExceeded,
            QStringLiteral("%1 > %2 (maxDrawIndirectCount)").arg(drawCount).arg(limit));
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
        renderPass.setIndexBuffer(mIndexBuffer->buffer(),
            mKind.indirect ? 0 : mIndices.offset, mIndexType);
    }

    if (mCall.callType == Call::CallType::Draw && !mKind.indexed) {
        renderPass.draw({
            .vertexCount = count,
            .instanceCount = instanceCount,
            .firstVertex = first,
            .firstInstance = baseInstance,
        });
    } else if (mCall.callType == Call::CallType::Draw) {
        renderPass.drawIndexed({
            .indexCount = count,
            .instanceCount = instanceCount,
            .firstIndex = first,
            .vertexOffset = baseVertex,
            .firstInstance = baseInstance,
        });
    } else if (mCall.callType == Call::CallType::DrawIndirect && !mKind.indexed) {
        renderPass.drawIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = mIndirect.offset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirect.stride),
        });
    } else if (mCall.callType == Call::CallType::DrawIndirect) {
        renderPass.drawIndexedIndirect({
            .buffer = mIndirectBuffer->buffer(),
            .offset = mIndirect.offset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirect.stride),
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
            .offset = mIndirect.offset,
            .drawCount = drawCount,
            .stride = static_cast<uint32_t>(mIndirect.stride),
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
            .offset = mIndirect.offset,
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
