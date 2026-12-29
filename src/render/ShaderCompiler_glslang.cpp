
#include "ShaderCompiler.h"
#include "ShaderBase.h"
#include "Reflection.h"
#include <QRegularExpression>
#include <QFile>
#include <QTextStream>
#include <sstream>
#include <set>

#if defined(GLSLANG_ENABLED)
#  define ENABLE_HLSL
#  include <glslang/Public/ResourceLimits.h>
#  include <glslang/Public/ShaderLang.h>

#  if __has_include(<glslang/SPIRV/GlslangToSpv.h>)
#    include <glslang/SPIRV/GlslangToSpv.h>
#    include <glslang/SPIRV/disassemble.h>
#  else
#    include <SPIRV/GlslangToSpv.h>
#    include <SPIRV/disassemble.h>
#  endif

#  if __has_include(<glslang/MachineIndependent/LiveTraverser.h>)
#    include <glslang/MachineIndependent/LiveTraverser.h>
#  endif

#  include <spirv_glsl.hpp>
#  include <spirv_hlsl.hpp>

#  include "spirv-tools/optimizer.hpp"

namespace ShaderCompiler {

    namespace {
        std::pair<int, int> parseVersion(const QString &string)
        {
            auto major = 0;
            auto minor = 0;
            [[maybe_unused]] auto result =
                std::sscanf(qPrintable(string), "%d.%d", &major, &minor);
            return { major, minor };
        }

        void staticInitGlslang()
        {
            static struct Init
            {
                Init() { glslang::InitializeProcess(); }
                ~Init() { glslang::FinalizeProcess(); }
            } s;
        }

        glslang::EShSource getLanguage(Session::ShaderLanguage language)
        {
            switch (language) {
            case Session::ShaderLanguage::GLSL: return glslang::EShSourceGlsl;
            case Session::ShaderLanguage::HLSL: return glslang::EShSourceHlsl;
            default:                            break;
            }
            return { };
        }

        EShLanguage getStage(Shader::ShaderType shaderType)
        {
            switch (shaderType) {
            case Shader::ShaderType::Vertex:      return EShLangVertex;
            case Shader::ShaderType::Fragment:    return EShLangFragment;
            case Shader::ShaderType::Geometry:    return EShLangGeometry;
            case Shader::ShaderType::TessControl: return EShLangTessControl;
            case Shader::ShaderType::TessEvaluation:
                return EShLangTessEvaluation;
            case Shader::ShaderType::Compute:         return EShLangCompute;
            case Shader::ShaderType::Task:            return EShLangTask;
            case Shader::ShaderType::Mesh:            return EShLangMesh;
            case Shader::ShaderType::RayGeneration:   return EShLangRayGen;
            case Shader::ShaderType::RayIntersection: return EShLangIntersect;
            case Shader::ShaderType::RayAnyHit:       return EShLangAnyHit;
            case Shader::ShaderType::RayClosestHit:   return EShLangClosestHit;
            case Shader::ShaderType::RayMiss:         return EShLangMiss;
            case Shader::ShaderType::RayCallable:     return EShLangCallable;
            case Shader::ShaderType::Includable:
                Q_ASSERT(!"unreachable");
                break;
            }
            return { };
        }

        glslang::EShClient getClient(Session::Renderer renderer)
        {
            return (renderer == Session::Renderer::OpenGL
                    ? glslang::EShClient::EShClientOpenGL
                    : glslang::EShClient::EShClientVulkan);
        }

        glslang::EShTargetClientVersion getClientVersion(
            glslang::EShClient client, const QString &apiVersion)
        {
            using Version = glslang::EShTargetClientVersion;
            if (client == glslang::EShClient::EShClientOpenGL)
                return Version::EShTargetOpenGL_450;

            const auto [major, minor] = parseVersion(apiVersion);
            if (!major)
                return Version::EShTargetVulkan_1_1;

            static_assert(Version::EShTargetVulkan_1_3
                == (1 << 22) + (3 << 12));
            return static_cast<Version>((major << 22) + (minor << 12));
        }

        glslang::EShTargetLanguageVersion getSpirvVersion(
            const QString &version)
        {
            using Version = glslang::EShTargetLanguageVersion;
            const auto [major, minor] = parseVersion(version);
            if (!major)
                return Version::EShTargetSpv_1_0;

            static_assert(Version::EShTargetSpv_1_6 == (1 << 16) + (6 << 8));
            return static_cast<Version>((major << 16) + (minor << 8));
        }

        spv_target_env getTargetEnvironment(
            glslang::EShTargetClientVersion version)
        {
            using enum glslang::EShTargetClientVersion;
            switch (version) {
            case EShTargetOpenGL_450:         return SPV_ENV_OPENGL_4_5;
            case EShTargetVulkan_1_0:         return SPV_ENV_VULKAN_1_0;
            case EShTargetVulkan_1_1:         return SPV_ENV_VULKAN_1_1;
            case EShTargetVulkan_1_2:         return SPV_ENV_VULKAN_1_2;
            case EShTargetVulkan_1_3:         return SPV_ENV_VULKAN_1_3;
            case EShTargetVulkan_1_4:         return SPV_ENV_VULKAN_1_4;
            case EShTargetClientVersionCount: break;
            }
            return { };
        }

        spv_target_env getTargetEnvironment(const Session &session)
        {
            return getTargetEnvironment(getClientVersion(
                getClient(session.renderer), session.apiVersion));
        }

        bool parseGLSLangErrors(const QString &log, MessageList &messages,
            ItemId itemId, const QStringList &fileNames)
        {
            // ERROR: Filename:50: 'output' : unknown variable
            // WARNING: Linking fragment stage
            static const auto split = QRegularExpression(
                "("
                "([^:]+):\\s*" // 2. severity/code
                "((.+):" // 4. source index / filename
                "(\\d+):)?" // 5. line
                "\\s*"
                ")?"
                "([^\\n]+)"); // 6. text

            auto hasErrors = false;
            for (auto matches = split.globalMatch(log); matches.hasNext();) {
                auto match = matches.next();
                if (match.captured(2).isEmpty())
                    continue;

                const auto severity = match.captured(2);
                const auto source = match.captured(4);
                const auto lineNumber = match.captured(5).toInt();
                const auto text = match.captured(6);

                if (text.contains("No code generated")
                    || text.contains("compilation terminated"))
                    continue;

                auto messageType = MessageType::ShaderWarning;
                if (severity.contains("INFO", Qt::CaseInsensitive))
                    messageType = MessageType::ShaderInfo;
                if (severity.contains("ERROR", Qt::CaseInsensitive)) {
                    messageType = MessageType::ShaderError;
                    hasErrors = true;
                }

                auto isNumber = false;
                if (auto sourceIndex = source.toInt(&isNumber);
                    isNumber && sourceIndex < fileNames.size()) {
                    messages.insert(itemId, messageType, text,
                        fileNames[sourceIndex], lineNumber);
                } else if (!source.isEmpty()) {
                    messages.insert(itemId, messageType, text, source,
                        lineNumber);
                } else {
                    messages.insert(itemId, messageType, text);
                }
            }
            return hasErrors;
        }

        std::shared_ptr<glslang::TShader> createShader(const Session &session,
            int dialectVersion, Shader::ShaderType shaderType,
            const QStringList &sources, const QStringList &fileNames,
            const QString &entryPoint)
        {
            staticInitGlslang();

            const auto client = getClient(session.renderer);
            const auto clientVersion =
                getClientVersion(client, session.apiVersion);
            const auto targetLanguage =
                glslang::EShTargetLanguage::EShTargetSpv;
            const auto targetVersion = getSpirvVersion(getShaderCompilerString(
                session, Session::ShaderCompilerSetting::spirvVersion));

            auto sourcesUtf8 = std::vector<QByteArray>();
            auto sourcesCStr = std::vector<const char *>();
            for (const auto &source : sources) {
                sourcesUtf8.push_back(source.toUtf8());
                sourcesCStr.push_back(sourcesUtf8.back().constData());
            }

            auto fileNamesUtf8 = std::vector<QByteArray>();
            auto fileNamesCStr = std::vector<const char *>();
            for (const auto &fileName : fileNames) {
                fileNamesUtf8.push_back(fileName.toUtf8());
                fileNamesCStr.push_back(fileNamesUtf8.back().constData());
            }

            // capture sources and filenames in deleter lambda
            const auto sourcesPtr = sourcesCStr.data();
            const auto fileNamesPtr = fileNamesCStr.data();
            const auto shaderPtr = std::shared_ptr<glslang::TShader>(
                new glslang::TShader(getStage(shaderType)),
                [sourcesUtf8 = std::move(sourcesUtf8),
                    sourcesCStr = std::move(sourcesCStr),
                    fileNamesUtf8 = std::move(fileNamesUtf8),
                    fileNamesCStr = std::move(fileNamesCStr)](
                    glslang::TShader *shader) { delete shader; });

            auto &shader = *shaderPtr;
            shader.setStringsWithLengthsAndNames(sourcesPtr, nullptr,
                fileNamesPtr, static_cast<int>(sources.size()));
            shader.setEnvInput(getLanguage(session.shaderLanguage),
                getStage(shaderType), client, dialectVersion);
            shader.setEnvClient(client, clientVersion);
            shader.setEnvTarget(targetLanguage, targetVersion);

            const auto entryPointU8 = entryPoint.toUtf8();
            shader.setEntryPoint(entryPointU8.constData());
            shader.setSourceEntryPoint(entryPointU8.constData());

            shader.setAutoMapBindings(getShaderCompilerBool(session,
                Session::ShaderCompilerSetting::autoMapBindings));
            shader.setAutoMapLocations(getShaderCompilerBool(session,
                Session::ShaderCompilerSetting::autoMapLocations));
            if (getShaderCompilerBool(session,
                    Session::ShaderCompilerSetting::vulkanRulesRelaxed)) {
                shader.setEnvInputVulkanRulesRelaxed();
                shader.setGlobalUniformBlockName(globalUniformBlockName);
            }
            shader.setHlslIoMapping(session.shaderLanguage
                == Session::ShaderLanguage::HLSL);
            // OpenGL matches vertex attributes by HLSL semantic.
            if (session.renderer == Session::Renderer::OpenGL
                && session.shaderLanguage == Session::ShaderLanguage::HLSL)
                shader.setEnvTargetHlslFunctionality1();
            if (getShaderCompilerBool(session,
                    Session::ShaderCompilerSetting::autoSampledTextures))
                shader.setTextureSamplerTransformMode(
                    EShTexSampTransUpgradeTextureRemoveSampler);
            return shaderPtr;
        }

        void patchHLSLGlobalUniformBindingSet(glslang::TShader &shader)
        {
#  if __has_include(<glslang/MachineIndependent/LiveTraverser.h>)
            struct Traverser : glslang::TLiveTraverser
            {
                using glslang::TLiveTraverser::TLiveTraverser;

                void visitSymbol(glslang::TIntermSymbol *base) override
                {
                    if (base->getQualifier().isUniformOrBuffer()
                        && isGlobalUniformBlockName(
                            base->getAccessName().c_str())) {
                        auto &qualifier =
                            base->getWritableType().getQualifier();
                        // TODO: simply set to something reasonable high for now
                        qualifier.layoutSet = 4;
                        qualifier.layoutBinding = 31;
                    }
                }
            };
            if (auto intermediate = shader.getIntermediate())
                if (auto root = intermediate->getTreeRoot()) {
                    Traverser traverser(*intermediate, false, false, false,
                        true);
                    root->traverse(&traverser);
                }
#  endif
        }

        class Includer : public glslang::TShader::Includer
        {
        private:
            const QString mIncludePaths;

            class IncludeResultWithData : public IncludeResult
            {
            private:
                QByteArray mData;

            public:
                IncludeResultWithData(const std::string &headerName,
                    QByteArray data)
                    : IncludeResult(headerName, data.constData(), data.size(),
                          nullptr)
                    , mData(data)
                {
                }
            };

        public:
            explicit Includer(const QString &includePaths)
                : mIncludePaths(includePaths)
            {
            }

            IncludeResult *includeSystem(const char *headerName,
                const char *includerName, size_t inclusionDepth) override
            {
                if (inclusionDepth > 3)
                    return nullptr;

                const auto fileName =
                    resolveIncludePath(includerName, headerName, mIncludePaths);

                auto file = QFile(fileName);
                if (!file.open(QFile::ReadOnly | QFile::Text))
                    return nullptr;

                return new IncludeResultWithData(fileName.toStdString(),
                    QTextStream(&file).readAll().toUtf8());
            }
            void releaseInclude(IncludeResult *result) override
            {
                delete result;
            }
        };
    } // namespace

    std::map<Shader::ShaderType, Spirv> compileSpirv_glslang(
        const Session &session, const std::vector<Input> &inputs,
        ItemId programItemId, MessageList &messages)
    {
        const auto language = session.shaderLanguage;
        const auto defaultVersion = 100;
        const auto defaultProfile = ECoreProfile;
        const auto forwardCompatible = true;

        auto shaderTypes = std::set<Shader::ShaderType>();
        auto shaders = std::vector<std::shared_ptr<glslang::TShader>>();
        auto program = glslang::TProgram();
        for (const auto &input : inputs) {
            auto requestedMessages = unsigned{ EShMsgSpvRules };
            if (session.renderer != Session::Renderer::OpenGL)
                requestedMessages |= EShMsgVulkanRules;
            if (language == Session::ShaderLanguage::HLSL)
                requestedMessages |= EShMsgReadHlsl | EShMsgHlslOffsets;

            auto &shader = *shaders.emplace_back(createShader(session,
                defaultVersion, input.shaderType, input.sources,
                input.fileNames, input.entryPoint));

            auto includer = Includer(input.includePaths);
            if (!shader.parse(GetDefaultResources(), defaultVersion,
                    defaultProfile, false, forwardCompatible,
                    static_cast<EShMessages>(requestedMessages), includer)) {
                parseGLSLangErrors(QString::fromUtf8(shader.getInfoLog()),
                    messages, input.itemId, input.fileNames);
                return { };
            }

            // setGlobalUniformBinding and setGlobalUniformSet do not work
            if (language == Session::ShaderLanguage::HLSL)
                patchHLSLGlobalUniformBindingSet(shader);

            program.addShader(&shader);
            shaderTypes.insert(input.shaderType);
        }

        if (!program.link(EShMessages::EShMsgDefault)) {
            parseGLSLangErrors(QString::fromUtf8(program.getInfoLog()),
                messages, programItemId, { });
            return { };
        }

        // do not auto map locations/bindings when targeting OpenGL
        // since it starts counting from 0 in each stage
        if (session.renderer != Session::Renderer::OpenGL)
            if (!program.mapIO()) {
                messages.insert(programItemId, MessageType::ShaderError,
                    "mapping program IO failed");
                return { };
            }

        auto spvOptions = glslang::SpvOptions{
            .generateDebugInfo = true,
            .disableOptimizer = false,
            .optimizeSize = false,
        };

        auto stages = std::map<Shader::ShaderType, Spirv>();
        for (auto shaderType : shaderTypes) {
            auto spirv = Spirv();
            glslang::GlslangToSpv(
                *program.getIntermediate(getStage(shaderType)), spirv,
                &spvOptions);
            stages.emplace(shaderType, std::move(spirv));
        }
        return stages;
    }

    QString preprocess(const Session &session, Shader::ShaderType shaderType,
        const QStringList &sources, const QStringList &fileNames,
        const QString &entryPoint, ItemId itemId, const QString &includePaths,
        MessageList &messages)
    {
        const auto defaultVersion = 100;
        const auto defaultProfile = ENoProfile;
        const auto forwardCompatible = true;
        const auto requestedMessages = EShMsgOnlyPreprocessor;

        auto shader = createShader(session, defaultVersion, shaderType, sources,
            fileNames, entryPoint);
        auto string = std::string();
        auto includer = Includer(includePaths);
        if (!shader->preprocess(GetResources(), defaultVersion, defaultProfile,
                false, forwardCompatible, requestedMessages, &string,
                includer)) {
            parseGLSLangErrors(QString::fromUtf8(shader->getInfoLog()),
                messages, itemId, fileNames);
            return { };
        }
        return QString::fromUtf8(string);
    }

    QString disassemble(const Spirv &spirv)
    {
        if (spirv.empty())
            return { };

        auto ss = std::ostringstream();
        spv::Disassemble(ss, spirv);
        return QString::fromStdString(ss.str());
    }

    QString generateGLSL(const Spirv &spirv, ItemId itemId,
        MessageList &messages)
    try {
        if (spirv.empty())
            return { };

        auto compiler = spirv_cross::CompilerGLSL(spirv);
        auto options = spirv_cross::CompilerGLSL::Options{ };
        compiler.set_common_options(options);
        return QString::fromStdString(compiler.compile());
    } catch (const std::exception &ex) {
        messages.insert(itemId, MessageType::SpirvCrossError, ex.what());
        return { };
    }

    QString generateHLSL(const Spirv &spirv, ItemId itemId,
        MessageList &messages)
    try {
        if (spirv.empty())
            return { };

        auto compiler = spirv_cross::CompilerHLSL(spirv);

        // Clip depth follows the renderer. The viewport handles Y orientation.
        compiler.set_hlsl_options({
            .shader_model = 51,
            .point_size_compat = true,
            .point_coord_compat = true,
        });

        auto reflection = Reflection(spirv);
        for (auto i = 0u; i < reflection->input_variable_count; ++i) {
            const auto &input = *reflection->input_variables[i];
            if (!isBuiltIn(input))
                compiler.add_vertex_attribute_remap(
                    { input.location, input.name });
        }

        return QString::fromStdString(compiler.compile());
    } catch (const std::exception &ex) {
        messages.insert(itemId, MessageType::SpirvCrossError, ex.what());
        return { };
    }

    QString generateAST(const Session &session, Shader::ShaderType shaderType,
        const QStringList &sources, const QStringList &fileNames,
        const QString &entryPoint, ItemId itemId, const QString &includePaths,
        MessageList &messages)
    {
        const auto defaultVersion = 100;
        const auto defaultProfile = ENoProfile;
        const auto forwardCompatible = true;
        const auto requestedMessages = EShMsgAST;

        auto shader = createShader(session, defaultVersion, shaderType, sources,
            fileNames, entryPoint);
        auto includer = Includer(includePaths);
        if (!shader->parse(GetDefaultResources(), defaultVersion,
                defaultProfile, false, forwardCompatible, requestedMessages,
                includer)) {
            parseGLSLangErrors(QString::fromUtf8(shader->getInfoLog()),
                messages, itemId, fileNames);
            return { };
        }

        auto program = glslang::TProgram();
        program.addShader(shader.get());
        if (!program.link(requestedMessages)) {
            parseGLSLangErrors(QString::fromUtf8(program.getInfoLog()),
                messages, itemId, fileNames);
            return { };
        }
        return program.getInfoDebugLog();
    }

    Spirv stripReflection(const Spirv &spirv)
    {
        auto optimizer = spvtools::Optimizer(SPV_ENV_OPENGL_4_5);
        optimizer.RegisterPass(spvtools::CreateStripNonSemanticInfoPass());
        auto result = Spirv();
        optimizer.Run(spirv.data(), spirv.size(), &result);
        return result;
    }

    bool validateSpirv(const Session &session, const Spirv &spirv,
        QString &errorMessage)
    {
        if (spirv.empty()) {
            errorMessage = "SPIR-V is empty";
            return false;
        }

        const auto targetEnvironment = getTargetEnvironment(session);
        auto diagnostics = QStringList();
        auto tools = spvtools::SpirvTools(targetEnvironment);
        tools.SetMessageConsumer([&](spv_message_level_t, const char *,
                                     const spv_position_t &position,
                                     const char *message) {
            diagnostics.append(QStringLiteral("word %1: %2")
                    .arg(static_cast<qulonglong>(position.index))
                    .arg(QString::fromUtf8(message)));
        });

        if (!tools.IsValid() || !tools.Validate(spirv.data(), spirv.size())) {
            errorMessage = diagnostics.join('\n');
            return false;
        }
        return true;
    }
} // namespace ShaderCompiler

#else // !defined(GLSLANG_ENABLED)

namespace ShaderCompiler {
    std::map<Shader::ShaderType, Spirv> compileSpirv_glslang(
        const Session &session, const std::vector<Input> &inputs,
        ItemId programItemId, MessageList &messages)
    {
        messages.insert(programItemId, MessageType::ShaderCompilerNotAvailable);
        return { };
    }

    QString preprocess(const Session &session, Shader::ShaderType shaderType,
        const QStringList &sources, const QStringList &fileNames,
        const QString &entryPoint, ItemId itemId, const QString &includePaths,
        MessageList &messages)
    {
        messages.insert(itemId, MessageType::ShaderCompilerNotAvailable);
        return { };
    }

    QString disassemble(const Spirv &spirv)
    {
        return { };
    }

    QString generateGLSL(const Spirv &spirv, ItemId itemId,
        MessageList &messages)
    {
        messages.insert(itemId, MessageType::ShaderCompilerNotAvailable);
        return { };
    }

    QString generateHLSL(const Spirv &spirv, ItemId itemId,
        MessageList &messages)
    {
        messages.insert(itemId, MessageType::ShaderCompilerNotAvailable);
        return { };
    }

    QString generateAST(const Session &session, Shader::ShaderType shaderType,
        const QStringList &sources, const QStringList &fileNames,
        const QString &entryPoint, ItemId itemId, const QString &includePaths,
        MessageList &messages)
    {
        messages.insert(itemId, MessageType::ShaderCompilerNotAvailable);
        return { };
    }

    Spirv stripReflection(const Spirv &spirv)
    {
        return spirv;
    }

    bool validateSpirv(const Session &session, const Spirv &spirv,
        QString &errorMessage)
    {
        if (spirv.empty()) {
            errorMessage = "SPIR-V is empty";
            return false;
        }
        return true;
    }
} // namespace ShaderCompiler

#endif // !defined(GLSLANG_ENABLED)
