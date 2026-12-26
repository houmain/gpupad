#include "CallPlan.h"
#include "message/MessageList.h"
#include "session/SessionModel.h"

namespace {
    // Lookups only contain earlier definitions. An inline group exports its
    // contents to the first enclosing non-inline scope.
    bool visibleFrom(const Item *definition, const Item &reference)
    {
        if (!definition || definition == reference.parent)
            return false;
        auto scope = definition->parent;
        while (auto group = castItem<Group>(scope)) {
            if (!group->inlineScope)
                break;
            scope = group->parent;
        }
        for (auto parent = reference.parent; parent; parent = parent->parent)
            if (parent == scope)
                return true;
        return false;
    }

    class BindingSetResolver
    {
    public:
        BindingSetResolver(QSet<ItemId> &usedItems, MessageList &messages)
            : mUsedItems(usedItems), mMessages(messages)
        {
        }

        // Register definitions and references in tree order. Only an earlier,
        // visible set can be a target, so the resulting graph is acyclic.
        void add(const BindingSet &set) { mSets.insert(set.id, &set); }

        void add(const Binding &reference)
        {
            const auto set = mSets.value(reference.bindingSetId);
            if (visibleFrom(set, reference))
                mTargets.insert(reference.id, set);
        }

        ResolvedBindingSet resolve(const Binding &reference, bool active,
            QList<const Binding *> &uniforms)
        {
            auto result = ResolvedBindingSet{};
            const auto target = lookup(reference, active, result);
            if (!target)
                return result;
            if (auto it = mResolved.constFind(target->id); it != mResolved.cend())
                return it.value();

            // Walk backwards. Earlier uses of a shared subset are entirely
            // overridden by its last use. Keep the winning reference path.
            auto pending = target->items;
            while (!pending.empty()) {
                const auto member = castItem<Binding>(pending.takeLast());
                if (!member)
                    continue;
                if (member->bindingType != Binding::BindingType::BindingSet) {
                    result.members.prepend(member);
                } else if (auto set = lookup(*member, active, result);
                           set && !result.parents.contains(set->id)) {
                    result.parents.insert(set->id, member);
                    pending.append(set->items);
                }
            }
            // A skipped reference needs the members for queue construction,
            // but must not suppress validation of a later active reference.
            if (active) {
                for (const auto *member : std::as_const(result.members))
                    if (member->bindingType == Binding::BindingType::Uniform)
                        uniforms.append(member);
                mResolved.insert(target->id, result);
            }
            return result;
        }

    private:
        const BindingSet *lookup(const Binding &reference, bool active,
            ResolvedBindingSet &result)
        {
            const auto set = mTargets.value(reference.id);
            if (!active)
                return set;
            mUsedItems += reference.id;
            if (set) {
                mUsedItems += set->id;
            } else {
                auto &id = mErrors[reference.id];
                if (!id) {
                    auto message = MessageList::makeMessage(reference.id,
                        MessageType::InvalidBindingSet, {}, {}, 0);
                    id = message->id;
                    mMessages.insert(std::move(message));
                }
                result.invalid.append({ &reference, id });
            }
            return set;
        }

        QSet<ItemId> &mUsedItems;
        MessageList &mMessages;
        QHash<ItemId, const BindingSet *> mSets;
        QHash<ItemId, const BindingSet *> mTargets;
        QHash<ItemId, ResolvedBindingSet> mResolved;
        QHash<ItemId, MessageId> mErrors;
    };

    struct ReachableCalls
    {
        QHash<ItemId, const CallGroup *> targets;
        QSet<ItemId> active;
        QSet<ItemId> shaderTables;
        bool audio{ };
    };

    ReachableCalls findReachableCalls(const SessionModel &model,
        EvaluationType evaluation, bool audio)
    {
        auto plan = ReachableCalls{ };
        auto groups = QHash<ItemId, const CallGroup *>();
        auto calls = QList<const Call *>();
        model.forEachItem([&](const Item &item) {
            if (auto group = castItem<CallGroup>(item))
                groups.insert(group->id, group);
            if (auto call = castItem<Call>(item)) {
                if (call->checked)
                    calls.append(call);
                if (call->callType == Call::CallType::ExecuteCallGroup) {
                    const auto group = groups.value(call->callGroupId);
                    if (visibleFrom(group, *call))
                        plan.targets.insert(call->id, group);
                }
            }
        });

        // A group can only be invoked from later in the tree. Visiting calls
        // backwards determines reachability without expanding repeated draws.
        auto invoked = QSet<ItemId>();
        while (!calls.empty()) {
            const auto call = calls.takeLast();
            if (auto group = castItem<CallGroup>(call->parent);
                group && !invoked.contains(group->id))
                continue;
            const auto kind = getKind(*call);
            if (!shouldExecuteCall(call->executeOn, kind.sound, evaluation, audio))
                continue;
            if (kind.executeGroup) {
                const auto group = plan.targets.value(call->id);
                if (!group)
                    continue;
                invoked.insert(group->id);
            }
            plan.active.insert(call->id);
            if (kind.trace)
                plan.shaderTables.insert(call->shaderTableId);
            plan.audio |= kind.sound;
        }
        return plan;
    }
} // namespace

bool shouldExecuteCall(Call::ExecuteOn executeOn, bool sound,
    EvaluationType evaluation, bool audio)
{
    return sound ? audio : shouldExecute(executeOn, evaluation);
}

bool hasSoundCalls(const SessionModel &model, EvaluationType evaluation)
{
    auto sound = false;
    model.forEachItem<Call>([&](const Call &call) {
        sound |= call.checked && getKind(call).sound;
    });
    return sound && findReachableCalls(model, evaluation, true).audio;
}

CallPlan planCalls(const SessionModel &model, EvaluationType evaluation,
    bool audio, QSet<ItemId> &usedItems, MessageList &messages)
{
    auto reachable = findReachableCalls(model, evaluation, audio);
    auto plan = CallPlan{ };
    plan.groups = std::move(reachable.targets);

    auto resolver = BindingSetResolver(usedItems, messages);
    auto recordBindings = QList<const Binding *>();
    model.forEachItem([&](const Item &item) {
        if (auto set = castItem<BindingSet>(item)) {
            resolver.add(*set);
            return;
        }
        const auto binding = castItem<Binding>(item);
        if (!binding)
            return;

        const auto uniform = binding->bindingType == Binding::BindingType::Uniform;
        if (auto record = castItem<Record>(binding->parent)) {
            if (uniform && reachable.shaderTables.contains(record->parent->id))
                recordBindings.append(binding);
            return;
        }

        const auto call = castItem<Call>(binding->parent);
        if (call && (!call->checked || !getKind(*call).usesBindings()))
            return;
        const auto active = !call || reachable.active.contains(call->id);
        if (uniform && call && active)
            plan.uniforms.append(binding);

        if (binding->bindingType != Binding::BindingType::BindingSet)
            return;
        resolver.add(*binding);
        if (castItem<BindingSet>(binding->parent))
            return;

        // Earlier sets are complete by the time we encounter a reference.
        plan.bindingSets.insert(binding->id,
            resolver.resolve(*binding, active, plan.uniforms));
    });

    // Record expressions run after the call and binding set expressions.
    plan.uniforms.append(recordBindings);
    return plan;
}
