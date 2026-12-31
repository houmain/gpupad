#pragma once

#include "RenderSessionBase.h"
#include "Inspector.h"
#include "FileCache.h"
#include "message/MessageCapture.h"
#include "Singletons.h"
#include "SynchronizeLogic.h"
#include "media/MediaFrameWriter.h"
#include <cmath>
#include <deque>

class VKTexture;

template <typename T>
void replaceEqual(std::map<ItemId, T> &to, std::map<ItemId, T> &from)
{
    for (auto &[itemId, item] : to)
        if (auto it = from.find(itemId);
            it != from.end() && item == it->second) {

            // implicitly update untitled filename of buffer
            if constexpr (std::is_base_of_v<BufferBase, T>)
                it->second.updateUntitledFilename(item);

            item = std::move(it->second);

            // update texture share handle
            if constexpr (std::is_base_of_v<VKTexture, T>)
                item.updateShareHandle();
        }
}

template <typename CommandQueue>
void RenderSessionBase::reuseUnmodifiedItems(CommandQueue &commandQueue,
    CommandQueue &prevCommandQueue) noexcept
{
    replaceEqual(commandQueue.textures, prevCommandQueue.textures);
    replaceEqual(commandQueue.buffers, prevCommandQueue.buffers);
    for (auto &[itemId, texture] : commandQueue.textures)
        if (auto it = commandQueue.buffers.find(itemId);
            it != commandQueue.buffers.end())
            texture.setTextureBuffer(&it->second);
    replaceEqual(commandQueue.programs, prevCommandQueue.programs);
    replaceEqual(commandQueue.geometrySets, prevCommandQueue.geometrySets);
    replaceEqual(commandQueue.accelerationStructures,
        prevCommandQueue.accelerationStructures);
    for (auto &[itemId, accelerationStructure] :
        commandQueue.accelerationStructures)
        accelerationStructure.relinkGeometrySets(commandQueue.geometrySets);

    // immediately try to link programs
    // when failing restore previous version but keep error messages
    if (mEvaluationType != EvaluationType::Reset)
        for (auto &[id, program] : commandQueue.programs)
            if (auto it = prevCommandQueue.programs.find(id);
                it != prevCommandQueue.programs.end()) {
                auto &prev = it->second;
                if (!shaderSessionSettingsDiffer(prev.session(),
                        program.session())
                    && !program.link(commandQueue.context)
                    && prev.link(commandQueue.context)) {
                    commandQueue.failedPrograms.push_back(std::move(program));
                    program = std::move(prev);
                }
            }
}

template <typename CommandQueue>
void RenderSessionBase::applyAudioTextures(CommandQueue &commandQueue,
    Bindings &bindings, int chunkIndex)
{
    if (chunkIndex >= static_cast<int>(mAudioTextureFrames.size()))
        return;
    const auto &frames = mAudioTextureFrames[static_cast<size_t>(chunkIndex)];
    const auto setAudioTexture = [&](TextureBase *texture,
                                     int level) -> TextureBase * {
        if (!texture)
            return texture;
        const auto itemId = texture->itemId();
        const auto frame = frames.constFind(itemId);
        if (frame == frames.cend())
            return texture;

        auto &queueTexture =
            commandQueue.audioTextures
                .try_emplace({ itemId, chunkIndex }, *frame, 1, itemId)
                .first->second;
        queueTexture.setDataOverride(*frame);
        if (level >= 0)
            queueTexture.boundAsImage();
        else
            queueTexture.boundAsSampler();
        return &queueTexture;
    };
    for (auto &[name, binding] : bindings.textures)
        binding.texture = setAudioTexture(binding.texture, -1);
    for (auto &[name, binding] : bindings.images)
        binding.texture = setAudioTexture(binding.texture, binding.level);
}

template <typename CommandQueue>
BufferBase &RenderSessionBase::getSoundBuffer(CommandQueue &commandQueue,
    ItemId callItemId, int chunkIndex, int size)
{
    auto &soundBuffers = commandQueue.soundBuffers;
    const auto key = SoundBufferKey{ callItemId, chunkIndex };
    auto it = soundBuffers.find(key);
    if (it != soundBuffers.end() && it->second.size() != size) {
        soundBuffers.erase(it);
        it = soundBuffers.end();
    }
    if (it == soundBuffers.end())
        it = soundBuffers.emplace(key, size).first;
    Q_ASSERT(it->second.size() == size);
    return it->second;
}

template <typename CommandQueue>
Bindings RenderSessionBase::prepareSoundChunkBindings(
    CommandQueue &commandQueue, Bindings bindings, ItemId callItemId,
    int chunkIndex, int bufferSize)
{
    applyAudioTextures(commandQueue, bindings, chunkIndex);
    prepareSoundBuffer(bindings, callItemId, chunkIndex,
        getSoundBuffer(commandQueue, callItemId, chunkIndex, bufferSize));
    return bindings;
}

template <typename RenderSession, typename CommandQueue>
void RenderSessionBase::buildCommandQueue(CommandQueue &commandQueue) noexcept
{
    auto &self = *static_cast<RenderSession *>(this);
    const auto &sessionModel = mSessionModelCopy;

    const auto addProgramOnce = [&](ItemId programId) {
        return addOnce(commandQueue.programs,
            sessionModel.findItem<Program>(programId),
            sessionModel.sessionItem());
    };

    const auto addBufferOnce = [&](ItemId bufferId) {
        return addOnce(commandQueue.buffers,
            sessionModel.findItem<Buffer>(bufferId), self);
    };

    const auto addTextureOnce = [&](ItemId textureId) {
        return addOnce(commandQueue.textures,
            sessionModel.findItem<Texture>(textureId), self);
    };

    const auto addTextureBufferOnce = [&](ItemId bufferId, auto *buffer,
                                          Texture::Format format) {
        return addOnce(commandQueue.textures,
            sessionModel.findItem<Buffer>(bufferId), buffer, format, self);
    };

    const auto addTargetOnce = [&](ItemId targetId) {
        auto target = sessionModel.findItem<Target>(targetId);
        auto fb = addOnce(commandQueue.targets, target, self);
        if (fb) {
            const auto &items = target->items;
            for (auto i = 0; i < items.size(); ++i)
                if (auto attachment = castItem<Attachment>(items[i]))
                    fb->setTexture(i, addTextureOnce(attachment->textureId));
        }
        return fb;
    };

    const auto addVertexStreamOnce = [&](ItemId vertexStreamId) {
        auto vertexStream = sessionModel.findItem<Stream>(vertexStreamId);
        auto vs = addOnce(commandQueue.vertexStreams, vertexStream);
        if (vs) {
            const auto &items = vertexStream->items;
            for (auto i = 0; i < items.size(); ++i)
                if (auto attribute = castItem<Attribute>(items[i]))
                    if (auto field =
                            sessionModel.findItem<Field>(attribute->fieldId))
                        vs->setAttribute(i, *field,
                            addBufferOnce(field->parent->parent->id),
                            blockLayout(*castItem<Block>(field->parent)));
        }
        return vs;
    };

    const auto addGeometrySetOnce = [&](const Item *geometrySource) {
        auto renderGeometrySet =
            addOnce(commandQueue.geometrySets, geometrySource);
        if (renderGeometrySet) {
            const auto &items = geometrySource->items;
            for (auto i = 0; i < items.size(); ++i)
                if (auto geometry = castItem<Geometry>(items[i])) {
                    if (auto block = sessionModel.findItem<Block>(
                            geometry->vertexBufferBlockId))
                        renderGeometrySet->setVertexBuffer(i,
                            addBufferOnce(block->parent->id), *block, self);
                    if (auto block = sessionModel.findItem<Block>(
                            geometry->indexBufferBlockId))
                        renderGeometrySet->setIndexBuffer(i,
                            addBufferOnce(block->parent->id), *block, self);
                    if (auto block = sessionModel.findItem<Block>(
                            geometry->transformBufferBlockId))
                        renderGeometrySet->setTransformBuffer(i,
                            addBufferOnce(block->parent->id), *block, self);
                }
        }
        return renderGeometrySet;
    };

    const auto addAccelerationStructureOnce = [&](ItemId accelStructId) {
        const auto accelerationStructure =
            sessionModel.findItem<AccelerationStructure>(accelStructId);
        auto as =
            addOnce(commandQueue.accelerationStructures, accelerationStructure);
        if (as) {
            auto instanceIndex = 0;
            for (auto item : accelerationStructure->items)
                if (auto instance = castItem<Instance>(item)) {
                    // Inline geometry forms a private GeometrySet keyed by the
                    // Instance ID; otherwise use the referenced shared set.
                    const Item *geometrySource = instance;
                    if (instance->items.empty())
                        geometrySource = sessionModel.findItem<GeometrySet>(
                            instance->geometrySetId);
                    as->setGeometrySet(instanceIndex++,
                        addGeometrySetOnce(geometrySource));
                }
        }
        return as;
    };

    const auto addBinding = [&](Commands &commands, const Binding &b,
                                ItemId sourceId) {
        const auto bind = [&](auto apply) {
            commands.emplace_back([this, id = b.id, sourceId, apply = std::move(apply)](
                                      BindingState &state) {
                if (state.execution.skipped())
                    return;
                auto &scope = state.scopes.top();
                if (mInspector && sourceId)
                    scope.recordSource(sourceId, *mInspector);
                const auto failures = MessageCapture::failures();
                apply(scope);
                if (failures != MessageCapture::failures())
                    scope.invalidBindings.insert(id);
                else if (!scope.invalidBindings.empty())
                    scope.invalidBindings.remove(id);
            });
        };
        const auto version = [this, &commandQueue, id = b.id, index = b.historyIndex](
                                 auto *resource) -> decltype(resource) {
            if (!resource || index == "0")
                return resource;
            const auto i = mScriptSession->engine().evaluateInt(index, id);
            if (!i)
                return resource;
            auto &history = [&]() -> auto & {
                if constexpr (std::is_base_of_v<TextureBase, std::remove_pointer_t<decltype(resource)>>)
                    return commandQueue.textureHistory;
                else
                    return commandQueue.bufferHistory;
            }();
            auto versions = find(history, resource->itemId());
            if (!versions || i < 0 || i > static_cast<int>(versions->size())) {
                mMessages.insert(id, MessageType::InvalidHistoryIndex);
                return static_cast<decltype(resource)>(nullptr);
            }
            return &(*versions)[i - 1];
        };
        switch (b.bindingType) {
        case Binding::BindingType::BindingSet:
            Q_UNREACHABLE();
        case Binding::BindingType::Uniform:
            bind([this, id = b.id, name = b.name](Bindings &scope) {
                scope.uniforms.insert(name, uniformBinding(id));
            });
            break;

        case Binding::BindingType::Texture:
        case Binding::BindingType::Sampler: {
            static const auto defaultSampler = Sampler{ };
            const auto sampler = (b.samplerId
                    ? sessionModel.findItem<Sampler>(b.samplerId)
                    : &defaultSampler);
            if (b.bindingType == Binding::BindingType::Sampler) {
                bind([name = b.name, binding = SamplerBinding{ b.id, sampler }](
                         Bindings &scope) { scope.samplers[name] = binding; });
            } else {
                auto texture = addTextureOnce(b.textureId);
                if (texture)
                    texture->boundAsSampler();
                bind([this, id = b.id, name = b.name, texture, sampler, version,
                         level = b.baseLevel, levels = b.levelCount,
                         layer = b.baseLayer, layers = b.layerCount](Bindings &scope) {
                    auto &engine = mScriptSession->engine();
                    scope.textures[name] = { id, version(texture), sampler, {
                        engine.evaluateInt(level, id), engine.evaluateInt(levels, id),
                        engine.evaluateInt(layer, id), engine.evaluateInt(layers, id) } };
                });
            }
            break;
        }
        case Binding::BindingType::Image: {
            auto texture = addTextureOnce(b.textureId);
            if (texture)
                texture->boundAsImage();
            bind([this, id = b.id, name = b.name, texture, version,
                     level = b.level, layer = b.layer, format = b.imageFormat](Bindings &scope) {
                auto &engine = mScriptSession->engine();
                scope.images[name] = { id, name, version(texture),
                    engine.evaluateInt(level, id), engine.evaluateInt(layer, id), format };
            });
            break;
        }

        case Binding::BindingType::TextureBuffer: {
            bind(
                [version, binding = ImageBinding{ b.id, b.name,
                     addTextureBufferOnce(b.bufferId,
                         addBufferOnce(b.bufferId),
                         static_cast<Texture::Format>(b.imageFormat)),
                     0, -1,
                     b.imageFormat }](Bindings &scope) {
                    auto &image = scope.images[binding.name] = binding;
                    image.texture = version(binding.texture);
                });
            break;
        }

        case Binding::BindingType::Buffer:
            bind([version, binding = BufferBinding{ b.id, b.name,
                            addBufferOnce(b.bufferId), 0 }](Bindings &scope) {
                auto &entry = scope.buffers[binding.name] = binding;
                entry.buffer = version(binding.buffer);
            });
            break;

        case Binding::BindingType::BufferBlock:
            if (auto block = sessionModel.findItem<Block>(b.blockId)) {
                auto buffer = addBufferOnce(block->parent->id);
                const auto [offset, rows] = blockLayout(*block);
                const auto binding = BufferBinding{ b.id, b.name, buffer,
                    block->id, static_cast<uint32_t>(std::max(0, offset)),
                    static_cast<uint32_t>(std::max(0, rows)) * getBlockStride(*block) };
                bind([version, binding](Bindings &scope) {
                    auto &entry = scope.buffers[binding.name] = binding;
                    entry.buffer = version(binding.buffer);
                });
            } else if (sourceId)
                bind([](Bindings &) { });
            break;

        case Binding::BindingType::Subroutine:
            bind([binding = SubroutineBinding{ b.id, b.name,
                            b.subroutine }](Bindings &scope) {
                scope.subroutines[binding.name] = binding;
            });
            break;

        case Binding::BindingType::AccelerationStructure:
            bind([binding = AccelerationStructureBinding{ b.id,
                            b.name, addAccelerationStructureOnce(
                                        b.accelerationStructureId) }](
                           Bindings &scope) {
                scope.accelerationStructures[binding.name] = binding;
            });
            break;
        }
    };

    const auto makeLeafCall = [&](const Call &item, const Invocation &invocation) -> LeafCall {
        const auto path = MessageList::scopedCallPath(invocation.path);
        const auto kind = getKind(item, invocation.resources.values);
        if (kind.resource) {
            const auto id = item.resourceId;
            const auto buffer = addBufferOnce(id);
            const auto texture = buffer ? nullptr : addTextureOnce(id);
            if (kind.fromResource) {
                if (buffer)
                    addBufferOnce(item.fromResourceId);
                else if (texture) {
                    const auto from = addTextureOnce(item.fromResourceId);
                    if (item.callType == Call::CallType::Swap && texture != from)
                        commandQueue.addTextureSwap(texture, from);
                }
            }
            return [this, &commandQueue](const Call &call, const BindingState &state,
                       InspectedCall *inspected) {
                executeLeafCall<RenderSession>(commandQueue, call, nullptr, state, inspected);
            };
        }

        auto call = item;
        static_cast<CallResources &>(call) = invocation.resources.values;
        auto queueCall = std::make_shared<typename CommandQueue::Call>(
            call, sessionModel.sessionItem());
        if (kind.draw || kind.compute)
            queueCall->setProgram(addProgramOnce(call.programId));
        if (kind.draw) {
            queueCall->setTarget(addTargetOnce(call.targetId));
            if (!kind.mesh)
                queueCall->setVextexStream(addVertexStreamOnce(call.vertexStreamId));
            if (kind.indexed)
                if (auto block = sessionModel.findItem<Block>(call.indexBufferBlockId))
                    queueCall->setIndexBuffer(addBufferOnce(block->parent->id),
                        *block, blockLayout(*block));
        }
        if (kind.trace)
            if (auto table = sessionModel.findItem<ShaderTable>(call.shaderTableId)) {
                queueCall->setShaderTable(table);
                queueCall->setProgram(addProgramOnce(table->programId));
            }
        if (kind.indirect)
            if (auto block = sessionModel.findItem<Block>(call.indirectBufferBlockId))
                queueCall->setIndirectBuffer(addBufferOnce(block->parent->id),
                    *block, blockLayout(*block).offset);

        return [this, &commandQueue, shader = std::move(queueCall)](
                   const Call &item, const BindingState &state, InspectedCall *inspected) {
            executeLeafCall<RenderSession>(commandQueue, item, shader.get(), state, inspected);
        };
    };

    const auto builder = CommandBuilder{ *this, addBinding, makeLeafCall };
    builder.configureHistories(sessionModel.sessionItem());
    commandQueue.commands = builder.buildScope(sessionModel.sessionItem());
    for (auto it = mProperties.histories.cbegin(); it != mProperties.histories.cend(); ++it) {
        const auto id = it.key();
        const auto count = it->length();
        if (const auto texture = sessionModel.findItem<Texture>(id)) {
            auto &versions = commandQueue.textureHistory[id];
            for (auto i = 0; i < count; ++i) {
                auto &slot = versions.emplace_back(*texture, self);
                slot.historyIndex = i + 1;
            }
        } else if (const auto buffer = sessionModel.findItem<Buffer>(id)) {
            auto &versions = commandQueue.bufferHistory[id];
            const auto view = find(commandQueue.textures, id);
            for (auto i = 0; i < count; ++i) {
                auto &slot = versions.emplace_back(*buffer, self);
                slot.historyIndex = i + 1;
                if (view)
                    commandQueue.textureHistory[id].emplace_back(*buffer, &slot,
                        view->format(), self).historyIndex = i + 1;
            }
        }
    }
    commandQueue.prepareTextureSwaps();

    if (mEvaluationType == EvaluationType::Reset) {
        auto textures = QSet<QString>();
        auto binaries = QSet<QString>();
        for (const auto &[id, texture] : commandQueue.textures)
            if (texture.sourceType() == Texture::SourceType::NoSource)
                textures.insert(texture.fileName());
        for (const auto &[id, buffer] : commandQueue.buffers)
            binaries.insert(buffer.fileName());
        Singletons::fileCache().prefetch(textures, binaries);
    }
}

template <typename CommandQueue>
void RenderSessionBase::executeResourceCall(CommandQueue &queue, const Call &call)
{
    using C = Call::CallType;
    if (call.executeOn == Call::ExecuteOn::EveryEvaluation)
        mUsedItems += session().id;
    const auto id = call.resourceId;
    const auto from = call.fromResourceId;
    const auto buffer = find(queue.buffers, id);
    const auto texture = buffer ? nullptr : find(queue.textures, id);
    if (!texture && !buffer) {
        mMessages.insert(call.id, MessageType::ResourceNotAssigned);
        return;
    }
    const auto use = [&](const auto &resource) {
        if (call.executeOn != Call::ExecuteOn::EveryEvaluation)
            return;
        if (call.callType == C::Swap)
            mUsedItems += resource.itemId();
        else
            mUsedItems += resource.usedItems();
    };
    if ((call.callType == C::Copy || call.callType == C::Swap) && !from) {
        mMessages.insert(call.id, buffer ? MessageType::BufferNotAssigned
                                         : MessageType::TextureNotAssigned);
        return;
    }
    auto &context = queue.context;
    if (call.callType == C::AdvanceHistory)
        return advanceHistory(queue, call);

    if (buffer) {
        if (call.callType == C::GenerateMipmaps) {
            mMessages.insert(call.id, MessageType::TextureNotAssigned);
            return;
        }
        use(*buffer);
        if (call.callType == C::Clear) {
            if (!buffer->clear(context))
                mMessages.insert(call.id, MessageType::CallFailed, "Buffer clear");
        } else if (auto source = find(queue.buffers, from); source && source != buffer) {
            use(*source);
            if (call.callType == C::Copy)
                buffer->copy(context, *source);
            else if (!buffer->swap(context, *source))
                mMessages.insert(call.id, MessageType::SwappingBuffersFailed);
        } else {
            mMessages.insert(call.id, MessageType::IncompatibleResources);
        }
        return;
    }

    use(*texture);
    if (call.callType == C::GenerateMipmaps) {
        if (!texture->generateMipmaps(context))
            mMessages.insert(call.id, MessageType::GeneratingMipmapsFailed);
    } else if (call.callType == C::Clear) {
        auto color = std::array<double, 4>{ call.clearColor.redF(),
            call.clearColor.greenF(), call.clearColor.blueF(), call.clearColor.alphaF() };
        if (getTextureSampleType(texture->format()) == TextureSampleType::Float)
            for (auto i = 0; i < 3; ++i) {
                const auto s = color[i];
                color[i] = s > 0.0031308 ? 1.055 * std::pow(s, 1.0 / 2.4) - 0.055
                                         : 12.92 * s;
            }
        if (!texture->clear(context, color, call.clearDepth, call.clearStencil))
            mMessages.insert(call.id, MessageType::ClearingTextureFailed);
    } else if (auto source = find(queue.textures, from);
        source && source != texture && source->target() != Texture::Target::TargetBuffer) {
        use(*source);
        if (call.callType == C::Copy) {
            if (!texture->copy(context, *source))
                mMessages.insert(call.id, MessageType::CopyingTextureFailed);
        } else if (!texture->swap(context, *source)) {
            mMessages.insert(call.id, MessageType::SwappingTexturesFailed);
        }
    } else {
        mMessages.insert(call.id, MessageType::IncompatibleResources);
    }
}

template <typename CommandQueue>
void RenderSessionBase::advanceHistory(CommandQueue &queue, const Call &call)
{
    const auto id = call.resourceId;
    auto it = mProperties.histories.find(id);
    Q_ASSERT(it != mProperties.histories.end());
    mUsedItems += id;
    if (!it->length()) {
        mMessages.insert(call.id, MessageType::InvalidHistoryLength);
        return;
    }
    // Keep resource addresses stable for previously bound views. Swapping
    // current with each slot in order recycles the oldest backing store.
    const auto rotate = [&](auto &current, auto &versions, MessageType error) {
        for (auto &slot : versions)
            if (!current.swap(queue.context, slot)) {
                mMessages.insert(call.id, error);
                return;
            }
        it->advance();
    };
    if (auto buffer = find(queue.buffers, id))
        rotate(*buffer, queue.bufferHistory.at(id), MessageType::SwappingBuffersFailed);
    else
        rotate(queue.textures.at(id), queue.textureHistory.at(id),
            MessageType::SwappingTexturesFailed);
}

template <typename RenderSession, typename CommandQueue>
void RenderSessionBase::executeLeafCall(CommandQueue &queue,
    const Call &call, typename CommandQueue::Call *shader,
    const BindingState &state, InspectedCall *inspected)
{
    const auto inspection = QScopedValueRollback(InspectedCall::current, inspected);
    auto merged = shader ? prepareBindings(state, inspected) : Bindings{ };

    auto &self = *static_cast<RenderSession *>(this);
    const auto query = timeQueryCount();
    const auto timing = inspected && self.beginTimeQuery(query);
    if (timing)
        mInspector->queries.append(inspected->id);

    if (!shader) {
        executeResourceCall(queue, call);
        if constexpr (requires { queue.context.finishCall(call.id, mMessages); })
            queue.context.finishCall(call.id, mMessages);
    } else if (call.callType == Call::CallType::ComputeSound) {
        const auto size = getSoundBufferSize();
        queue.context.soundWorkGroupCount = getSoundWorkGroupCount(size);
        for (auto i = 0; i < mAudioChunkCount; ++i)
            shader->execute(queue.context,
                prepareSoundChunkBindings(queue, merged, call.id, i, size),
                mMessages, mScriptSession->engine());
    } else {
        shader->execute(queue.context, std::move(merged), mMessages,
            mScriptSession->engine());
    }

    if (timing)
        self.endTimeQuery(query);
    if (inspected && !MessageCapture::currentFailed()) {
        const QSet<ItemId> noItems;
        mInspector->captureAccesses(*inspected, mSessionModelCopy,
            shader ? shader->bindings() : nullptr, mProperties,
            shader ? shader->usedItems() : noItems, [&](InspectedResource &resource) {
                // Texture buffers share their ID with the underlying Buffer.
                if (auto buffer = find(queue.buffers, resource.itemId))
                    resource.capture(*buffer);
                else if (auto texture = find(queue.textures, resource.itemId))
                    resource.capture(*texture);
            });
    }
    if (inspected && !inspected->programInterface.isEmpty())
        mInspector->interfaces.insert(inspected->programId(), inspected->programInterface);
    if (shader && call.executeOn == Call::ExecuteOn::EveryEvaluation)
        mUsedItems += shader->usedItems();
}

template <typename CommandQueue>
void RenderSessionBase::beginDownloadModifiedResources(
    CommandQueue &commandQueue) noexcept
{
    for (auto &[itemId, program] : commandQueue.programs)
        if (program.printf().isUsed())
            program.printf().beginDownload(commandQueue.context);

    if (const auto textureItemId = mMediaFrameWriter->textureItemId())
        if (auto texture = find(commandQueue.textures, textureItemId))
            texture->beginDownload(commandQueue.context);

    for (auto &[itemId, buffer] : commandQueue.buffers)
        if (!recording() && !buffer.fileName().isEmpty()
            && (mItemsChanged || mEvaluationType != EvaluationType::Steady))
            buffer.beginDownload(commandQueue.context,
                mEvaluationType != EvaluationType::Reset);

    if (mAudioChunkCount > 0)
        for (auto &[key, buffer] : commandQueue.soundBuffers)
            if (key.second < mAudioChunkCount)
                buffer.beginDownload(commandQueue.context, false);
}

template <typename CommandQueue>
void RenderSessionBase::finishCommandQueue(CommandQueue &commandQueue) noexcept
{
    Q_ASSERT(onMainThread());
    auto &synchronizeLogic = Singletons::synchronizeLogic();
    const auto guard = synchronizeLogic.applyingEvaluation();

    for (auto &[itemId, program] : commandQueue.programs)
        if (program.printf().isUsed())
            mMessages += program.printf().finishDownload(program.itemId());

    for (auto &[itemId, texture] : commandQueue.textures)
        if (mMediaFrameWriter->textureRequested(itemId)) {
            texture.finishDownload();
            if (!texture.data().isNull())
                mMediaFrameWriter->writeTexture(texture.data());
        } else if (!recording() && texture.deviceCopyModified()
            && texture.sourceType() == Texture::SourceType::NoSource) {
            synchronizeLogic.handleTextureDeviceDataChanged(texture.itemId(),
                texture.data(), texture.shareHandle(), texture.samples());
        }

    for (auto &[itemId, buffer] : commandQueue.buffers)
        if (!recording() && buffer.finishDownload())
            synchronizeLogic.handleBufferDataChanged(buffer.itemId(),
                buffer.data());

    auto soundBuffers = std::vector<std::pair<SoundBufferKey, QByteArray>>{ };
    for (auto &[key, buffer] : commandQueue.soundBuffers)
        if (key.second < mAudioChunkCount && buffer.finishDownload())
            soundBuffers.emplace_back(key, getSoundBufferData(buffer));
    writeAudioBuffers(std::move(soundBuffers));
}
