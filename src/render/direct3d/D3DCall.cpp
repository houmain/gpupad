
#include "D3DCall.h"
#include "render/Inspector.h"
#include "D3DBuffer.h"
#include "D3DProgram.h"
#include "D3DStream.h"
#include "D3DTarget.h"
#include "D3DTexture.h"
#include <QScopeGuard>
#include <cstddef>
#include <cstring>
#include <cmath>

D3DCall::D3DCall(const Call &call, const Session &session)
    : mCall(call)
    , mKind(getKind(mCall))
    , mSession(session)
{
    mUsedItems += session.id;
}

D3DCall::~D3DCall() = default;

void D3DCall::setProgram(D3DProgram *program)
{
    mProgram = program;
}

void D3DCall::setShaderTable(const ShaderTable *shaderTable)
{
    mShaderTable = shaderTable;
}

void D3DCall::setTarget(D3DTarget *target)
{
    mTarget = target;
}

void D3DCall::setVextexStream(D3DStream *stream)
{
    mVertexStream = stream;
}

void D3DCall::setIndexBuffer(D3DBuffer *indices, const Block &block)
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

    mIndexSize = indexSize;
    mIndexBuffer = indices;
    mIndicesOffset = block.offset;
    mIndicesRowCount = block.rowCount;
    mIndicesPerRow = getBlockStride(block) / indexSize;
}

void D3DCall::setIndirectBuffer(D3DBuffer *commands, const Block &block)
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

void D3DCall::setBuffers(D3DBuffer *buffer, D3DBuffer *fromBuffer)
{
    mBuffer = buffer;
    mFromBuffer = fromBuffer;
}

void D3DCall::setTextures(D3DTexture *texture, D3DTexture *fromTexture)
{
    mTexture = texture;
    mFromTexture = fromTexture;
}

bool D3DCall::validateShaderTypes()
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

void D3DCall::execute(D3DContext &context, Bindings &&bindings,
    MessageList &messages, ScriptEngine &scriptEngine)
{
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

        mPipeline =
            std::make_unique<D3DPipeline>(mCall.id, mProgram, mShaderTable);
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
    case Call::CallType::TraceRaysIndirect:
        executeTraceRays(context, messages, scriptEngine);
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

int D3DCall::getMaxElementCount(ScriptEngine &scriptEngine)
{
    if (mKind.indexed)
        return scriptEngine.evaluateInt(mIndicesRowCount, mCall.id)
            * mIndicesPerRow;
    if (mVertexStream)
        return mVertexStream->maxElementCount();
    return -1;
}

void D3DCall::executeDraw(D3DContext &context, MessageList &messages,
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

    if (!mPipeline)
        return;

    const auto pipelineCreated = (mKind.mesh
            ? mPipeline->createMesh(context, mCall.primitiveType, mTarget)
            : mPipeline->createGraphics(context, mCall.primitiveType, mTarget,
                  mVertexStream));
    if (!pipelineCreated || !mPipeline->bindGraphics(context, scriptEngine))
        return;

    if (mIndexBuffer)
        bindIndexBuffer(context, scriptEngine);

    if (mVertexStream) {
        mPipeline->bindVertexBuffers(context);
        mUsedItems += mVertexStream->itemId();
    }

    if (!mKind.mesh)
        context.graphicsCommandList->IASetPrimitiveTopology(
            toD3DPrimitiveTopology(mCall.primitiveType,
                inspectParameter(CallParameter::PatchVertices, scriptEngine.evaluateUInt(mCall.patchVertices, mCall.id))));

    if (mTarget && !mTarget->bind(context)) {
        mMessages.insert(mCall.id, MessageType::TargetNotAssigned);
        return;
    }

    if (mCall.callType == Call::CallType::DrawMeshTasks) {
        auto commandList = ComPtr<ID3D12GraphicsCommandList6>();
        if (SUCCEEDED(context.graphicsCommandList.As(&commandList)))
            commandList->DispatchMesh(
                inspectParameter(CallParameter::WorkGroupsX, scriptEngine.evaluateUInt(mCall.workGroupsX, mCall.id)),
                inspectParameter(CallParameter::WorkGroupsY, scriptEngine.evaluateUInt(mCall.workGroupsY, mCall.id)),
                inspectParameter(CallParameter::WorkGroupsZ, scriptEngine.evaluateUInt(mCall.workGroupsZ, mCall.id)));
    } else if (mCall.callType == Call::CallType::Draw) {
        context.graphicsCommandList->DrawInstanced(count, instanceCount, first,
            firstInstance);
    } else if (mCall.callType == Call::CallType::DrawIndexed) {
        context.graphicsCommandList->DrawIndexedInstanced(count, instanceCount,
            first, baseVertex, firstInstance);
    } else if (mCall.callType == Call::CallType::DrawIndirect
        || mCall.callType == Call::CallType::DrawIndexedIndirect
        || mCall.callType == Call::CallType::DrawMeshTasksIndirect) {
        if (!mIndirectCommandSignature) {
            const auto argument = D3D12_INDIRECT_ARGUMENT_DESC{
                .Type = (mCall.callType == Call::CallType::DrawIndirect
                        ? D3D12_INDIRECT_ARGUMENT_TYPE_DRAW
                    : mCall.callType == Call::CallType::DrawIndexedIndirect
                        ? D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED
                        : D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH),
            };
            const auto signature = D3D12_COMMAND_SIGNATURE_DESC{
                .ByteStride = static_cast<UINT>(mIndirectStride),
                .NumArgumentDescs = 1,
                .pArgumentDescs = &argument,
            };
            if (FAILED(context.device.CreateCommandSignature(&signature,
                    nullptr, IID_PPV_ARGS(&mIndirectCommandSignature))))
                return mMessages.insert(mCall.id, MessageType::CallFailed);
        }
        mIndirectBuffer->prepareIndirectBuffer(context);
        context.graphicsCommandList->ExecuteIndirect(
            mIndirectCommandSignature.Get(), drawCount,
            mIndirectBuffer->resource(), indirectOffset, nullptr, 0);
    }
    mPipeline->markBufferWrites();
    mUsedItems += mPipeline->usedItems();
}

void D3DCall::bindIndexBuffer(D3DContext &context, ScriptEngine &scriptEngine)
{
    const auto offset = scriptEngine.evaluateUInt(mIndicesOffset, mCall.id);
    const auto size = scriptEngine.evaluateUInt(mIndicesRowCount, mCall.id)
        * mIndicesPerRow * mIndexSize;

    // really cannot use resource as index and vertex buffer simultaneously?
    auto deviceAddress = UINT64{ };
    if (!mVertexStream->usesBuffer(mIndexBuffer)) {
        mIndexBuffer->prepareIndexBuffer(context);
        deviceAddress = mIndexBuffer->getDeviceAddress() + offset;
    } else {
        deviceAddress = copyToTempBuffer(context, *mIndexBuffer, offset, size);
    }
    const auto indexBufferView = D3D12_INDEX_BUFFER_VIEW{
        .BufferLocation = deviceAddress,
        .SizeInBytes = size,
        .Format = (mIndexSize == 1 ? DXGI_FORMAT_R8_UINT
                : mIndexSize == 2  ? DXGI_FORMAT_R16_UINT
                                   : DXGI_FORMAT_R32_UINT),
    };
    context.graphicsCommandList->IASetIndexBuffer(&indexBufferView);
}

UINT64 D3DCall::copyToTempBuffer(D3DContext &context, D3DBuffer &buffer,
    UINT offset, UINT size)
{
    if (size > mTempBufferCapacity) {
        const auto resourceDesc =
            CD3DX12_RESOURCE_DESC::Buffer(size, D3D12_RESOURCE_FLAG_NONE);
        const auto heapProperties =
            CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
        AssertIfFailed(context.device.CreateCommittedResource(&heapProperties,
            D3D12_HEAP_FLAG_NONE, &resourceDesc, D3D12_RESOURCE_STATE_COMMON,
            nullptr, IID_PPV_ARGS(&mTempBuffer)));
        mTempBufferCapacity = size;
    }

    auto transition = CD3DX12_RESOURCE_BARRIER::Transition(mTempBuffer.Get(),
        D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_STATE_COPY_DEST);
    context.graphicsCommandList->ResourceBarrier(1, &transition);

    buffer.prepareCopySource(context);

    context.graphicsCommandList->CopyBufferRegion(mTempBuffer.Get(), 0,
        buffer.resource(), offset, size);

    transition = CD3DX12_RESOURCE_BARRIER::Transition(mTempBuffer.Get(),
        D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_GENERIC_READ);
    context.graphicsCommandList->ResourceBarrier(1, &transition);

    return mTempBuffer->GetGPUVirtualAddress();
}

void D3DCall::executeCompute(D3DContext &context, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    if (!mPipeline || !mPipeline->createCompute(context)
        || !mPipeline->bindCompute(context, scriptEngine))
        return;

    if (mCall.callType == Call::CallType::ComputeSound) {
        context.graphicsCommandList->Dispatch(context.soundWorkGroupCount, 1,
            1);
    } else if (mCall.callType == Call::CallType::Compute) {
        context.graphicsCommandList->Dispatch(
            inspectParameter(CallParameter::WorkGroupsX, scriptEngine.evaluateUInt(mCall.workGroupsX, mCall.id)),
            inspectParameter(CallParameter::WorkGroupsY, scriptEngine.evaluateUInt(mCall.workGroupsY, mCall.id)),
            inspectParameter(CallParameter::WorkGroupsZ, scriptEngine.evaluateUInt(mCall.workGroupsZ, mCall.id)));
    } else if (mCall.callType == Call::CallType::ComputeIndirect) {
        if (!mIndirectCommandSignature) {
            const auto argument = D3D12_INDIRECT_ARGUMENT_DESC{
                .Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH,
            };
            const auto signature = D3D12_COMMAND_SIGNATURE_DESC{
                .ByteStride = static_cast<UINT>(mIndirectStride),
                .NumArgumentDescs = 1,
                .pArgumentDescs = &argument,
            };
            if (FAILED(context.device.CreateCommandSignature(&signature,
                    nullptr, IID_PPV_ARGS(&mIndirectCommandSignature))))
                return mMessages.insert(mCall.id, MessageType::CallFailed);
        }
        const auto indirectOffset =
            scriptEngine.evaluateUInt(mIndirectOffset, mCall.id);
        mIndirectBuffer->prepareIndirectBuffer(context);
        context.graphicsCommandList->ExecuteIndirect(
            mIndirectCommandSignature.Get(), 1, mIndirectBuffer->resource(),
            indirectOffset, nullptr, 0);
    }
    mPipeline->markBufferWrites();
    mUsedItems += mPipeline->usedItems();
}

void D3DCall::executeTraceRays(D3DContext &context, MessageList &messages,
    ScriptEngine &scriptEngine)
{
    if (!mPipeline)
        return;

    const auto usedItemsGuard =
        qScopeGuard([&]() { mUsedItems += mPipeline->usedItems(); });

    if (!mPipeline->createRayTracing(context)
        || !mPipeline->bindRayTracing(context, scriptEngine))
        return;

    if (mKind.indirect) {
        executeTraceRaysIndirect(context, scriptEngine);
    } else {
        mPipeline->dispatchRays(context,
            inspectParameter(CallParameter::WorkGroupsX, scriptEngine.evaluateUInt(mCall.workGroupsX, mCall.id)),
            inspectParameter(CallParameter::WorkGroupsY, scriptEngine.evaluateUInt(mCall.workGroupsY, mCall.id)),
            inspectParameter(CallParameter::WorkGroupsZ, scriptEngine.evaluateUInt(mCall.workGroupsZ, mCall.id)));
    }
    mPipeline->markBufferWrites();
}

void D3DCall::executeTraceRaysIndirect(D3DContext &context,
    ScriptEngine &scriptEngine)
{
    const auto offset = scriptEngine.evaluateUInt(mIndirectOffset, mCall.id);
    const auto dimensionSize = 3 * sizeof(UINT);
    const auto bufferSize = static_cast<UINT>(mIndirectBuffer->size());
    if (offset > bufferSize || dimensionSize > bufferSize - offset) {
        mMessages.insert(mCall.id, MessageType::CallFailed,
            "Indirect dimensions exceed buffer size");
        return;
    }

    if (!mIndirectCommandSignature) {
        auto options = D3D12_FEATURE_DATA_D3D12_OPTIONS5{};
        if (FAILED(context.device.CheckFeatureSupport(
                D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options)))
            || options.RaytracingTier < D3D12_RAYTRACING_TIER_1_1) {
            mMessages.insert(mCall.id, MessageType::NotImplemented,
                "Indirect ray dispatch requires DXR Tier 1.1");
            return;
        }

        const auto argument = D3D12_INDIRECT_ARGUMENT_DESC{
            .Type = D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS,
        };
        const auto signature = D3D12_COMMAND_SIGNATURE_DESC{
            .ByteStride = sizeof(D3D12_DISPATCH_RAYS_DESC),
            .NumArgumentDescs = 1,
            .pArgumentDescs = &argument,
        };
        if (FAILED(context.device.CreateCommandSignature(&signature, nullptr,
                IID_PPV_ARGS(&mIndirectCommandSignature)))) {
            mMessages.insert(mCall.id, MessageType::CallFailed);
            return;
        }
    }

    const auto desc = mPipeline->getDispatchRaysDesc(0, 0, 0);
    if (!mIndirectRayArguments) {
        mIndirectRayArguments = createBuffer(context.device, sizeof(desc),
            D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    }
    auto upload = createBuffer(context.device, sizeof(desc),
        D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    auto mappedData = std::add_pointer_t<void>{};
    if (!mIndirectRayArguments || !upload
        || FAILED(upload->Map(0, nullptr, &mappedData))) {
        mMessages.insert(mCall.id, MessageType::CallFailed);
        return;
    }
    std::memcpy(mappedData, &desc, sizeof(desc));
    upload->Unmap(0, nullptr);

    mIndirectBuffer->prepareCopySource(context);
    auto transition = CD3DX12_RESOURCE_BARRIER::Transition(
        mIndirectRayArguments.Get(), D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT,
        D3D12_RESOURCE_STATE_COPY_DEST);
    context.graphicsCommandList->ResourceBarrier(1, &transition);
    context.graphicsCommandList->CopyBufferRegion(mIndirectRayArguments.Get(),
        0, upload.Get(), 0, sizeof(desc));
    // keep the host-owned shader table fields and copy only GPU dimensions
    context.graphicsCommandList->CopyBufferRegion(mIndirectRayArguments.Get(),
        offsetof(D3D12_DISPATCH_RAYS_DESC, Width), mIndirectBuffer->resource(),
        offset, dimensionSize);
    transition = CD3DX12_RESOURCE_BARRIER::Transition(
        mIndirectRayArguments.Get(), D3D12_RESOURCE_STATE_COPY_DEST,
        D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    context.graphicsCommandList->ResourceBarrier(1, &transition);
    context.graphicsCommandList->ExecuteIndirect(
        mIndirectCommandSignature.Get(), 1, mIndirectRayArguments.Get(), 0,
        nullptr, 0);
    context.stagingBuffers.push_back(std::move(upload));
}

void D3DCall::executeClearTexture(D3DContext &context, MessageList &messages)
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

void D3DCall::executeCopyTexture(D3DContext &context, MessageList &messages)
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

void D3DCall::executeClearBuffer(D3DContext &context, MessageList &messages)
{
    if (!mBuffer) {
        messages.insert(mCall.id, MessageType::BufferNotAssigned);
        return;
    }
    mBuffer->clear(context);
    mUsedItems += mBuffer->usedItems();
}

void D3DCall::executeCopyBuffer(D3DContext &context, MessageList &messages)
{
    if (!mBuffer || !mFromBuffer) {
        messages.insert(mCall.id, MessageType::BufferNotAssigned);
        return;
    }
    mBuffer->copy(context, *mFromBuffer);
    mUsedItems += mBuffer->usedItems();
    mUsedItems += mFromBuffer->usedItems();
}

void D3DCall::executeSwapTextures(D3DContext &context, MessageList &messages)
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

void D3DCall::executeSwapBuffers(MessageList &messages)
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
