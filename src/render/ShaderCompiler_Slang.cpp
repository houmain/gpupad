#include "ShaderCompiler.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <array>
#include <cstring>

#if defined(SLANG_ENABLED)
#  include <slang.h>
#  include <slang-com-ptr.h>

namespace ShaderCompiler {
    namespace {
        SlangStage getStage(Shader::ShaderType shaderType)
        {
            using ST = Shader::ShaderType;
            switch (shaderType) {
            case ST::Vertex:          return SLANG_STAGE_VERTEX;
            case ST::Fragment:        return SLANG_STAGE_FRAGMENT;
            case ST::Geometry:        return SLANG_STAGE_GEOMETRY;
            case ST::TessControl:     return SLANG_STAGE_HULL;
            case ST::TessEvaluation:  return SLANG_STAGE_DOMAIN;
            case ST::Compute:         return SLANG_STAGE_COMPUTE;
            case ST::Task:            return SLANG_STAGE_AMPLIFICATION;
            case ST::Mesh:            return SLANG_STAGE_MESH;
            case ST::RayGeneration:   return SLANG_STAGE_RAY_GENERATION;
            case ST::RayIntersection: return SLANG_STAGE_INTERSECTION;
            case ST::RayAnyHit:       return SLANG_STAGE_ANY_HIT;
            case ST::RayClosestHit:   return SLANG_STAGE_CLOSEST_HIT;
            case ST::RayMiss:         return SLANG_STAGE_MISS;
            case ST::RayCallable:     return SLANG_STAGE_CALLABLE;
            case ST::Includable:      break;
            }
            return SLANG_STAGE_NONE;
        }

        const char *getSpirvProfile(const QString &apiVersion)
        {
            if (apiVersion.startsWith("1.1"))
                return "spirv_1_3";
            if (apiVersion.startsWith("1.2"))
                return "spirv_1_5";
            return "spirv_1_6";
        }

        QStringList getSearchPaths(const Input &input)
        {
            auto result = QStringList();
            const auto sourceDirectory = input.fileNames.isEmpty()
                ? QDir::current()
                : QFileInfo(input.fileNames.front()).absoluteDir();

            const auto addPath = [&](QString path) {
                if (path.isEmpty())
                    return;
                if (QDir::isRelativePath(path))
                    path = sourceDirectory.absoluteFilePath(path);
                path = QDir::cleanPath(path);
                if (!result.contains(path))
                    result.append(path);
            };

            addPath(sourceDirectory.absolutePath());
            const auto includePaths = input.includePaths.split('\n');
            for (const auto &path : includePaths)
                addPath(path.trimmed());
            return result;
        }

        QString quoteLineDirectiveFileNumbers(
            QString source, const QStringList &fileNames)
        {
            static const auto lineDirective = QRegularExpression(
                R"(^([ \t]*#line[ \t]+\d+)[ \t]+(\d+)[ \t]*$)");
            auto lines = source.split('\n');
            for (auto &line : lines) {
                const auto match = lineDirective.match(line);
                if (!match.hasMatch())
                    continue;
                const auto fileIndex = match.captured(2).toInt();
                if (fileIndex < 0 || fileIndex >= fileNames.size())
                    continue;
                auto fileName = QDir::fromNativeSeparators(fileNames[fileIndex]);
                fileName.replace('"', "\\\"");
                line = match.captured(1) + " \"" + fileName + "\"";
            }
            return lines.join('\n');
        }

        void addDiagnostics(slang::IBlob *blob, ItemId itemId,
            const QStringList &fileNames, bool failed, MessageList &messages)
        {
            if (!blob || !blob->getBufferPointer())
                return;

            const auto diagnostics = QString::fromUtf8(
                static_cast<const char *>(blob->getBufferPointer()),
                static_cast<qsizetype>(blob->getBufferSize()));
            static const auto diagnostic = QRegularExpression(
                R"(^(.+?)\((\d+)(?:,\d+)?\):\s*(error|warning|note)(?:\s+\d+)?:\s*(.*)$)",
                QRegularExpression::CaseInsensitiveOption);

            const auto lines = diagnostics.split('\n', Qt::SkipEmptyParts);
            for (auto line : lines) {
                line = line.trimmed();
                const auto match = diagnostic.match(line);
                if (!match.hasMatch()) {
                    const auto type = line.contains("error", Qt::CaseInsensitive)
                            || failed
                        ? MessageType::ShaderError
                        : line.contains("warning", Qt::CaseInsensitive)
                        ? MessageType::ShaderWarning
                        : MessageType::ShaderInfo;
                    messages.insert(itemId, type, line);
                    continue;
                }

                auto fileName = match.captured(1);
                auto isIndex = false;
                const auto fileIndex = fileName.toInt(&isIndex);
                if (isIndex && fileIndex >= 0 && fileIndex < fileNames.size())
                    fileName = fileNames[fileIndex];

                const auto severity = match.captured(3);
                const auto type = severity.compare(
                                      "error", Qt::CaseInsensitive)
                        == 0
                    ? MessageType::ShaderError
                    : severity.compare("warning", Qt::CaseInsensitive) == 0
                    ? MessageType::ShaderWarning
                    : MessageType::ShaderInfo;
                messages.insert(itemId, type, match.captured(4), fileName,
                    match.captured(2).toInt());
            }
        }

        bool checkResult(SlangResult result, slang::IBlob *diagnostics,
            ItemId itemId, const QStringList &fileNames,
            const QString &fallbackMessage, MessageList &messages)
        {
            const auto failed = SLANG_FAILED(result);
            addDiagnostics(
                diagnostics, itemId, fileNames, failed, messages);
            if (failed && !diagnostics)
                messages.insert(
                    itemId, MessageType::ShaderError, fallbackMessage);
            return !failed;
        }

        Spirv compileInput(slang::IGlobalSession &global,
            const Session &gpupadSession, const Input &input, int inputIndex,
            MessageList &messages)
        {
            const auto stage = getStage(input.shaderType);
            if (stage == SLANG_STAGE_NONE) {
                messages.insert(
                    input.itemId, MessageType::UnsupportedShaderType);
                return {};
            }

            auto target = slang::TargetDesc{};
            target.format = SLANG_SPIRV;
            target.profile = global.findProfile(
                getSpirvProfile(gpupadSession.apiVersion));

            const auto searchPaths = getSearchPaths(input);
            auto searchPathsUtf8 = std::vector<QByteArray>();
            auto searchPathPointers = std::vector<const char *>();
            searchPathsUtf8.reserve(searchPaths.size());
            searchPathPointers.reserve(searchPaths.size());
            for (const auto &path : searchPaths)
                searchPathsUtf8.push_back(path.toUtf8());
            for (const auto &path : searchPathsUtf8)
                searchPathPointers.push_back(path.constData());

            auto sessionDesc = slang::SessionDesc{};
            sessionDesc.targets = &target;
            sessionDesc.targetCount = 1;
            sessionDesc.searchPaths = searchPathPointers.data();
            sessionDesc.searchPathCount = searchPathPointers.size();

            auto session = Slang::ComPtr<slang::ISession>();
            if (SLANG_FAILED(
                    global.createSession(sessionDesc, session.writeRef()))) {
                messages.insert(input.itemId, MessageType::ShaderError,
                    "Creating Slang compiler session failed");
                return {};
            }

            auto source = quoteLineDirectiveFileNumbers(
                input.sources.join('\n'), input.fileNames);
            const auto sourceUtf8 = source.toUtf8();
            const auto moduleName = QStringLiteral("gpupad_%1_%2")
                                        .arg(input.itemId)
                                        .arg(inputIndex)
                                        .toUtf8();
            const auto modulePath = (input.fileNames.isEmpty()
                    ? QStringLiteral("shader.slang")
                    : input.fileNames.front())
                                        .toUtf8();

            auto diagnostics = Slang::ComPtr<slang::IBlob>();
            auto module = Slang::ComPtr<slang::IModule>();
            module = session->loadModuleFromSourceString(
                moduleName.constData(), modulePath.constData(),
                sourceUtf8.constData(), diagnostics.writeRef());
            addDiagnostics(diagnostics, input.itemId, input.fileNames,
                !module, messages);
            if (!module) {
                if (!diagnostics)
                    messages.insert(input.itemId, MessageType::ShaderError,
                        "Loading Slang module failed");
                return {};
            }

            auto entryPoint = Slang::ComPtr<slang::IEntryPoint>();
            diagnostics.setNull();
            const auto findResult = module->findAndCheckEntryPoint(
                qUtf8Printable(input.entryPoint), stage,
                entryPoint.writeRef(), diagnostics.writeRef());
            if (!checkResult(findResult, diagnostics, input.itemId,
                    input.fileNames,
                    QStringLiteral("Slang entry point '%1' was not found")
                        .arg(input.entryPoint),
                    messages)
                || !entryPoint)
                return {};

            const auto components = std::array<slang::IComponentType *, 2>{
                module.get(), entryPoint.get()
            };
            auto program = Slang::ComPtr<slang::IComponentType>();
            diagnostics.setNull();
            const auto composeResult = session->createCompositeComponentType(
                components.data(), components.size(), program.writeRef(),
                diagnostics.writeRef());
            if (!checkResult(composeResult, diagnostics, input.itemId,
                    input.fileNames, "Composing Slang program failed", messages)
                || !program)
                return {};

            auto linkedProgram = Slang::ComPtr<slang::IComponentType>();
            diagnostics.setNull();
            const auto linkResult = program->link(
                linkedProgram.writeRef(), diagnostics.writeRef());
            if (!checkResult(linkResult, diagnostics, input.itemId,
                    input.fileNames, "Linking Slang program failed", messages)
                || !linkedProgram)
                return {};

            auto code = Slang::ComPtr<slang::IBlob>();
            diagnostics.setNull();
            const auto codeResult = linkedProgram->getEntryPointCode(
                0, 0, code.writeRef(), diagnostics.writeRef());
            if (!checkResult(codeResult, diagnostics, input.itemId,
                    input.fileNames, "Generating Slang SPIR-V failed", messages)
                || !code)
                return {};

            if (code->getBufferSize() % sizeof(uint32_t) != 0) {
                messages.insert(input.itemId, MessageType::ShaderError,
                    "Slang produced invalid SPIR-V byte size");
                return {};
            }

            auto spirv = Spirv(code->getBufferSize() / sizeof(uint32_t));
            std::memcpy(spirv.data(), code->getBufferPointer(),
                code->getBufferSize());
            return spirv;
        }
    } // namespace

    std::map<Shader::ShaderType, Spirv> compileSpirv_Slang(
        const Session &session, const std::vector<Input> &inputs,
        ItemId programItemId, MessageList &messages)
    {
        if (session.renderer != Session::Renderer::Vulkan) {
            messages.insert(programItemId, MessageType::FeatureNotSupported,
                "Slang compilation is currently supported only for Vulkan");
            return {};
        }

        auto global = Slang::ComPtr<slang::IGlobalSession>();
        if (SLANG_FAILED(slang::createGlobalSession(global.writeRef()))) {
            messages.insert(
                programItemId, MessageType::ShaderCompilerNotAvailable);
            return {};
        }

        auto stages = std::map<Shader::ShaderType, Spirv>();
        for (auto i = 0; i < static_cast<int>(inputs.size()); ++i) {
            auto spirv =
                compileInput(*global, session, inputs[i], i, messages);
            if (spirv.empty())
                return {};
            stages[inputs[i].shaderType] = std::move(spirv);
        }
        return stages;
    }
} // namespace ShaderCompiler

#else // !defined(SLANG_ENABLED)

namespace ShaderCompiler {
    std::map<Shader::ShaderType, Spirv> compileSpirv_Slang(
        const Session &, const std::vector<Input> &, ItemId programItemId,
        MessageList &messages)
    {
        messages.insert(
            programItemId, MessageType::ShaderCompilerNotAvailable);
        return {};
    }
} // namespace ShaderCompiler

#endif // !defined(SLANG_ENABLED)
