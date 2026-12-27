#include "RenderSessionBase.h"
#include "Inspector.h"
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

void Bindings::recordSource(ItemId id)
{
    // Inline loops can reapply a binding in the same scope.
    sources.removeOne(id);
    sources.append(id);
}

struct RenderSessionBase::CommandBuilder::CallContext
{
    ResolvedCallResources defaults;
    ResolvedCallResources overrides;
    QString path;
    Call::ExecuteOn gate{ Call::ExecuteOn::EveryEvaluation };
};

void RenderSessionBase::CommandBuilder::addBindingOrSet(Commands &commands,
    const Binding &binding) const
{
    if (binding.bindingType != Binding::BindingType::BindingSet) {
        addBinding(commands, binding, binding.id);
        return;
    }
    const auto set = session.mBindingSets.value(binding.id);
    // Resource commands retain their backend-specific setup. Uniforms share
    // one map across references, but each reference has its own provenance.
    auto hasUniforms = false;
    for (auto member : set.members) {
        if (member->bindingType == Binding::BindingType::Uniform)
            hasUniforms = true;
        else
            addBinding(commands, *member, 0);
    }
    commands.emplace_back([&session = session, id = binding.id,
                              setId = hasUniforms ? binding.bindingSetId : 0](
                              BindingState &state) {
        auto &scope = state.scopes.top();
        if (session.mInspector)
            scope.recordSource(id);
        if (!setId)
            return;

        auto &uniforms = state.preparedUniforms[setId];
        if (uniforms.isEmpty()) {
            const auto resolved = session.mBindingSets.value(id);
            for (const auto *member : resolved.members)
                if (member->bindingType == Binding::BindingType::Uniform)
                    uniforms.insert(member->name, UniformBinding{ member->id,
                        session.mBindingValues.value(member->id) });
        }
        scope.uniforms.insert(uniforms);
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
    // ExecuteOn is ordered from the most restrictive to the least. A leaf
    // checks its own condition separately because ComputeSound is audio-driven.
    if (kind.executeGroup)
        next.gate = std::min(context.gate, call.executeOn);
    auto invocation = Invocation{ call.id, next.defaults, context.path, next.gate };
    invocation.resources.apply(next.overrides);

    if (!call.checked) {
        commands.emplace_back([&session = session, invocation](BindingState &) {
            session.inspectCall(invocation, false);
        });
        return;
    }
    if (call.executeOn == Call::ExecuteOn::EveryEvaluation)
        session.mUsedItems += call.id;

    const auto localBindings = !call.items.empty() && kind.usesBindings();
    if (localBindings) {
        commands.emplace_back([](BindingState &state) { state.scopes.push({ }); });
        for (const auto *child : call.items)
            if (auto binding = castItem<Binding>(child))
                addBindingOrSet(commands, *binding);
    }

    if (!kind.executeGroup) {
        commands.push_back(makeLeafCall(call, invocation));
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
        commands.emplace_back([&session = session, invocation,
                                  valid = group != nullptr,
                                  members = std::move(members)](BindingState &state) {
            session.executeCallGroup(invocation, members, valid, state);
        });
    }

    if (localBindings)
        commands.emplace_back([](BindingState &state) { state.scopes.pop(); });
}

Commands RenderSessionBase::CommandBuilder::buildScope(const ScopeItem &scope) const
{
    auto commands = Commands{ };
    for (const auto *item : scope.items) {
        if (auto group = castItem<Group>(item)) {
            auto &engine = session.mScriptSession->engine();
            const auto count = std::min(1000,
                engine.evaluateInt(group->iterations, group->id));
            if (count <= 0)
                continue;
            session.mUsedItems += group->id;
            auto body = buildScope(*group);
            if (body.empty())
                continue;
            commands.emplace_back([&session = session, id = group->id, count,
                                      scoped = !group->inlineScope,
                                      body = std::move(body)](BindingState &state) {
                const auto track = session.mInspector && count > 1;
                for (auto i = 0; i < count; ++i) {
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
                }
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
    auto state = BindingState{ };
    state.scopes.push({ });
    for (const auto &command : commands)
        command(state);
    Q_ASSERT(state.scopes.size() == 1);
    Q_ASSERT(!mInspector || (mInspector->parents.empty() && mInspector->iterations.isEmpty()));
    mMessages += mScriptSession->resetMessages();
}

void RenderSessionBase::executeCallGroup(const Invocation &invocation,
    const Commands &members, bool valid, BindingState &state)
{
    const auto scheduled = shouldExecute(invocation.gate, mEvaluationType);
    auto inspected = inspectCall(invocation, scheduled);
    if (inspected)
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
    if (!scheduled && !parentId)
        return;
    if (parentId)
        mInspector->parents.append(parentId);
    for (const auto &command : members)
        command(state);
    if (parentId)
        mInspector->parents.removeLast();
}

InspectedCall *RenderSessionBase::inspectCall(const Invocation &invocation,
    bool scheduled)
{
    if (!mInspector)
        return nullptr;
    const auto item = mSessionModelCopy.findItem<Call>(invocation.id);
    if (!item)
        return nullptr;
    return &mInspector->append(mSessionModelCopy, *item, invocation.resources,
        invocation.path, scheduled);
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
    merged.evaluatedUniformValues = mBindingValues;
    if (inspected)
        mInspector->captureBindings(*inspected, mSessionModelCopy, state.scopes, merged,
            mBindingSets);
    return merged;
}
