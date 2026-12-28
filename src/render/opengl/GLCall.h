#pragma once

#include "GLBuffer.h"
#include "GLProgram.h"
#include "../PipelineBase.h"

class GLTarget;
class GLStream;
class GLBuffer;
class GLTexture;
class GLAccelerationStructure;

class GLCall : public PipelineBase
{
public:
    GLCall(const Call &call, const Session &session);
    ~GLCall();

    ItemId itemId() const { return mCall.id; }
    const CallKind& kind() const { return mKind; }
    const QSet<ItemId> &usedItems() const { return mUsedItems; }
    GLProgram *program() { return mProgram; }

    void setProgram(GLProgram *program);
    void setShaderTable(const ShaderTable *) { }
    void setTarget(GLTarget *target);
    void setVextexStream(GLStream *vertexStream);
    void setIndexBuffer(GLBuffer *indices, const Block &block,
        BlockLayout layout);
    void setIndirectBuffer(GLBuffer *commands, const Block &block,
        int offset);
    void setBuffers(GLBuffer *buffer, GLBuffer *fromBuffer);
    void setTextures(GLTexture *texture, GLTexture *fromTexture);
    bool validateShaderTypes();
    void execute(GLContext &context, Bindings &&bindings,
        MessageList &messages, ScriptEngine &scriptEngine);

private:
    void execute(GLContext &gl, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeDraw(GLContext &gl, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeCompute(GLContext &gl, MessageList &messages,
        ScriptEngine &scriptEngine);
    void executeClearTexture(GLContext &gl, MessageList &messages);
    void executeCopyTexture(GLContext &gl, MessageList &messages);
    void executeClearBuffer(GLContext &gl, MessageList &messages);
    void executeCopyBuffer(GLContext &gl, MessageList &messages);
    void executeSwapTextures(GLContext &gl, MessageList &messages);
    void executeSwapBuffers(MessageList &messages);
    bool updateBindings(GLContext &gl, ScriptEngine &scriptEngine);
    MessageType applyBinding(const SpvReflectDescriptorBinding &desc,
        uint32_t arrayElement, bool isVariableLengthArray, GLContext &gl,
        ScriptEngine &scriptEngine);
    void applyUniformBindings(const GLProgram::Uniform &uniform, GLContext &gl,
        ScriptEngine &scriptEngine);
    void applyUniformBinding(const GLProgram::Uniform &uniform,
        const UniformBinding &bindings, int offset, int count, GLContext &gl,
        ScriptEngine &scriptEngine);
    GLuint getSampler(GLContext &gl, const Sampler &sampler);
    bool applyImageBinding(const SpvReflectDescriptorBinding &desc,
        uint32_t arrayElement, GLContext &gl, const ImageBinding &binding);
    void selectSubroutines(GLContext &gl);
    bool bindVertexStream(GLContext &gl);
    void unbindVertexStream(GLContext &gl);
    GLenum getIndexType() const;
    int getMaxElementCount() const;

    const Call mCall;
    const CallKind mKind;
    GLProgram *mProgram{ };
    GLTarget *mTarget{ };
    GLStream *mVertexStream{ };
    GLBuffer *mBuffer{ };
    GLBuffer *mFromBuffer{ };
    std::map<ItemId, GLObject> mSamplers;
    GLTexture *mTexture{ };
    GLTexture *mFromTexture{ };

    GLBuffer *mIndexBuffer{ };
    uint32_t mIndirectOffset{};
    int mIndexSize{ };
    int mIndicesPerRow{ };
    uint32_t mIndicesOffset{};
    int mIndicesRowCount{};

    GLBuffer *mIndirectBuffer{ };
    GLint mIndirectStride{ };
};
