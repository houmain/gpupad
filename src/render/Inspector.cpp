#include "Inspector.h"
#include "RenderSessionBase.h"
#include "Reflection.h"
#include "scripting/ScriptEngine.h"
#include <QJsonDocument>
#include <QMetaEnum>
#include <algorithm>

thread_local InspectedCall *InspectedCall::current{};

namespace {
    template <typename T>
    QString enumName(T value)
    {
        return QString::fromLatin1(QMetaEnum::fromType<T>().valueToKey(value));
    }

    QJsonObject property(ItemId id, QJsonValue value)
    {
        return { { "sourceId", id }, { "value", value } };
    }

    using Type = Binding::BindingType;

    // Each binding category has its own namespace in Bindings.
    Type category(Type type)
    {
        if (type == Type::BufferBlock)
            return Type::Buffer;
        if (type == Type::TextureBuffer)
            return Type::Image;
        return type;
    }

    InspectedBinding captureBinding(const Binding &binding, const ScriptEngine &engine)
    {
        auto result = InspectedBinding{ binding.id, binding.bindingType, binding.name };
        switch (binding.bindingType) {
        case Type::Uniform:
            if (const auto values = engine.findUniform(binding.id))
                result.values = *values;
            break;
        case Type::BindingSet:    result.resourceId = binding.bindingSetId; break;
        case Type::Sampler: result.samplerId = binding.samplerId; break;
        case Type::Texture:
            result.samplerId = binding.samplerId;
            result.resourceId = binding.textureId;
            break;
        case Type::Image:         result.resourceId = binding.textureId; break;
        case Type::TextureBuffer:
        case Type::Buffer:        result.resourceId = binding.bufferId; break;
        case Type::BufferBlock:   result.resourceId = binding.blockId; break;
        case Type::Subroutine:    result.subroutine = binding.subroutine; break;
        case Type::AccelerationStructure:
            result.resourceId = binding.accelerationStructureId;
            break;
        }
        return result;
    }

    InspectorSnapshot::BindingSource captureSource(const Binding &source,
        const ScriptEngine &engine, const ResolvedBindingSet &set)
    {
        auto result = InspectorSnapshot::BindingSource{};
        const auto add = [&](const Binding &binding) {
            auto &entry = result.entries.emplaceBack(captureBinding(binding, engine));
            if (&source == &binding)
                return;
            auto setId = binding.parent->id;
            while (setId) {
                entry.bindingSetIds.prepend(setId);
                if (setId == source.bindingSetId)
                    break;
                const auto ref = set.parents.value(setId);
                if (!ref)
                    break;
                entry.referenceIds.prepend(ref->id);
                setId = ref->parent->id;
            }
            entry.referenceIds.prepend(source.id);
        };
        if (source.bindingType != Type::BindingSet) {
            add(source);
        } else {
            // Reapplying a subset runs its selectors again, but only its
            // last reference contributes to the binding history.
            auto seen = QSet<ItemId>{};
            for (auto it = set.members.crbegin(); it != set.members.crend(); ++it)
                if (!seen.contains((*it)->id)) {
                    seen.insert((*it)->id);
                    add(**it);
                }
            std::reverse(result.entries.begin(), result.entries.end());
            for (const auto &[invalid, messageId] : set.invalid) {
                add(*invalid);
                result.errors.append(messageId);
            }
        }
        return result;
    }

    std::optional<Type> missingBindingType(MessageType type)
    {
        switch (type) {
        case MessageType::UniformNotSet:    return Type::Uniform;
        case MessageType::TextureSamplerNotSet:
        case MessageType::TextureNotSet:    return Type::Texture;
        case MessageType::SamplerNotSet:    return Type::Sampler;
        case MessageType::BufferNotSet:     return Type::Buffer;
        case MessageType::ImageNotSet:      return Type::Image;
        case MessageType::SubroutineNotSet: return Type::Subroutine;
        case MessageType::AccelerationStructureNotAssigned: return Type::AccelerationStructure;
        default:                            return {};
        }
    }
} // namespace

InspectedCall &InspectorSnapshot::append(const SessionModel &model,
    const Call &call, const ResolvedCallResources &resources, const QString &path,
    bool scheduled)
{
    auto &result = calls.emplaceBack();
    result.id = static_cast<int>(calls.size());
    result.callId = call.id;
    result.name = call.name;
    result.path = path;
    result.captureProperties(model, call, resources);
    result.status = scheduled ? "Executed" : "Skipped";
    if (scheduled && result.kind.invoke)
        result.duration = 0.0;
    if (!parents.empty()) {
        result.parentId = parents.back();
        auto &parent = calls[result.parentId - 1];
        parent.children.append(result.id);
        result.invocations = parent.invocations;
        result.invocations.append(parent.callId);
    }
    result.iterations = iterations;
    if (result.programId() && !shaderFiles.contains(result.programId())) {
        auto &files = shaderFiles[result.programId()];
        if (const auto program = model.findItem<Program>(result.programId()))
            for (const auto child : program->items)
                if (auto shader = castItem<Shader>(child);
                    shader && !shader->fileName.isEmpty())
                    files.insert(shader->fileName);
    }
    result.linked = model.sessionItem().renderer == Session::Renderer::OpenGL;
    result.programInterface = interfaces.value(result.programId());
    return result;
}

QString InspectedCall::callType() const
{
    return enumName(type);
}

void InspectedCall::captureProperties(const SessionModel &model,
    const Call &call, const ResolvedCallResources &resolved)
{
    type = call.callType;
    kind = getKind(call);
    if (type == Call::CallType::Evaluate) {
        code = call.code;
        return;
    }
    if (kind.draw || kind.compute || kind.invoke)
        resources = resolved;
    if (kind.invoke)
        callGroupId = call.callGroupId;
    if (kind.trace) {
        shaderTableId = call.shaderTableId;
        if (const auto table = model.findItem<ShaderTable>(shaderTableId)) {
            resources.values.programId = table->programId;
            resources.sources.programId = table->id;
        }
    }
    if (kind.indirect)
        indirectBufferBlockId = call.indirectBufferBlockId;

    using P = CallParameter;
    const auto expression = [&](P id, const char *name, const QString &text) {
        parameters.append({ id, name, text, {} });
    };
    if (kind.draw && !kind.mesh) {
        primitiveType = call.primitiveType;
        if (kind.patches)
            expression(P::PatchVertices, "patchVertices", call.patchVertices);
        if (!kind.indirect) {
            expression(P::First, "first", call.first);
            expression(P::Count, "count", call.count);
            expression(P::InstanceCount, "instanceCount", call.instanceCount);
            expression(P::BaseInstance, "baseInstance", call.baseInstance);
            if (kind.indexed)
                expression(P::BaseVertex, "baseVertex", call.baseVertex);
        }
    }
    if (kind.draw && kind.indirect)
        expression(P::DrawCount, "drawCount", call.drawCount);
    if (kind.usesWorkGroups())
        dispatchExpression = call.workGroups;
    if (kind.usesLaunchSize())
        dispatchExpression = call.launchSize;
    if (!kind.usesBindings()) {
        textureId = call.textureId;
        fromTextureId = call.fromTextureId;
        bufferId = call.bufferId;
        fromBufferId = call.fromBufferId;
        clearColor = call.clearColor;
        clearDepth = call.clearDepth;
        clearStencil = call.clearStencil;
    }
}

QJsonObject InspectedCall::properties() const
{
    if (type == Call::CallType::Evaluate)
        return { { "code", property(callId, code) } };
    auto result = QJsonObject();
    const auto resource = [&](const char *name, ItemId CallResources::*field) {
        result[name] = property(resources.sources.*field, resources.values.*field);
    };
    if (kind.invoke)
        result["callGroupId"] = property(callId, callGroupId);
    if (kind.draw || kind.compute || kind.invoke
        || (kind.trace && resources.sources.programId))
        resource("programId", &CallResources::programId);
    if (kind.draw || kind.invoke)
        resource("targetId", &CallResources::targetId);
    if ((kind.draw && !kind.mesh) || kind.invoke)
        resource("vertexStreamId", &CallResources::vertexStreamId);
    if (kind.indexed || kind.invoke)
        resource("indexBufferBlockId", &CallResources::indexBufferBlockId);
    if (kind.trace)
        result["shaderTableId"] = property(callId, shaderTableId);
    if (kind.indirect)
        result["indirectBufferBlockId"] = property(callId, indirectBufferBlockId);
    if (kind.draw && !kind.mesh)
        result["primitiveType"] = property(callId, enumName(primitiveType));
    for (const auto &parameter : parameters) {
        auto entry = QJsonObject{ { "sourceId", callId },
            { "expression", parameter.expression } };
        if (parameter.value)
            entry["value"] = *parameter.value;
        result[parameter.name] = entry;
    }
    if (kind.usesWorkGroups() || kind.usesLaunchSize()) {
        auto entry = QJsonObject{ { "sourceId", callId },
            { "expression", dispatchExpression } };
        if (dispatchSize) {
            const auto [x, y, z] = *dispatchSize;
            entry["value"] = QJsonArray{ double(x), double(y), double(z) };
            const auto [lx, ly, lz] = localSize;
            if (lx && ly && lz) {
                result["localSize"] = property(programId(),
                    QJsonArray{ double(lx), double(ly), double(lz) });
                result["invocationCount"] = property(callId,
                    QJsonArray{ double(x) * lx, double(y) * ly, double(z) * lz });
            }
        }
        result[kind.usesWorkGroups() ? "workGroups" : "launchSize"] = entry;
    }
    if (!kind.usesBindings()) {
        using C = Call::CallType;
        if (type == C::GenerateMipmaps || type == C::ClearTexture
            || type == C::CopyTexture
            || type == C::SwapTextures) {
            result["textureId"] = property(callId, textureId);
            if (type == C::ClearTexture) {
                result["clearColor"] =
                    property(callId, clearColor.name(QColor::HexArgb));
                result["clearDepth"] = property(callId, clearDepth);
                result["clearStencil"] = property(callId, clearStencil);
            } else if (type != C::GenerateMipmaps) {
                result["fromTextureId"] = property(callId, fromTextureId);
            }
        } else {
            result["bufferId"] = property(callId, bufferId);
            if (type != C::ClearBuffer)
                result["fromBufferId"] = property(callId, fromBufferId);
        }
    }
    return result;
}

void InspectedCall::setParameter(CallParameter id, double value)
{
    for (auto &parameter : parameters)
        if (parameter.id == id) {
            parameter.value = value;
            return;
        }
}

void InspectedCall::setDrawParameters(double first, double count,
    double instanceCount, double baseVertex, double baseInstance,
    double drawCount)
{
    setParameter(CallParameter::First, first);
    setParameter(CallParameter::Count, count);
    setParameter(CallParameter::InstanceCount, instanceCount);
    setParameter(CallParameter::BaseVertex, baseVertex);
    setParameter(CallParameter::BaseInstance, baseInstance);
    setParameter(CallParameter::DrawCount, drawCount);
}

void InspectedCall::addReflection(const Reflection &reflection)
{
    if (!reflection)
        return;
    auto stages = programInterface["stages"].toArray();
    auto stage =
        QJsonDocument::fromJson(getJsonString(reflection).toUtf8()).object();
    if (linked)
        stage["stage"] = "Linked";
    stages.append(stage);
    programInterface["stages"] = stages;
}

QJsonObject InspectedCall::Variable::toJson() const
{
    auto result = QJsonObject{ { "stage", stage } };
    if (!type.isEmpty())
        result["type"] = type;
    if (binding >= 0)
        result["binding"] = binding;
    if (set >= 0)
        result["set"] = set;
    if (location >= 0)
        result["location"] = location;
    if (dataType)
        result["dataType"] = dataType;
    if (arraySize > 1)
        result["arraySize"] = arraySize;
    if (offset >= 0)
        result["offset"] = offset;
    if (arrayStride)
        result["arrayStride"] = arrayStride;
    if (matrixStride) {
        result["matrixStride"] = matrixStride;
        result["rowMajor"] = rowMajor;
    }
    return result;
}

void InspectedCall::addVariable(Type type, const QString &key, Variable variable)
{
    auto &list = variables[{ category(type), key }];
    // OpenGL exposes both the array and each element as standalone uniforms.
    if (variable.location >= 0)
        for (const auto &v : std::as_const(list))
            if (v.location <= variable.location && variable.location < v.location + v.arraySize)
                return;
    if (!list.contains(variable))
        list.append(std::move(variable));
}

void InspectedCall::addDescriptor(Type type, const QString &key,
    const Reflection &reflection, const SpvReflectDescriptorBinding &desc, int element)
{
    auto variable = Variable{
        .stage = linked ? QStringLiteral("Linked") : getReflectionStage(reflection),
        .binding = static_cast<int>(desc.binding) + element,
        .set = linked ? -1 : static_cast<int>(desc.set),
    };
    if (type == Type::AccelerationStructure)
        variable.type = QStringLiteral("accelerationStructure");
    else if (type == Type::Buffer) {
        variable.type = getBufferBlockTypeName(desc.block);
        if (variable.type.isEmpty())
            variable.type = QString::fromUtf8(desc.type_description->type_name);
    } else
        variable.type = getReflectionType(desc);
    addVariable(type, key, std::move(variable));
}

void InspectedCall::addMember(const QString &key, const Reflection &reflection,
    int set, int slot, const UniformBlockMember &member,
    int first, int count)
{
    addVariable(Type::Uniform, key, {
        .stage = linked ? QStringLiteral("Linked") : getReflectionStage(reflection),
        .type = getReflectionType(*member.description),
        .binding = slot,
        .set = linked ? -1 : set,
        .arraySize = count,
        .offset = member.offset + first * member.arrayStride,
        .arrayStride = member.arrayStride,
        .matrixStride = member.columns > 1 ? std::max(member.rowStride, member.columnStride) : 0,
        .rowMajor = member.rowStride > member.columnStride,
    });
}

void InspectorSnapshot::captureBindings(InspectedCall &call,
    const SessionModel &model, const QList<Bindings> &scopes,
    const Bindings &merged,
    const QHash<ItemId, ResolvedBindingSet> &resolvedSets, const ScriptEngine &engine)
{
    // Values are shared within an iteration. Key by the authored reference
    // because two references to the same set have different provenance.
    for (const auto &scope : scopes)
        for (auto id : scope.sources) {
            auto it = bindingSources.constFind(id);
            if (it == bindingSources.cend()) {
                const auto source = model.findItem<Binding>(id);
                if (!source)
                    continue;
                it = bindingSources.insert(id,
                    captureSource(*source, engine, resolvedSets.value(id)));
            }
            call.bindingSources.append(it->entries);
            for (auto error : it->errors)
                call.messageIds.insert(error);
        }

    // Only the renderer knows which entries survived merging the scopes.
    const auto record = [&](const auto &bindings) {
        for (const auto &[name, binding] : bindings)
            call.effectiveBindings.append({ binding.bindingItemId });
    };
    for (const auto &binding : merged.uniforms)
        call.effectiveBindings.append({ binding.bindingItemId });
    record(merged.textures);
    record(merged.samplers);
    record(merged.images);
    record(merged.buffers);
    record(merged.subroutines);
    record(merged.accelerationStructures);
}

QJsonObject InspectedBinding::toJson() const
{
    auto entry = QJsonObject{ { "bindingId", id }, { "name", name },
        { "bindingType", enumName(type) } };
    if (!referenceIds.empty()) {
        auto sets = QJsonArray();
        auto refs = QJsonArray();
        for (auto id : bindingSetIds)
            sets.append(id);
        for (auto id : referenceIds)
            refs.append(id);
        entry["bindingSetIds"] = sets;
        entry["referenceIds"] = refs;
    }
    switch (type) {
    case Type::BindingSet:
        entry["bindingSetId"] = resourceId;
        entry["status"] = "Invalid";
        break;
    case Type::Uniform: {
        auto array = QJsonArray();
        for (auto value : values)
            array.append(value);
        entry["values"] = array;
        break;
    }
    case Type::Sampler: entry["samplerId"] = samplerId; break;
    case Type::Texture:
        entry["textureId"] = resourceId;
        entry["samplerId"] = samplerId;
        break;
    case Type::Image:         entry["textureId"] = resourceId; break;
    case Type::TextureBuffer:
    case Type::Buffer:        entry["bufferId"] = resourceId; break;
    case Type::BufferBlock:   entry["blockId"] = resourceId; break;
    case Type::Subroutine:    entry["subroutine"] = subroutine; break;
    case Type::AccelerationStructure:
        entry["accelerationStructureId"] = resourceId;
        break;
    }
    return entry;
}

QJsonArray InspectedCall::bindings() const
{
    auto result = QJsonArray();
    auto effective = QHash<ItemId, BindingUse::Status>();
    for (const auto &use : effectiveBindings)
        effective.insert(use.id, use.status);

    const auto attachVariables = [&](QJsonObject &entry, const BindingKey &key) {
        const auto it = variables.constFind(key);
        if (it == variables.cend())
            return;
        auto list = QJsonArray();
        for (const auto &variable : *it)
            list.append(variable.toJson());
        entry["variables"] = list;
    };
    auto history = QMap<BindingKey, QList<const InspectedBinding *>>();
    for (const auto &source : bindingSources)
        for (const auto &entry : source) {
            // Invalid set references with the same label remain distinct.
            if (entry.type == Type::BindingSet)
                result.append(entry.toJson());
            else
                history[{ category(entry.type), entry.name }].append(&entry);
        }
    for (const auto &[key, entries] : std::as_const(history).asKeyValueRange()) {
        // The same binding can be reached through multiple set references.
        auto index = entries.size() - 1;
        for (auto i = entries.size(); i > 0; --i)
            if (effective.contains(entries.at(i - 1)->id)) {
                index = i - 1;
                break;
            }
        const auto &winner = *entries.at(index);
        auto entry = winner.toJson();
        attachVariables(entry, key);
        if (auto it = textureViews.constFind(winner.id); it != textureViews.cend()) {
            entry["baseLevel"] = it->baseLevel;
            entry["levelCount"] = it->levelCount;
            entry["baseLayer"] = it->baseLayer;
            entry["layerCount"] = it->layerCount;
        }
        if (winner.type == Type::Texture || winner.type == Type::Sampler)
            entry["samplerUsed"] = sampledBindings.contains(winner.id);
        switch (effective.value(winner.id, BindingUse::Invalid)) {
        case BindingUse::Bound:      entry["status"] = "Bound"; break;
        case BindingUse::Additional: entry["status"] = "Additional"; break;
        case BindingUse::Invalid:    entry["status"] = "Invalid"; break;
        }
        if (missingBindings.contains(key))
            entry["status"] = "Invalid";
        if (entries.size() > 1) {
            auto overridden = QJsonArray();
            for (auto i = 0; i < entries.size(); ++i)
                if (i != index)
                    overridden.append(entries.at(i)->toJson());
            entry["overridden"] = overridden;
        }
        result.append(entry);
    }

    for (const auto &key : missingBindings) {
        if (history.contains(key))
            continue;
        auto entry = QJsonObject{ { "name", key.second },
            { "bindingType", enumName(key.first) }, { "status", "Missing" } };
        attachVariables(entry, key);
        result.append(entry);
    }
    return result;
}

void InspectedCall::addMessage(const Message &message)
{
    auto entry = QJsonObject{ { "itemId", message.itemId },
        { "severity", getMessageSeverityText(message) },
        { "text", getMessageText(message) } };
    entry["id"] = static_cast<qint64>(message.id);
    if (!message.fileName.isEmpty())
        entry["fileName"] = message.fileName;
    if (message.line)
        entry["line"] = message.line;
    messages.append(entry);
    if (getMessageSeverity(message) == MessageSeverity::Error)
        status = "Failed";
    const auto type = missingBindingType(message.type);
    if (type && !message.text.isEmpty()
        && !missingBindings.contains({ *type, message.text }))
        missingBindings.append({ *type, message.text });
}

void InspectorSnapshot::finish()
{
    auto captured = QSet<MessageId>();
    for (const auto &call : std::as_const(calls))
        captured.unite(call.messageIds);
    const auto diagnostics = MessageList::getMessagesSnapshot();
    for (auto &call : calls) {
        if (call.status == "Skipped")
            continue;
        for (auto &use : call.effectiveBindings)
            if (call.usedBindings.contains(use.id))
                use.status = InspectedCall::BindingUse::Bound;
        for (const auto &message : diagnostics) {
            const auto shader = !message.fileName.isEmpty()
                && shaderFiles.value(call.programId()).contains(message.fileName);
            const auto local = call.messageIds.contains(message.id);
            if (!shader && !local && (captured.contains(message.id)
                    || (!message.callPath.isEmpty() && message.callPath != call.path)))
                continue;
            const auto binding = call.usedBindings.contains(message.itemId);
            if (local || shader || binding || message.itemId == call.callId
                || (message.itemId && message.itemId == call.programId())) {
                if (binding
                    && getMessageSeverity(message) == MessageSeverity::Error)
                    for (auto &use : call.effectiveBindings)
                        if (use.id == message.itemId)
                            use.status = InspectedCall::BindingUse::Invalid;
                call.addMessage(message);
            }
        }
        call.usedBindings.clear();
        call.messageIds.clear();
    }
    // Children follow their parents. Accumulate each invocation once, and
    // propagate missing measurements all the way to the session total.
    duration = 0.0;
    for (auto i = calls.size(); i > 0; --i) {
        const auto &call = calls.at(i - 1);
        if (call.status == "Skipped")
            continue;
        if (call.parentId && call.status == "Failed")
            calls[call.parentId - 1].status = "Failed";
        if (call.type == Call::CallType::Evaluate)
            continue;
        auto &total = call.parentId ? calls[call.parentId - 1].duration : duration;
        if (total && call.duration)
            *total += *call.duration;
        else
            total.reset();
    }
    bindingSources.clear();
    interfaces.clear();
    shaderFiles.clear();
    queries.clear();
}
