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

    QList<InspectedBinding> captureSource(const Binding &source,
        const ScriptEngine &engine, const ResolvedBindingSet &set)
    {
        auto result = QList<InspectedBinding>{};
        const auto add = [&](const Binding &binding) {
            auto &entry = result.emplaceBack(captureBinding(binding, engine));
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
            std::reverse(result.begin(), result.end());
            for (const auto invalid : set.invalid)
                add(*invalid);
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
    const CallExecution &execution)
{
    auto &result = calls.emplaceBack();
    result.id = static_cast<int>(calls.size());
    result.callId = call.id;
    result.name = call.name;
    result.path = path;
    result.captureProperties(model, call, resources);
    result.execution = execution;
    result.status = execution.skipped() ? "Skipped" : "Executed";
    if (execution.skipReason == "ConditionError" && execution.sourceId == call.id)
        result.status = "Failed";
    if (!execution.skipped() && result.kind.invoke)
        result.duration = 0.0;
    if (!parents.empty()) {
        result.parentId = parents.back();
        auto &parent = calls[result.parentId - 1];
        parent.children.append(result.id);
        result.invocations = parent.invocations;
        result.invocations.append(parent.callId);
    }
    result.iterations = iterations;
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
    auto result = QJsonObject();
    if (execution.skipped())
        result["skipReason"] = property(execution.sourceId, execution.skipReason);
    if (!execution.condition.isEmpty()) {
        auto entry = QJsonObject{ { "sourceId", execution.sourceId },
            { "expression", execution.condition } };
        if (execution.skipReason != "ConditionError")
            entry["value"] = !execution.skipped();
        result["condition"] = entry;
    }
    if (type == Call::CallType::Evaluate) {
        result["code"] = property(callId, code);
        return result;
    }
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
    if (type == Type::Image || desc.descriptor_type == SPV_REFLECT_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
        variable.storage = true;
        variable.access = (desc.decoration_flags & SPV_REFLECT_DECORATION_NON_WRITABLE)
            ? ResourceAccess::Read
            : (desc.decoration_flags & SPV_REFLECT_DECORATION_NON_READABLE)
            ? ResourceAccess::Write : ResourceAccess::ReadWrite;
    }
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
            call.bindingSources.append(*it);
            if (const auto set = resolvedSets.constFind(id);
                set != resolvedSets.cend() && !set->invalid.empty() && call.status != "Skipped")
                call.status = "Failed";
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

void InspectedResource::capture(const TextureBase &texture)
{
    target = enumName(texture.target());
    format = enumName(texture.format());
    width = texture.width();
    height = texture.height();
    depth = texture.depth();
    layers = texture.layers();
    levels = texture.levels();
    samples = texture.samples();
    if (!texture.data().isNull())
        byteSize = qint64(texture.data().getDataSize()) * samples;
}

void InspectedResource::capture(const BufferBase &buffer)
{
    byteSize = buffer.size();
}

QJsonArray InspectedResource::accessList() const
{
    static const char *const modes[] = { "Read", "Write", "ReadWrite", "Swap" };
    auto result = QJsonArray();
    for (const auto &a : accesses) {
        auto entry = QJsonObject{ { "invocationId", a.invocationId },
            { "access", modes[a.access] }, { "usage", a.usage }, { "sourceId", a.sourceId } };
        if (a.otherResourceId)
            entry["otherResourceId"] = a.otherResourceId;
        if (!target.isEmpty()) {
            entry["baseLevel"] = a.view.baseLevel;
            entry["levelCount"] = a.view.levelCount;
            entry["baseLayer"] = a.view.baseLayer;
            entry["layerCount"] = a.view.layerCount;
        } else {
            entry["offset"] = a.offset;
            entry["size"] = a.size;
        }
        result.append(entry);
    }
    return result;
}

namespace {
    using Access = ResourceAccess;

    template <typename Resource>
    void captureTransfer(const InspectedCall &call, Resource resource)
    {
        using C = Call::CallType;
        const auto texture = call.type == C::ClearTexture || call.type == C::GenerateMipmaps
            || call.type == C::CopyTexture || call.type == C::SwapTextures;
        const auto id = texture ? call.textureId : call.bufferId;
        if (!id)
            return;
        auto &dest = resource(id);
        auto view = TextureView{ 0, 1, 0, dest.layers };
        if (call.type == C::GenerateMipmaps) {
            if (dest.levels > 1) {
                dest.accesses.append({ call.id, Access::Read, "GenerateMipmaps", call.callId, 0, view });
                view.baseLevel = 1;
                view.levelCount = dest.levels - 1;
                dest.accesses.append({ call.id, Access::Write, "GenerateMipmaps", call.callId, 0, view });
            }
        } else if (call.type == C::ClearTexture || call.type == C::ClearBuffer) {
            dest.accesses.append({ call.id, Access::Write, "Clear", call.callId, 0, view, 0, dest.byteSize });
        } else if (const auto other = texture ? call.fromTextureId : call.fromBufferId) {
            auto &source = resource(other);
            const auto swap = call.type == C::SwapTextures || call.type == C::SwapBuffers;
            const auto usage = swap ? "Swap" : "Copy";
            view.levelCount = std::min(dest.levels, source.levels);
            const auto size = std::min(dest.byteSize, source.byteSize);
            source.accesses.append({ call.id, swap ? Access::Swap : Access::Read,
                usage, call.callId, id, view, 0, size });
            dest.accesses.append({ call.id, swap ? Access::Swap : Access::Write,
                usage, call.callId, other, view, 0, size });
        }
    }

    std::pair<Access::Mode, bool> bindingAccess(const InspectedCall &call,
        Type type, const QString &name)
    {
        const auto variables = call.variables.constFind({ type, name });
        auto mode = Access::ReadWrite;
        auto storage = false;
        if (variables != call.variables.cend() && !variables->empty()) {
            mode = variables->first().access;
            for (const auto &v : *variables) {
                storage |= v.storage;
                if (mode != v.access)
                    mode = Access::ReadWrite;
            }
        }
        return { mode, storage };
    }

    Access::Mode attachmentAccess(const Attachment &a, TextureKind kind)
    {
        if (kind.color) {
            const auto target = castItem<Target>(a.parent);
            return isBlendingEnabled(a) || target->logicOperation != Target::LogicOperation::NoLogicOperation
                ? Access::ReadWrite : Access::Write;
        }
        using Op = Attachment::StencilOperation;
        const auto stencilWrite = kind.stencil
            && ((a.stencilFrontWriteMask && (a.stencilFrontFailOp != Op::Keep
                    || a.stencilFrontDepthFailOp != Op::Keep || a.stencilFrontDepthPassOp != Op::Keep))
                || (a.stencilBackWriteMask && (a.stencilBackFailOp != Op::Keep
                    || a.stencilBackDepthFailOp != Op::Keep || a.stencilBackDepthPassOp != Op::Keep)));
        return (kind.depth && a.depthWrite) || stencilWrite ? Access::ReadWrite : Access::Read;
    }

    qint64 parameterValue(const InspectedCall &call, CallParameter id, int fallback = 0)
    {
        for (const auto &p : call.parameters)
            if (p.id == id && p.value)
                return static_cast<qint64>(*p.value);
        return fallback;
    }
} // namespace

void InspectorSnapshot::captureAccesses(const InspectedCall &call, const SessionModel &model,
    const Bindings *bindings, const EvaluatedProperties &properties,
    const QSet<ItemId> &usedItems,
    const std::function<void(InspectedResource &)> &capture)
{
    const auto resource = [&](ItemId id) -> InspectedResource & {
        auto [it, inserted] = resources.try_emplace(id);
        auto &r = it->second;
        if (inserted) {
            r.itemId = id;
            if (auto item = model.findItem(id))
                r.name = item->name;
            capture(r);
        }
        return r;
    };

    if (!call.kind.usesBindings())
        return captureTransfer(call, resource);

    if (!bindings)
        return;

    // The pipeline owns the merged bindings. Only count views it actually used.
    for (const auto &[name, b] : bindings->textures)
        if (auto view = call.textureViews.constFind(b.bindingItemId); view != call.textureViews.cend())
            resource(b.texture->itemId()).accesses.append(
                { call.id, Access::Read, "Texture", b.bindingItemId, 0, *view });
    for (const auto &[name, b] : bindings->images) {
        const auto view = call.textureViews.constFind(b.bindingItemId);
        if (view == call.textureViews.cend())
            continue;
        auto &r = resource(b.texture->itemId());
        const auto mode = bindingAccess(call, Type::Image, name).first;
        auto access = Access{ call.id, mode, "Image", b.bindingItemId, 0, *view };
        if (b.texture->target() == Texture::Target::TargetBuffer)
            access.size = r.byteSize;
        r.accesses.append(access);
    }
    for (const auto &[name, b] : bindings->buffers) {
        if (!call.usedBindings.contains(b.bindingItemId) || !b.buffer->itemId())
            continue;
        const auto [mode, storage] = bindingAccess(call, Type::Buffer, name);
        const auto [offset, size] = b.range();
        resource(b.buffer->itemId()).accesses.append({ call.id, mode,
            storage ? "StorageBuffer" : "UniformBuffer", b.bindingItemId, 0, {}, offset, size });
    }

    const auto blockAccess = [&](const Block &block, Access access) {
        const auto layout = properties.blocks.value(block.id);
        access.offset = std::max(0, layout.offset);
        access.size = qint64(std::max(0, layout.rowCount)) * getBlockStride(block);
        resource(block.parent->id).accesses.append(access);
    };

    const auto &ids = call.resources.values;
    if (call.kind.draw) {
        if (auto target = model.findItem<Target>(ids.targetId))
            for (auto item : target->items) {
                const auto a = castItem<Attachment>(item);
                const auto view = call.textureViews.constFind(item->id);
                if (!a || view == call.textureViews.cend())
                    continue;
                if (auto texture = model.findItem<Texture>(a->textureId)) {
                    const auto kind = getKind(*texture);
                    if (kind.color && !a->colorWriteMask)
                        continue;
                    resource(texture->id).accesses.append({ call.id, attachmentAccess(*a, kind),
                        kind.color ? "ColorAttachment" : "DepthStencilAttachment", a->id, 0, *view });
                }
            }
        if (auto stream = model.findItem<Stream>(ids.vertexStreamId))
            for (auto item : stream->items)
                if (auto a = castItem<Attribute>(item); a && usedItems.contains(a->id))
                    if (auto field = model.findItem<Field>(a->fieldId))
                        blockAccess(*castItem<Block>(field->parent),
                            { call.id, Access::Read, "VertexBuffer", a->id });
        if (call.kind.indexed)
            if (auto block = model.findItem<Block>(ids.indexBufferBlockId)) {
                auto access = Access{ call.id, Access::Read, "IndexBuffer", block->id };
                if (call.kind.indirect)
                    blockAccess(*block, access);
                else {
                    // A row may hold several indices. Draw offsets count indices.
                    const auto indexSize = IndexLayout::elementSize(*block);
                    access.offset = std::max(0, properties.blocks.value(block->id).offset)
                        + parameterValue(call, CallParameter::First) * indexSize;
                    access.size = parameterValue(call, CallParameter::Count) * indexSize;
                    resource(block->parent->id).accesses.append(access);
                }
            }
    }
    if (call.kind.indirect)
        if (auto block = model.findItem<Block>(call.indirectBufferBlockId)) {
            auto access = Access{ call.id, Access::Read, "IndirectBuffer", block->id };
            access.offset = std::max(0, properties.blocks.value(block->id).offset);
            access.size = parameterValue(call, CallParameter::DrawCount, 1) * getIndirectCommandSize(call.type);
            resource(block->parent->id).accesses.append(access);
        }
}

void InspectorSnapshot::finish()
{
    auto captured = QSet<MessageId>();
    for (const auto &call : std::as_const(calls))
        captured.unite(call.messageIds);
    // Only errors and missing uniforms affect the status of a call or binding.
    const auto messages = MessageList::getMessagesSnapshot();
    auto diagnostics = QList<const Message *>();
    for (const auto &message : messages)
        if (message.type == MessageType::UniformNotSet
            || getMessageSeverity(message) == MessageSeverity::Error)
            diagnostics.append(&message);
    for (auto &call : calls) {
        if (call.status == "Skipped")
            continue;
        for (auto &use : call.effectiveBindings)
            if (call.usedBindings.contains(use.id))
                use.status = InspectedCall::BindingUse::Bound;
        for (const auto diagnostic : diagnostics) {
            const auto &message = *diagnostic;
            const auto local = call.messageIds.contains(message.id);
            if (!local && (captured.contains(message.id)
                    || (!message.callPath.isEmpty() && message.callPath != call.path)))
                continue;
            const auto binding = call.usedBindings.contains(message.itemId);
            if (!local && !binding && message.itemId != call.callId
                && (!message.itemId || message.itemId != call.programId()))
                continue;
            if (getMessageSeverity(message) == MessageSeverity::Error) {
                call.status = "Failed";
                if (binding)
                    for (auto &use : call.effectiveBindings)
                        if (use.id == message.itemId)
                            use.status = InspectedCall::BindingUse::Invalid;
            }
            if (auto type = missingBindingType(message.type); type && !message.text.isEmpty()
                && !call.missingBindings.contains({ *type, message.text }))
                call.missingBindings.append({ *type, message.text });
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
        if (call.type == Call::CallType::Evaluate || call.execution.skipped())
            continue;
        auto &total = call.parentId ? calls[call.parentId - 1].duration : duration;
        if (total && call.duration)
            *total += *call.duration;
        else
            total.reset();
    }
    // Diagnostics can change a Call's status after its resources were bound.
    for (auto &[id, resource] : resources)
        resource.accesses.removeIf([&](const ResourceAccess &access) {
            return calls.at(access.invocationId - 1).status != "Executed";
        });
    std::erase_if(resources, [](const auto &entry) { return entry.second.accesses.empty(); });
    bindingSources.clear();
    interfaces.clear();
    queries.clear();
}
