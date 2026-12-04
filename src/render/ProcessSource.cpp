#include "ProcessSource.h"
#include "Singletons.h"
#include "FileCache.h"
#include "opengl/GLProgram.h"
#include "opengl/GLDevice.h"
#include "vulkan/VKShader.h"
#include "direct3d/D3DShader.h"
#include "session/SessionModel.h"
#include "scripting/ScriptEngine.h"
#include <QRegularExpression>

namespace {
    QString removeLineDirectives(QString source)
    {
        static const auto regex = QRegularExpression("(\\s*#line[^\n]*)",
            QRegularExpression::MultilineOption);

        for (auto match = regex.match(source); match.hasMatch();
            match = regex.match(source))
            source.remove(match.capturedStart(), match.capturedLength());
        return source;
    }

    const Shader *findShaderInSession(const Shader &shader)
    {
        // also find shader with other shader type
        auto result = std::add_pointer_t<const Shader>();
        Singletons::sessionModel().forEachItem([&](const Item &item) {
            if (auto sessionShader = castItem<Shader>(item))
                if (sessionShader->fileName == shader.fileName)
                    if (!result
                        || sessionShader->shaderType == shader.shaderType)
                        result = sessionShader;
        });
        return result;
    }

    Shader::ShaderType getStage(Shader::ShaderType type)
    {
        using ST = Shader::ShaderType;
        switch (type) {
        case ST::Vertex:
        case ST::Geometry:
        case ST::TessControl:
        case ST::TessEvaluation: return ST::Vertex;
        default:                 return type;
        }
    }

    void getShadersFromSession(Shader &shader, QList<const Shader *> &shaders,
        bool linkingProgram)
    {
        if (auto sessionShader = findShaderInSession(shader)) {
            const auto program = castItem<Program>(sessionShader->parent);
            for (auto item : program->items)
                if (auto child = castItem<Shader>(item)) {
                    if (child == sessionShader) {
                        // copy everything but type from session shader
                        const auto shaderType = shader.shaderType;
                        shader = *child;
                        shader.shaderType = shaderType;
                        shaders.append(&shader);
                    } else {
                        // add other shaders of program with same stage
                        if (child->shaderType == shader.shaderType) {
                            shaders.append(child);
                        } else if (linkingProgram
                            && getStage(child->shaderType)
                                == getStage(shader.shaderType)) {
                            shaders.append(child);
                        }
                    }
                }
        } else {
            shaders.append(&shader);
        }
    }
} // namespace

ProcessSource::ProcessSource(RendererPtr renderer, QObject *parent)
    : RenderTask(renderer, parent)
{
    mSession = Singletons::sessionModel().sessionItem();
    Q_ASSERT(mSession.renderer == renderer->type());
    mSession.renderer = renderer->type();
}

ProcessSource::~ProcessSource()
{
    releaseResources();
}

void ProcessSource::setFileName(QString fileName)
{
    mFileName = fileName;
}

void ProcessSource::setSourceType(SourceType sourceType)
{
    mSourceType = sourceType;
}

void ProcessSource::setValidateSource(bool validate)
{
    mValidateSource = validate;
}

void ProcessSource::setProcessType(QString processType)
{
    mProcessType = processType;
}

void ProcessSource::clearMessages()
{
    mMessages.clear();
}

void ProcessSource::prepare(bool itemsChanged, EvaluationType)
{
    auto shaderType = getShaderType(mSourceType);
    if (shaderType)
        prepareShader(shaderType);
}

void ProcessSource::prepareShader(Shader::ShaderType shaderType)
{
    mSession.shaderLanguage = getShaderLanguage(mSourceType);

    const auto linkingProgram = [&]() {
        if (mSession.renderer != Session::Renderer::OpenGL)
            return false;
        return ((mValidateSource && mProcessType.isEmpty())
            || mProcessType == "programBinary" || mProcessType == "json");
    }();

    auto shader = Shader{};
    auto shaders = QList<const Shader *>();
    shader.type = Item::Type::Shader;
    shader.fileName = mFileName;
    shader.shaderType = shaderType;
    getShadersFromSession(shader, shaders, linkingProgram);

    // define state of hidden session properties
    const auto hasShaderCompiler =
        (mSession.shaderCompiler != Session::ShaderCompiler::Driver
            || mSession.renderer == Session::Renderer::Vulkan);
    if (!hasShaderCompiler) {
        setShaderCompilerSetting(mSession,
            Session::ShaderCompilerSetting::autoMapBindings, true);
        setShaderCompilerSetting(mSession,
            Session::ShaderCompilerSetting::autoMapLocations, true);
    }

    switch (mSession.renderer) {
    default:
#if defined(VULKAN_ENABLED)
    case Session::Renderer::Vulkan:
        mShader = std::make_unique<VKShader>(shaderType, shaders, mSession);
        break;
#endif

#if defined(D3D_ENABLED)
    case Session::Renderer::Direct3D:
        mShader = std::make_unique<D3DShader>(shaderType, shaders, mSession);
        break;
#endif

#if defined(OPENGL_ENABLED)
    case Session::Renderer::OpenGL: {
        if (linkingProgram) {
            auto program = Program{};
            for (auto shader : std::as_const(shaders))
                program.items.append(const_cast<Shader *>(shader));
            mGLProgram = std::make_unique<GLProgram>(program, mSession);
        } else {
            mShader = std::make_unique<GLShader>(shaderType, shaders, mSession);
        }
        break;
    }
#endif
    }
}

void ProcessSource::render()
{
    [[maybe_unused]] auto prevMessages = std::exchange(mMessages, {});
    mOutput.clear();

    if (mValidateSource)
        validate();

    if (!mProcessType.isEmpty()) {
        if (auto string = processString(); !string.isEmpty())
            mOutput = string;
        else if (auto binary = processBinary(); !binary.isEmpty())
            mOutput = binary;
    }

#if defined(OPENGL_ENABLED)
    if (mGLProgram && mValidateSource)
        mMessages += mGLProgram->resetMessages();
    mGLProgram.reset();
#endif

    if (mShader && mValidateSource)
        mMessages += mShader->resetMessages();
    mShader.reset();
}

void ProcessSource::validate()
{
#if defined(OPENGL_ENABLED)
    if (mGLProgram) {
        auto &gl = renderer().device<GLDevice>().gl();
        mGLProgram->validate(gl);
        return;
    }
#endif
    if (mShader) {
        mShader->validate();
    } else if (mSourceType == SourceType::JavaScript) {
        const auto basePath = QFileInfo(mFileName).absoluteDir();
        auto scriptEngine = ScriptEngine::make(basePath);
        auto scriptSource = QString();
        Singletons::fileCache().getSource(mFileName, &scriptSource);
        scriptEngine->validateScript(scriptSource, mFileName);
        mMessages += scriptEngine->resetMessages();
    }
}

QString ProcessSource::processString()
{
    if (mProcessType == "preprocess" && mShader)
        return removeLineDirectives(mShader->preprocess());

    if (mProcessType == "glsl" && mShader)
        return mShader->generateGLSL();

    if (mProcessType == "hlsl" && mShader)
        return mShader->generateHLSL();

    if (mProcessType == "spirv" && mShader)
        return mShader->disassemble();

    if (mProcessType == "ast" && mShader)
        return mShader->generateGLSLangAST();

#if defined(OPENGL_ENABLED)
    if (mProcessType == "programBinary" && mGLProgram) {
        auto &gl = renderer().device<GLDevice>().gl();
        return mGLProgram->tryGetProgramBinary(gl);
    }
#endif

    if (mProcessType == "json") {
#if defined(OPENGL_ENABLED)
        if (mGLProgram) {
            auto &gl = renderer().device<GLDevice>().gl();
            if (mGLProgram->validate(gl))
                return getJsonString(mGLProgram->reflection());
        }
#endif
        if (mShader)
            return getJsonString(mShader->getReflection());
    }
    return {};
}

QByteArray ProcessSource::processBinary()
{
    if (mProcessType == "spirvBinary" && mShader)
        if (const auto spirv = mShader->compileSpirv(); !spirv.empty())
            return QByteArray(reinterpret_cast<const char *>(spirv.data()),
                spirv.size() * sizeof(uint32_t));
    return {};
}

void ProcessSource::finish()
{
    Q_EMIT outputChanged(mOutput);
}
