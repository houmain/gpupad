#pragma once

#include "render/BufferBase.h"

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
    bool updateBindings(GLContext &gl, ScriptEngine &scriptEngine);
    MessageType applyBinding(const SpvReflectDescriptorBinding &desc,
        uint32_t arrayElement, GLContext &gl,
        ScriptEngine &scriptEngine);
    bool applyBindlessTextures(GLContext &gl, const SpvReflectDescriptorBinding &desc);
    MessageType applyTextureBinding(GLContext &gl,
        const SpvReflectDescriptorBinding &desc, uint32_t element,
        GLuint64 *handle = nullptr);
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
    std::map<ItemId, GLObject> mSamplers;

    GLBuffer *mIndexBuffer{ };
    IndexLayout mIndices;
    uint32_t mIndirectOffset{};

    GLBuffer *mIndirectBuffer{ };
    GLint mIndirectStride{ };
};
