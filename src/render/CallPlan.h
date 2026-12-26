#pragma once

#include "message/Message.h"
#include "session/Item.h"
#include <QHash>
#include <QSet>
#include <utility>

class MessageList;
class SessionModel;

// Shared by all references to the same set during one evaluation.
struct ResolvedBindingSet
{
    QList<const Binding *> members;
    QHash<ItemId, const Binding *> parents;
    QList<std::pair<const Binding *, MessageId>> invalid;
};

// The plan borrows items from the session model for one evaluation.
struct CallPlan
{
    QHash<ItemId, const CallGroup *> groups;
    QHash<ItemId, ResolvedBindingSet> bindingSets;
    QList<const Binding *> uniforms;
};

bool shouldExecuteCall(Call::ExecuteOn executeOn, bool sound,
    EvaluationType evaluation, bool audio);
bool hasSoundCalls(const SessionModel &model, EvaluationType evaluation);
CallPlan planCalls(const SessionModel &model, EvaluationType evaluation,
    bool audio, QSet<ItemId> &usedItems, MessageList &messages);
