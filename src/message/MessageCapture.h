#pragma once

#include "Message.h"
#include <QList>
#include <QScopedValueRollback>

// Count failures independently of inspection. An enclosing pass sees failures
// in nested calls, but only the innermost call needs the binding diagnostics.
class MessageCapture
{
public:
    struct Diagnostic
    {
        ItemId itemId;
        MessageType type;
        QString text;
    };

    explicit MessageCapture(bool inspect)
        : mScope(sCurrent, inspect ? this : nullptr)
    {
    }

    static void record(const Message &message)
    {
        if (getMessageSeverity(message) == MessageSeverity::Error)
            recordFailure();
        else if (message.type != MessageType::UniformNotSet)
            return;
        if (sCurrent)
            sCurrent->mDiagnostics.append({ message.itemId, message.type, message.text });
    }

    // A cached link or binding resolution error may have no new diagnostic.
    static void recordFailure(ItemId bindingId = 0)
    {
        ++sFailures;
        if (bindingId && sCurrent)
            sCurrent->mDiagnostics.append({ bindingId, MessageType::None, {} });
    }
    static quint64 failures() { return sFailures; }
    bool failed() const { return sFailures != mStart; }
    static bool currentFailed() { return sCurrent && sCurrent->failed(); }
    const QList<Diagnostic> &diagnostics() const { return mDiagnostics; }

private:
    inline static thread_local quint64 sFailures{};
    inline static thread_local MessageCapture *sCurrent{};
    const quint64 mStart = sFailures;
    QList<Diagnostic> mDiagnostics;
    QScopedValueRollback<MessageCapture *> mScope;
};
