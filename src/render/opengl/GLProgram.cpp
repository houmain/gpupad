#include "GLProgram.h"
#include "GLBuffer.h"
#include "GLTexture.h"
#include <QRegularExpression>

namespace {
    void parseLinkerLog(const QString &log, MessageList &messages,
        ItemId itemId)
    {
        messages.insert(itemId, MessageType::ShaderWarning, log);
    }

    QString formatNvGpuProgram(QString assembly)
    {
        // indent conditional jumps
        auto indent = 0;
        auto lines = assembly.split('\n');
        for (auto &line : lines) {
            if (line.startsWith("ENDIF") || line.startsWith("ENDREP")
                || line.startsWith("ELSE"))
                indent -= 2;

            const auto lineIndent = indent;

            if (line.startsWith("IF") || line.startsWith("REP")
                || line.startsWith("ELSE"))
                indent += 2;

            line.prepend(QString(lineIndent, ' '));
        }
        return lines.join('\n');
    }
} // namespace

GLProgram::GLProgram(const Program &program, const Session &session)
    : mItemId(program.id)
    , mSession(session)
{
    mUsedItems += program.id;
    mUsedItems += session.id;

    auto shaders = std::map<Shader::ShaderType, QList<const Shader *>>();
    for (const auto &item : program.items)
        if (auto shader = castItem<Shader>(item)) {
            mUsedItems += shader->id;
            shaders[shader->shaderType].append(shader);
        }

    for (const auto &[type, list] : shaders)
        (type == Shader::ShaderType::Includable ? mIncludableShaders : mShaders)
            .emplace_back(type, list, session);
}

bool GLProgram::operator==(const GLProgram &rhs) const
{
    return (std::tie(mShaders, mIncludableShaders)
            == std::tie(rhs.mShaders, rhs.mIncludableShaders)
        && !shaderSessionSettingsDiffer(mSession, rhs.mSession));
}

bool GLProgram::validate(GLContext &gl)
{
    auto printf = RemoveShaderPrintf{};
    if (!compileShaders(gl, printf) || !linkProgram(gl))
        return false;
    generateReflectionFromProgram(gl, mProgramObject, true);
    enumerateSubroutines(gl, mProgramObject);
    return true;
}

bool GLProgram::link(GLContext &context)
{
    if (mProgramObject)
        return true;
    if (mFailed)
        return false;

    if (!compileShaders(context, mPrintf) || !linkProgram(context)) {
        mFailed = true;
        return false;
    }
    generateReflectionFromProgram(context, mProgramObject, false);
    enumerateSubroutines(context, mProgramObject);
    return true;
}

bool GLProgram::compileShaders(GLContext &gl, PrintfBase &printf)
{
    if (mSession.shaderCompiler == Session::ShaderCompiler::Driver) {
        for (auto &shader : mShaders)
            if (!shader.compile(gl, printf))
                return false;
    } else {
        auto inputs = std::vector<ShaderCompiler::Input>();
        for (auto &shader : mShaders)
            inputs.push_back(shader.getShaderCompilerInput(printf));

        mStageSpirv =
            ShaderCompiler::compileSpirv(mSession, inputs, mItemId, mMessages);
        for (auto &shader : mShaders)
            if (!shader.specialize(gl, mStageSpirv[shader.type()]))
                return false;
    }
    return true;
}

bool GLProgram::linkProgram(GLContext &gl)
{
    if (mShaders.empty()) {
        mMessages.insert(mItemId, MessageType::ProgramHasNoShader);
        return false;
    }

    auto freeProgram = [](GLContext &gl, GLuint program) {
        gl.glDeleteProgram(program);
    };

    auto program = GLObject(&gl, gl.glCreateProgram(), freeProgram);
    for (auto &shader : mShaders)
        gl.glAttachShader(program, shader.shaderObject());

    gl.glLinkProgram(program);
    auto status = GLint{};
    auto length = GLint{};
    gl.glGetProgramiv(program, GL_LINK_STATUS, &status);
    gl.glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
    if (length > 0) {
        auto log = std::make_unique<char[]>(length);
        gl.glGetProgramInfoLog(program, length, nullptr, log.get());
        parseLinkerLog(log.get(), mMessages, mItemId);
    } else {
        if (status != GL_TRUE)
            mMessages.insert(mItemId, MessageType::CreatingPipelineFailed);
    }
    if (status != GL_TRUE)
        return false;

    if (const auto shader = dispatchShader(mShaders)) {
        auto query = GLenum{ GL_COMPUTE_WORK_GROUP_SIZE };
        if (shader->type() == Shader::ShaderType::Task)
            query = GL_TASK_WORK_GROUP_SIZE_NV;
        if (shader->type() == Shader::ShaderType::Mesh)
            query = GL_MESH_WORK_GROUP_SIZE_NV;
        auto size = std::array<GLint, 3>{};
        gl.glGetProgramiv(program, query, size.data());
        std::copy(size.begin(), size.end(), mLocalSize.begin());
    }
    mProgramObject = std::move(program);
    return true;
}

bool GLProgram::bind(GLContext &gl)
{
    if (!link(gl))
        return false;

    gl.glUseProgram(mProgramObject);
    return true;
}

void GLProgram::unbind(GLContext &gl)
{
    gl.glUseProgram(GL_NONE);
}

GLBuffer &GLProgram::getDynamicBuffer(const QString &name, int size)
{
    if (const auto it = mDynamicBuffers.find(name);
        it != mDynamicBuffers.end() && it->second.size() != size)
        mDynamicBuffers.erase(it);
    return mDynamicBuffers.try_emplace(name, size).first->second;
}

MessageList GLProgram::resetMessages()
{
    for (auto &shader : mShaders)
        mMessages += shader.resetMessages();
    return std::exchange(mMessages, {});
}

QString GLProgram::tryGetProgramBinary(GLContext &gl)
{
    if (!link(gl))
        return {};

    auto length = GLint{};
    gl.glGetProgramiv(mProgramObject, GL_PROGRAM_BINARY_LENGTH, &length);
    if (length == 0)
        return {};

    auto format = GLuint{};
    auto binary = std::string(static_cast<size_t>(length + 1), ' ');
    gl.glGetProgramBinary(mProgramObject, length, nullptr, &format, &binary[0]);

    // only supported on Nvidia so far
    const auto begin = binary.find("!!NV");
    const auto end = binary.rfind("END");
    if (begin == std::string::npos || end == std::string::npos)
        return {};

    return formatNvGpuProgram(
        QString::fromUtf8(&binary[begin], static_cast<int>(end - begin)));
}
