#include "RenderSessionBase.h"
#include "Inspector.h"
#include "message/MessageCapture.h"
#include "scripting/ScriptEngine.h"
#include <algorithm>
#include <QScopeGuard>

bool Bindings::useView(ItemId id, TextureBase &texture, TextureView &view,
    bool writable, MessageList &messages)
{
    if (!texture.resolveView(view)) {
        messages.insert(id, MessageType::InvalidTextureView);
        return false;
    }
    if (auto inspected = InspectedCall::current)
        inspected->textureViews.insert(id, view);
    for (const auto &access : accesses)
        if (access.texture == &texture && (writable || access.writable)
            && access.view.overlaps(view)) {
            // Different stages can refer to the same binding.
            if (id == access.id && view == access.view)
                return true;
            messages.insert(id, MessageType::OverlappingTextureViews);
            return false;
        }
    accesses.push_back({ &texture, view, writable, id });
    return true;
}

ItemId Bindings::findBindingId(const QString &name) const
{
    const auto find = [&](const auto &map) -> ItemId {
        const auto it = map.find(name);
        return it == map.end() ? 0 : it->second.bindingItemId;
    };
    if (const auto id = find(images))
        return id;
    if (const auto id = find(textures))
        return id;
    if (const auto id = find(samplers))
        return id;
    if (const auto id = find(buffers))
        return id;
    if (const auto id = find(accelerationStructures))
        return id;
    if (const auto id = find(subroutines))
        return id;
    const auto it = uniforms.constFind(name);
    return it == uniforms.cend() ? 0 : it->bindingItemId;
}

void Bindings::recordSource(ItemId id, InspectorSnapshot &inspector)
{
    // Inline loops can reapply a binding in the same scope.
    if (sources.removeOne(id))
        inspector.bindingSources.remove(id);
    sources.append(id);
}

struct RenderSessionBase::CommandBuilder::CallContext
{
    ResolvedCallResources defaults;
    ResolvedCallResources overrides;
    QString path;
};

UniformBinding RenderSessionBase::uniformBinding(ItemId id)
{
    const auto &binding = *mSessionModelCopy.findItem<Binding>(id);
    return { id, mScriptSession->engine().evaluateUniform(binding) };
}

void RenderSessionBase::CommandBuilder::addBindingOrSet(Commands &commands,
    const Binding &binding) const
{
    if (binding.bindingType != Binding::BindingType::BindingSet) {
        addBinding(commands, binding, binding.id);
        return;
    }
    const auto set = session.mBindingSets.value(binding.id);
    for (const auto *member : set.members)
        addBinding(commands, *member, 0);

    // The Inspector tracks the authored reference as the source of all members.
    commands.emplace_back([&session = session, id = binding.id](BindingState &state) {
        if (state.execution.skipped())
            return;
        auto &scope = state.scopes.top();
        if (const auto set = session.mBindingSets.constFind(id);
            set != session.mBindingSets.cend() && !set->invalid.empty()) {
            scope.invalidBindingSet = true;
            MessageCapture::recordFailure();
        }
        if (session.mInspector)
            scope.recordSource(id, *session.mInspector);
    });
}

void RenderSessionBase::CommandBuilder::addCall(Commands &commands,
    const Call &call, const CallContext &context) const
{
    const auto kind = getKind(call);
    const auto group = session.mCallGroups.value(call.id);

    // Keep defaults and explicit overrides separate across nested invocations.
    auto next = context;
    if (group)
        next.defaults.apply(*group, group->id);
    next.overrides.apply(call, call.id);
    auto invocation = Invocation{ call.id, next.defaults, context.path, { }, { }, { } };
    invocation.resources.apply(next.overrides);

    if (call.checked) {
        if (call.executeOn == Call::ExecuteOn::EveryEvaluation)
            session.mUsedItems += call.id;
        if (kind.usesBindings())
            for (const auto *child : call.items)
                if (auto binding = castItem<Binding>(child))
                    addBindingOrSet(invocation.bindings, *binding);

        if (group) {
            session.mUsedItems += group->id;
            next.path = context.path.isEmpty()
                ? session.mSessionModelCopy.getFullItemName(call.id)
                : context.path + QStringLiteral(" / ") + call.name;
            for (const auto *item : group->items)
                if (auto member = castItem<Call>(item))
                    addCall(invocation.members, *member, next);
        } else if (!kind.invoke && call.callType != Call::CallType::Evaluate) {
            invocation.executeLeaf = makeLeafCall(call, invocation);
        }
    }

    commands.emplace_back([&session = session,
                              invocation = std::move(invocation)](BindingState &state) {
        session.executeCall(invocation, state);
    });
}

namespace {
    bool omitGroup(const Group &group)
    {
        return group.iterations == QStringLiteral("0") && group.condition.isEmpty()
            && group.cacheKey.isEmpty();
    }
} // namespace

void RenderSessionBase::CommandBuilder::configureHistories(const ScopeItem &scope) const
{
    // Layout expressions can read historyLength before the first advance.
    // Include skipped passes, but only visit invoked CallGroups.
    auto lengths = std::map<ItemId, int>();
    auto visited = QSet<ItemId>();
    const auto collect = [&](auto &self, const Item &parent) -> void {
        for (const auto *item : parent.items) {
            if (const auto group = castItem<Group>(item)) {
                if (!omitGroup(*group))
                    self(self, *group);
                continue;
            }
            const auto call = castItem<Call>(item);
            if (!call || !call->checked)
                continue;
            if (call->callType == Call::CallType::AdvanceHistory) {
                const auto [it, inserted] = lengths.emplace(call->resourceId, call->historyLength);
                if (!inserted && it->second != call->historyLength)
                    it->second = 0;
            } else if (const auto group = session.mCallGroups.value(call->id);
                group && !visited.contains(group->id)) {
                visited.insert(group->id);
                self(self, *group);
            }
        }
    };
    collect(collect, scope);

    auto &histories = session.mProperties.histories;
    histories.clear();
    for (const auto &[id, length] : lengths)
        histories.emplace(id, length);
}

Commands RenderSessionBase::CommandBuilder::buildScope(const ScopeItem &scope) const
{
    auto commands = Commands{ };
    for (const auto *item : scope.items) {
        if (auto group = castItem<Group>(item)) {
            if (omitGroup(*group))
                continue;
            session.mUsedItems += group->id;
            auto body = buildScope(*group);
            if (body.empty() && group->condition.isEmpty() && group->cacheKey.isEmpty())
                continue;
            commands.emplace_back([&session = session, id = group->id,
                                      body = std::move(body),
                                      previous = QJsonValue()](BindingState &state) mutable {
                session.executeGroup(id, body, previous, state);
            });
        } else if (auto script = castItem<Script>(item)) {
            if (script->executeOn == Script::ExecuteOn::EveryEvaluation)
                session.mUsedItems += script->id;
        } else if (auto binding = castItem<Binding>(item)) {
            addBindingOrSet(commands, *binding);
        } else if (auto call = castItem<Call>(item)) {
            addCall(commands, *call, { });
        }
    }
    return commands;
}

namespace {
    void runCommands(const Commands &commands, BindingState &state)
    {
        for (const auto &command : commands)
            command(state);
    }
} // namespace

void RenderSessionBase::executeCommands(const Commands &commands) noexcept
{
    mScriptSession->engine().freezeResourceLayout();
    auto state = BindingState{ };
    state.scopes.push({ });
    runCommands(commands, state);
    Q_ASSERT(state.scopes.size() == 1);
    Q_ASSERT(!mInspector || (mInspector->parents.empty() && mInspector->iterations.isEmpty()));
    mScriptSession->engine().clearResourceLayout();
    mUsedItems += mScriptSession->engine().referencedItems();
    mMessages += mScriptSession->resetMessages();
}

CallExecution RenderSessionBase::checkCondition(const QString &condition, ItemId id)
{
    const auto failures = MessageCapture::failures();
    const auto value = mScriptSession->engine().evaluateCondition(condition, id);
    if (!value || failures != MessageCapture::failures())
        return { id, "ConditionError", condition };
    return { id, *value ? QString() : QStringLiteral("ConditionFalse"), condition };
}

void RenderSessionBase::executeGroup(ItemId id, const Commands &body,
    QJsonValue &previous, BindingState &state)
{
    const auto &group = *mSessionModelCopy.findItem<Group>(id);
    const auto guard = QScopedValueRollback(state.execution);
    if (!state.execution.skipped() && !group.condition.isEmpty())
        state.execution = checkCondition(group.condition, id);

    auto &engine = mScriptSession->engine();
    auto key = QJsonValue();
    auto inspectedKey = std::optional<QScopedValueRollback<QJsonObject>>();
    const auto failures = MessageCapture::failures();
    if (!state.execution.skipped() && !group.cacheKey.isEmpty()) {
        key = engine.evaluateCacheKey(group.cacheKey, id);
        if (failures != MessageCapture::failures())
            key = QJsonValue::Undefined;
        if (mInspector)
            inspectedKey.emplace(mInspector->cacheKey, QJsonObject{
                { "sourceId", id }, { "expression", group.cacheKey }, { "value", key } });
        if (key.isUndefined())
            state.execution = { id, "CacheKeyError", group.condition };
        else if (key == previous)
            state.execution = { id, "Cached", group.condition };
    }

    if (state.execution.skipped()) {
        // Show the skipped body once without entering the loop.
        if (mInspector)
            runCommands(body, state);
        return;
    }

    const auto count = std::min(1000, engine.evaluateInt(group.iterations, id));
    if (count <= 0)
        return;

    const auto outer = state.iteration;
    const auto setIteration = [&](int index) {
        state.iteration = index;
        engine.setGlobal(QStringLiteral("iteration"), QJSValue(std::max(0, index)));
        if (mInspector)
            mInspector->bindingSources.clear();
    };
    for (auto i = 0; i < count; ++i) {
        if (count > 1) {
            engine.pushUniformScope();
            setIteration(i);
            if (mInspector)
                mInspector->iterations.append(QJsonObject{ { "groupId", id }, { "index", i } });
        }
        if (!group.inlineScope)
            state.scopes.push({ });
        runCommands(body, state);
        if (!group.inlineScope)
            state.scopes.pop();
        if (count > 1) {
            if (mInspector)
                mInspector->iterations.removeLast();
            engine.popUniformScope(group.inlineScope ? &state.scopes.top() : nullptr);
        }
    }
    if (count > 1)
        setIteration(outer);

    // The pass may have overwritten the old result even if it failed.
    if (!group.cacheKey.isEmpty())
        previous = failures == MessageCapture::failures() ? key : QJsonValue();
}

void RenderSessionBase::executeCall(const Invocation &invocation, BindingState &state)
{
    const auto &call = *mSessionModelCopy.findItem<Call>(invocation.id);
    const auto kind = getKind(call);
    const auto capture = MessageCapture(mInspector != nullptr);
    const auto path = MessageList::scopedCallPath(invocation.path);
    const auto guard = QScopedValueRollback(state.execution);
    if (!state.execution.skipped()) {
        if (!call.checked)
            state.execution = { call.id, "Disabled" };
        else if (!shouldExecuteCall(call.executeOn, kind.sound, mEvaluationType,
                     mAudioChunkCount > 0))
            state.execution = { call.id, kind.sound ? "NoAudio" : "ExecuteOn" };
        else if (!call.condition.isEmpty())
            state.execution = checkCondition(call.condition, call.id);
    }

    auto inspected = mInspector ? &mInspector->append(mSessionModelCopy, call,
        invocation.resources, invocation.path, state.execution) : nullptr;
    // Appending descendants can relocate the parent.
    const auto finish = qScopeGuard([this, &capture, id = inspected ? inspected->id : 0] {
        if (id)
            mInspector->calls[id - 1].finish(capture);
    });

    if (state.execution.skipped()) {
        if (inspected && kind.invoke && call.checked)
            invokeCallGroup(invocation, state, inspected);
        return;
    }

    if (!invocation.bindings.empty()) {
        state.scopes.push({ });
        runCommands(invocation.bindings, state);
    }
    if (kind.usesBindings() && std::any_of(state.scopes.cbegin(), state.scopes.cend(),
            [](const Bindings &scope) { return scope.invalidBindingSet; }))
        MessageCapture::recordFailure();

    if (kind.invoke)
        invokeCallGroup(invocation, state, inspected);
    else if (call.callType == Call::CallType::Evaluate)
        mScriptSession->engine().evaluateStatements(call.code, call.id);
    else
        invocation.executeLeaf(call, state, inspected);

    if (!invocation.bindings.empty())
        state.scopes.pop();
}

void RenderSessionBase::invokeCallGroup(const Invocation &invocation,
    BindingState &state, InspectedCall *inspected)
{
    if (!state.execution.skipped()) {
        if (inspected)
            prepareBindings(state, inspected);
        if (!mCallGroups.contains(invocation.id)) {
            mMessages.insert(invocation.id, MessageType::InvalidCallGroup);
            return;
        }
    }
    const auto parentId = inspected ? inspected->id : 0;
    if (parentId)
        mInspector->parents.append(parentId);
    runCommands(invocation.members, state);
    if (parentId)
        mInspector->parents.removeLast();
}

Bindings RenderSessionBase::prepareBindings(const BindingState &state,
    InspectedCall *inspected) const
{
    auto merged = Bindings{ };
    for (const Bindings &scope : state.scopes) {
        merged.invalidBindings.unite(scope.invalidBindings);
        merged.uniforms.insert(scope.uniforms);
        for (const auto &[name, binding] : scope.textures)
            merged.textures[name] = binding;
        for (const auto &[name, binding] : scope.samplers)
            merged.samplers[name] = binding;
        for (const auto &[name, binding] : scope.images)
            if (binding.texture)
                merged.images[name] = binding;
        for (const auto &[name, binding] : scope.buffers)
            if (binding.buffer)
                merged.buffers[name] = binding;
        for (const auto &[name, binding] : scope.subroutines)
            merged.subroutines[name] = binding;
        for (const auto &[name, binding] : scope.accelerationStructures)
            if (binding.accelerationStructure)
                merged.accelerationStructures[name] = binding;
    }
    if (inspected)
        mInspector->captureBindings(*inspected, mSessionModelCopy, state.scopes, merged,
            mBindingSets, mScriptSession->engine());
    return merged;
}
