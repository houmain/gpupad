#pragma once
#if defined(D3D_ENABLED)

#  include "render/BufferBase.h"
#  include "D3DContext.h"
#  include "D3DPipeline.h"
#  include "scripting/ScriptEngine.h"

class D3DBuffer;
class D3DTexture;

class D3DCall
{
public:
    D3DCall(const Call &call, const Session &session);
    D3DCall(const D3DCall &) = delete;
    D3DCall &operator=(const D3DCall &) = delete;
    ~D3DCall();

    D3DProgram *program() { return mProgram; }
    D3DTarget *target() { return mTarget; }
    D3DStream *vertexStream() { return mVertexStream; }
    const Bindings *bindings() const { return mPipeline ? mPipeline->bindings() : nullptr; }
    const QSet<ItemId> &usedItems() const { return mUsedItems; }

    void setProgram(D3DProgram *program);
    void setShaderTable(const ShaderTable *shaderTable);
    void setTarget(D3DTarget *target);
    void setVextexStream(D3DStream *vertexStream);
    void setIndexBuffer(D3DBuffer *indices, const Block &block,
        BlockLayout layout);
    void setIndirectBuffer(D3DBuffer *commands, const Block &block,
        BlockLayout layout);
    void execute(D3DContext &context, Bindings &&bindings,
        MessageList &messages, ScriptEngine &scriptEngine);

private:
    bool validateShaderTypes();
    int getMaxElementCount() const;
    void executeDraw(D3DContext &context, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeCompute(D3DContext &context, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeTraceRays(D3DContext &context, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeTraceRaysIndirect(D3DContext &context);
    bool executeIndirect(D3DContext &context, D3D12_INDIRECT_ARGUMENT_TYPE type, UINT count);
    void bindIndexBuffer(D3DContext &context);

    const Call mCall;
    const CallKind mKind;
    const Session mSession;
    MessageList mMessages;
    D3DProgram *mProgram{ };
    const ShaderTable *mShaderTable{ };
    D3DTarget *mTarget{ };
    D3DStream *mVertexStream{ };
    D3DBuffer *mIndexBuffer{ };
    IndexLayout mIndices;

    D3DBuffer *mIndirectBuffer{ };
    IndirectLayout mIndirect;
    ComPtr<ID3D12CommandSignature> mIndirectCommandSignature;
    ComPtr<ID3D12Resource> mIndirectRayArguments;

    QSet<ItemId> mUsedItems;
    std::unique_ptr<D3DPipeline> mPipeline;
    MessageList mPrintfMessages;
};

#endif // D3D_ENABLED
