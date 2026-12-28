#pragma once

#include "message/MessageList.h"
#include <QObject>

using ScriptEnginePtr = std::shared_ptr<class ScriptEngine>;
using ScriptValue = double;
using ScriptValueList = QList<ScriptValue>;
class IScriptRenderSession;

class ScriptSession final : public QObject
{
    Q_OBJECT
public:
    ScriptSession(IScriptRenderSession *renderSession,
        QObject *parent = nullptr);
    void resetEngine();

    // 1. called in main thread
    bool usesMouseState() const;
    bool usesKeyboardState() const;
    bool usesViewportSize(const QString &fileName) const;
    void update();
    MessageList resetMessages();

    // 2. called in render thread
    void beginSessionUpdate(const QSet<ItemId> &modifiedItems);
    void endSessionUpdate();
    ScriptEngine &engine();

    // 3. called in main thread
    void applySessionUpdates();

private:
    IScriptRenderSession &mRenderSession;
    ScriptEnginePtr mScriptEngine;
};
