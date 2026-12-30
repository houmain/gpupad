#pragma once

#include "render/BufferBase.h"

#include "VKContext.h"
#include "VKPipeline.h"
#include "scripting/ScriptEngine.h"

class VKBuffer;
class VKTexture;

class VKCall
{
public:
    VKCall(const Call &call, const Session &session);
    VKCall(const VKCall &) = delete;
    VKCall &operator=(const VKCall &) = delete;
    ~VKCall();

    ItemId itemId() const { return mCall.id; }
    const CallKind& kind() const { return mKind; }
    VKProgram *program() { return mProgram; }
    VKTarget *target() { return mTarget; }
    VKStream *vertexStream() { return mVertexStream; }
    const Bindings *bindings() const { return mPipeline ? mPipeline->bindings() : nullptr; }
    const QSet<ItemId> &usedItems() const { return mUsedItems; }

    void setProgram(VKProgram *program);
    void setShaderTable(const ShaderTable *shaderTable);
    void setTarget(VKTarget *target);
    void setVextexStream(VKStream *vertexStream);
    void setIndexBuffer(VKBuffer *indices, const Block &block,
        BlockLayout layout);
    void setIndirectBuffer(VKBuffer *commands, const Block &block,
        int offset);
    void setBuffers(VKBuffer *buffer, VKBuffer *fromBuffer);
    void setTextures(VKTexture *texture, VKTexture *fromTexture);
    void execute(VKContext &context, Bindings &&bindings,
        MessageList &messages, ScriptEngine &scriptEngine);

private:
    bool validateShaderTypes();
    int getMaxElementCount() const;
    void executeDraw(VKContext &context, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeCompute(VKContext &context, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeTraceRays(VKContext &context, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeClearTexture(VKContext &context, MessageList &messages);
    void executeCopyTexture(VKContext &context, MessageList &messages);
    void executeClearBuffer(VKContext &context, MessageList &messages);
    void executeCopyBuffer(VKContext &context, MessageList &messages);
    void executeSwapTextures(VKContext &context, MessageList &messages);
    void executeSwapBuffers(MessageList &messages);

    const Call mCall;
    const CallKind mKind;
    const Session mSession;
    MessageList mMessages;
    VKProgram *mProgram{ };
    const ShaderTable *mShaderTable{ };
    VKTarget *mTarget{ };
    VKStream *mVertexStream{ };
    VKBuffer *mBuffer{ };
    VKBuffer *mFromBuffer{ };
    VKTexture *mTexture{ };
    VKTexture *mFromTexture{ };
    VKBuffer *mIndexBuffer{ };
    IndexLayout mIndices;
    uint32_t mIndirectOffset{};
    KDGpu::IndexType mIndexType{ };

    VKBuffer *mIndirectBuffer{ };
    int mIndirectStride{ };

    QSet<ItemId> mUsedItems;
    std::unique_ptr<VKPipeline> mPipeline;
    MessageList mPrintfMessages;
};
