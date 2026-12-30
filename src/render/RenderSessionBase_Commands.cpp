#include "RenderSessionBase.h"
#include "Inspector.h"
#include "message/MessageCapture.h"
#include "scripting/ScriptEngine.h"
#include <algorithm>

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
        if (session.mInspector && !state.execution.skipped())
            state.scopes.top().recordSource(id, *session.mInspector);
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
    auto invocation = Invocation{ call.id, next.defaults, context.path };
    invocation.resources.apply(next.overrides);

    if (!call.checked) {
        commands.emplace_back([&session = session, invocation](BindingState &state) {
            session.inspectCall(invocation, state.execution.skipped()
                ? state.execution : CallExecution{ invocation.id, "Disabled" });
        });
        return;
    }
    if (call.executeOn == Call::ExecuteOn::EveryEvaluation)
        session.mUsedItems += call.id;

    auto local = Commands{ };
    if (kind.usesBindings())
        for (const auto *child : call.items)
            if (auto binding = castItem<Binding>(child))
                addBindingOrSet(local, *binding);

    auto execute = CallCommand{ };
    if (call.callType == Call::CallType::Evaluate) {
        execute = [&session = session, code = call.code](const Invocation &invocation,
                      BindingState &, InspectedCall *inspected) {
            const auto capture = MessageCapture(inspected ? &inspected->messageIds : nullptr);
            const auto path = MessageList::scopedCallPath(invocation.path);
            session.mScriptSession->engine().evaluateStatements(code, invocation.id);
        };
    } else if (!kind.invoke) {
        execute = makeLeafCall(call, invocation);
    } else {
        auto members = Commands{ };
        if (group) {
            session.mUsedItems += group->id;
            next.path = context.path.isEmpty()
                ? session.mSessionModelCopy.getFullItemName(call.id)
                : context.path + QStringLiteral(" / ") + call.name;
            for (const auto *item : group->items)
                if (auto member = castItem<Call>(item))
                    addCall(members, *member, next);
        }
        execute = [&session = session, valid = group != nullptr,
                      members = std::move(members)](const Invocation &invocation,
                      BindingState &state, InspectedCall *inspected) {
            session.invokeCallGroup(invocation, members, valid, state, inspected);
        };
    }

    commands.emplace_back([&session = session, invocation, executeOn = call.executeOn,
                              condition = call.condition, sound = kind.sound,
                              invoke = kind.invoke, local = std::move(local),
                              execute = std::move(execute)](BindingState &state) {
        auto execution = state.execution;
        auto messages = QSet<MessageId>();
        if (!execution.skipped()) {
            if (!shouldExecuteCall(executeOn, sound, session.mEvaluationType,
                    session.mAudioChunkCount > 0))
                execution = { invocation.id, sound ? "NoAudio" : "ExecuteOn" };
            else if (!condition.isEmpty()) {
                const auto capture = MessageCapture(session.mInspector ? &messages : nullptr);
                const auto path = MessageList::scopedCallPath(invocation.path);
                execution = session.checkCondition(condition, invocation.id);
            }
        }
        auto inspected = session.inspectCall(invocation, execution);
        if (inspected)
            inspected->messageIds = std::move(messages);
        // Only walk skipped Invokes to describe their descendants in the Inspector.
        if (execution.skipped() && !(invoke && inspected))
            return;

        const auto guard = QScopedValueRollback(state.execution, execution);
        const auto scoped = !local.empty() && !execution.skipped();
        if (scoped) {
            state.scopes.push({ });
            for (const auto &command : local)
                command(state);
        }
        execute(invocation, state, inspected);
        if (scoped)
            state.scopes.pop();
    });
}

Commands RenderSessionBase::CommandBuilder::buildScope(const ScopeItem &scope) const
{
    auto commands = Commands{ };
    for (const auto *item : scope.items) {
        if (auto group = castItem<Group>(item)) {
            if (group->iterations == QStringLiteral("0") && group->condition.isEmpty())
                continue;
            session.mUsedItems += group->id;
            auto body = buildScope(*group);
            if (body.empty() && group->condition.isEmpty())
                continue;
            commands.emplace_back([&session = session, id = group->id,
                                      condition = group->condition, iterations = group->iterations,
                                      scoped = !group->inlineScope,
                                      body = std::move(body)](BindingState &state) {
                const auto guard = QScopedValueRollback(state.execution);
                if (!state.execution.skipped() && !condition.isEmpty())
                    state.execution = session.checkCondition(condition, id);
                if (state.execution.skipped()) {
                    // Show the skipped body once without entering the loop.
                    if (session.mInspector)
                        for (const auto &command : body)
                            command(state);
                    return;
                }
                auto &engine = session.mScriptSession->engine();
                const auto count = std::min(1000, engine.evaluateInt(iterations, id));
                const auto track = session.mInspector && count > 1;
                const auto outer = state.iteration;
                const auto setIteration = [&](int index) {
                    state.iteration = index;
                    engine.setGlobal(QStringLiteral("iteration"), QJSValue(std::max(0, index)));
                    if (session.mInspector)
                        session.mInspector->bindingSources.clear();
                };
                for (auto i = 0; i < count; ++i) {
                    if (count > 1) {
                        engine.pushUniformScope();
                        setIteration(i);
                    }
                    if (track)
                        session.mInspector->iterations.append(QJsonObject{
                            { "groupId", id }, { "index", i } });
                    if (scoped)
                        state.scopes.push({ });
                    for (const auto &command : body)
                        command(state);
                    if (scoped)
                        state.scopes.pop();
                    if (track)
                        session.mInspector->iterations.removeLast();
                    if (count > 1)
                        engine.popUniformScope(scoped ? nullptr : &state.scopes.top());
                }
                if (count > 1)
                    setIteration(outer);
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

void RenderSessionBase::executeCommands(const Commands &commands) noexcept
{
    mScriptSession->engine().freezeResourceLayout();
    auto state = BindingState{ };
    state.scopes.push({ });
    for (const auto &command : commands)
        command(state);
    Q_ASSERT(state.scopes.size() == 1);
    Q_ASSERT(!mInspector || (mInspector->parents.empty() && mInspector->iterations.isEmpty()));
    mScriptSession->engine().clearResourceLayout();
    mUsedItems += mScriptSession->engine().referencedItems();
    mMessages += mScriptSession->resetMessages();
}

CallExecution RenderSessionBase::checkCondition(const QString &condition, ItemId id)
{
    const auto value = mScriptSession->engine().evaluateCondition(condition, id);
    if (!value)
        return { id, "ConditionError", condition };
    return { id, *value ? QString() : QStringLiteral("ConditionFalse"), condition };
}

void RenderSessionBase::invokeCallGroup(const Invocation &invocation,
    const Commands &members, bool valid, BindingState &state, InspectedCall *inspected)
{
    const auto scheduled = !state.execution.skipped();
    if (inspected && scheduled)
        prepareBindings(state, inspected);
    if (!valid) {
        if (scheduled) {
            const auto path = MessageList::scopedCallPath(invocation.path);
            mMessages.insert(invocation.id, MessageType::InvalidCallGroup);
        }
        return;
    }

    // Skipped descendants still appear in the Inspector. Appending them can
    // relocate the parent, so retain only its ID across member commands.
    const auto parentId = inspected ? inspected->id : 0;
    if (parentId)
        mInspector->parents.append(parentId);
    for (const auto &command : members)
        command(state);
    if (parentId)
        mInspector->parents.removeLast();
}

InspectedCall *RenderSessionBase::inspectCall(const Invocation &invocation,
    const CallExecution &execution)
{
    if (!mInspector)
        return nullptr;
    const auto item = mSessionModelCopy.findItem<Call>(invocation.id);
    if (!item)
        return nullptr;
    return &mInspector->append(mSessionModelCopy, *item, invocation.resources,
        invocation.path, execution);
}

Bindings RenderSessionBase::prepareBindings(const BindingState &state,
    InspectedCall *inspected) const
{
    auto merged = Bindings{ };
    for (const Bindings &scope : state.scopes) {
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
