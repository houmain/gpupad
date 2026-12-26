#pragma once

#include "Message.h"
#include <QScopedValueRollback>
#include <QSet>

// Associate diagnostics with one execution, even when the item and its
// displayed path are identical across multiple iterations.
class MessageCapture
{
public:
    explicit MessageCapture(QSet<MessageId> *ids) : mScope(sIds, ids) { }

    static void record(MessageId id)
    {
        if (sIds)
            sIds->insert(id);
    }

private:
    inline static thread_local QSet<MessageId> *sIds{};
    QScopedValueRollback<QSet<MessageId> *> mScope;
};
