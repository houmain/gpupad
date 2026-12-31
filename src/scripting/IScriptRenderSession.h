#pragma once

#include "session/Item.h"

class SessionModel;
struct EvaluatedProperties;

class IScriptRenderSession
{
public:
    virtual ~IScriptRenderSession() = default;
    virtual QThread *renderThread() = 0;
    virtual const EvaluatedProperties &evaluatedProperties() const = 0;
    virtual SessionModel &sessionModelCopy() = 0;
    virtual quint64 getTextureHandle(ItemId itemId) = 0;
    virtual quint64 getBufferHandle(ItemId itemId) = 0;
};
