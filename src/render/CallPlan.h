#pragma once

#include "session/Item.h"
#include <QHash>
#include <QSet>

class MessageList;
class SessionModel;

// Shared by all references to the same set during one evaluation.
struct ResolvedBindingSet
{
    QList<const Binding *> members;
    QHash<ItemId, const Binding *> parents;
    QList<const Binding *> invalid;
};

// Source of the innermost evaluated condition or the reason execution stopped.
struct CallExecution
{
    ItemId sourceId{};
    QString skipReason;
    QString condition{};
    bool skipped() const { return !skipReason.isEmpty(); }
};

// The plan borrows items from the session model for one evaluation.
struct CallPlan
{
    QHash<ItemId, const CallGroup *> groups;
    QHash<ItemId, ResolvedBindingSet> bindingSets;
};

bool shouldExecuteCall(Call::ExecuteOn executeOn, bool sound,
    EvaluationType evaluation, bool audio);
bool hasSoundCalls(const SessionModel &model, EvaluationType evaluation);
CallPlan planCalls(const SessionModel &model, EvaluationType evaluation,
    bool audio, QSet<ItemId> &usedItems, MessageList &messages);
