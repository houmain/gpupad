
#include "ShaderBase.h"
#include "Reflection.h"
#include "FileCache.h"
#include "FileDialog.h"
#include "Singletons.h"
#include "ShaderCompiler.h"
#include <QFileInfo>
#include <QRegularExpression>

namespace {
    bool removeVersion(QString *source, QString *maxVersion)
    {
        static const auto regex = QRegularExpression("(^\\s*#version[^\n]*\n?)",
            QRegularExpression::MultilineOption);

        for (auto match = regex.match(*source); match.hasMatch();
            match = regex.match(*source)) {
            *maxVersion = qMax(*maxVersion, match.captured().trimmed());
            source->remove(match.capturedStart(), match.capturedLength());
            return true;
        }
        return false;
    }

    bool isUsingIncludeExtension(const QString &source)
    {
        static const auto regex = QRegularExpression(
            "(^\\s*#extension\\s+GL_GOOGLE_include_directive)",
            QRegularExpression::MultilineOption);
        return regex.match(source).hasMatch();
    }

    void removeExtensions(QString *source, QString *extensions)
    {
        static const auto regex =
            QRegularExpression("(^\\s*#extension[^\n\r]*)([\n\r])+",
                QRegularExpression::MultilineOption);

        for (auto match = regex.match(*source); match.hasMatch();
            match = regex.match(*source)) {
            *extensions += match.captured();
            source->remove(match.capturedStart(1), match.capturedLength(1));
        }
    }

    int countLines(const QString &source, int offset = -1)
    {
        auto end = source.size();
        if (offset >= 0)
            end = qMin(source.size(), offset);
        auto line = 1;
        for (auto i = 0; i < end; ++i)
            if (source[i] == '\n')
                ++line;
        return line;
    }

    void insertAfterExtensions(QString &source, const QString &text)
    {
        // find first line which is not a comment, directive or empty
        static const auto regex = QRegularExpression("^(?!.*#|.*\\/|\\s+).*$",
            QRegularExpression::MultilineOption);
        const auto match = regex.match(source);
        const auto position = (match.hasMatch() ? match.capturedStart() : 0);
        const auto lineNo = countLines(source, position);
        source.insert(position, text + QString("#line %1\n").arg(lineNo));
    }

    QString substituteIncludes(QString source, const QString &fileName,
        QStringList *usedFileNames, ItemId itemId, MessageList &messages,
        const QString &includePaths, QString *maxVersion = nullptr,
        QString *extensions = nullptr, int recursionDepth = 0)
    {
        if (usedFileNames && !usedFileNames->contains(fileName)) {
            usedFileNames->append(fileName);
        } else if (recursionDepth++ > 3) {
            messages.insert(itemId, MessageType::RecursiveInclude, fileName,
                fileName, 0);
            return {};
        }
        const auto fileNo =
            (usedFileNames ? usedFileNames->indexOf(fileName) : 0);
        const auto versionRemoved =
            (maxVersion ? removeVersion(&source, maxVersion) : false);

        if (isUsingIncludeExtension(source))
            return source;

        if (extensions)
            removeExtensions(&source, extensions);

        auto linesInserted = (versionRemoved ? -1 : 0);
        static const auto regex = QRegularExpression(R"(^\s*#include([^\n]*))",
            QRegularExpression::MultilineOption);
        for (auto match = regex.match(source); match.hasMatch();
            match = regex.match(source)) {

            const auto lineNo = countLines(source, match.capturedStart());

            source.remove(match.capturedStart(), match.capturedLength());
            auto include = match.captured(1).trimmed();
            if ((include.startsWith('<') && include.endsWith('>'))
                || (include.startsWith('"') && include.endsWith('"'))) {
                include = include.mid(1, include.size() - 2);

                const auto includeFileName =
                    resolveIncludePath(fileName, include, includePaths);
                auto includeSource = QString();
                if (Singletons::fileCache().getSource(includeFileName,
                        &includeSource)) {
                    const auto includableSource =
                        QString("%1\n#line %2 %3\n")
                            .arg(substituteIncludes(includeSource,
                                includeFileName, usedFileNames, itemId,
                                messages, includePaths, maxVersion, extensions,
                                recursionDepth))
                            .arg(lineNo - linesInserted)
                            .arg(fileNo);
                    source.insert(match.capturedStart(), includableSource);
                    linesInserted += countLines(includableSource) - 1;
                } else {
                    messages.insert(itemId, MessageType::IncludableNotFound,
                        include, fileName, lineNo);
                }
            } else {
                messages.insert(itemId,
                    MessageType::InvalidIncludeDirective, fileName, fileName,
                    lineNo);
            }
        }
        return QString("#line %1 %2\n")
                   .arg(versionRemoved ? 2 : 1)
                   .arg(fileNo ? QString::number(fileNo) : "")
            + source;
    }

    void appendLines(QString &dest, const QString &source)
    {
        if (source.isEmpty())
            return;
        if (!dest.isEmpty())
            dest += "\n";
        dest += source;
    }

    QString completeFunctionName(const QString &source, const QString &prefix)
    {
        for (auto begin = source.indexOf(prefix); begin > 0;
            begin = source.indexOf(prefix, begin + 1)) {
            // must be beginning of word
            if (!source[begin - 1].isSpace())
                continue;

            // must not follow struct
            if (source.mid(std::max(static_cast<int>(begin) - 10, 0), 10)
                    .contains("struct"))
                continue;

            // complete word
            auto it = begin;
            while (it < source.size()
                && (source[it].isLetterOrNumber() || source[it] == '_'))
                ++it;

            // ( must follow
            if (it == source.size() || source[it] != '(')
                continue;

            return source.mid(begin, it - begin);
        }
        return {};
    }

    QString findHLSLEntryPoint(Shader::ShaderType shaderType,
        const QString &source)
    {
        const auto prefix = [&]() {
            switch (shaderType) {
            default:
            case Shader::ShaderType::Fragment:       return "PS";
            case Shader::ShaderType::Vertex:         return "VS";
            case Shader::ShaderType::Geometry:       return "GS";
            case Shader::ShaderType::TessControl:    return "HS";
            case Shader::ShaderType::TessEvaluation: return "DS";
            case Shader::ShaderType::Compute:        return "CS";
            }
        }();
        return completeFunctionName(source, prefix);
    }

    QString getEntryPoint(const QString &entryPoint,
        Session::ShaderLanguage language, Shader::ShaderType shaderType,
        const QString &source)
    {
        if (!entryPoint.isEmpty())
            return entryPoint;

        if (language == Session::ShaderLanguage::HLSL)
            if (auto found = findHLSLEntryPoint(shaderType, source);
                !found.isEmpty())
                return found;

        return "main";
    }
} // namespace

QString resolveIncludePath(const QString &currentFile, const QString &relative,
    const QString &includePaths)
{
    const auto workdir = QFileInfo(currentFile).dir();
    auto absolute = workdir.absoluteFilePath(relative);
    if (!QFile::exists(absolute))
        for (auto path : includePaths.split('\n'))
            if (path = path.trimmed(); !path.isEmpty()) {
                path = workdir.absoluteFilePath(path) + '/' + relative;
                if (QFile::exists(path)) {
                    absolute = path;
                    break;
                }
            }
    return toNativeCanonicalFilePath(absolute);
}

bool shaderSessionSettingsDiffer(const Session &a, const Session &b)
{
    const auto hasShaderCompiler =
        (a.shaderCompiler != Session::ShaderCompiler::Driver
            || a.renderer == Session::Renderer::Vulkan);
    if (hasShaderCompiler
        && a.shaderCompilerSettings != b.shaderCompilerSettings)
        return true;

    const auto common = [](const Session &a) {
        return std::tie(a.renderer, a.apiVersion, a.shaderCompiler,
            a.shaderLanguage, a.shaderPreamble, a.shaderIncludePaths);
    };
    return common(a) != common(b);
}

ShaderBase::ShaderBase(Shader::ShaderType type,
    const QList<const Shader *> &shaders, const Session &session)
    : mSession(session)
{
    Q_ASSERT(!shaders.isEmpty());
    mType = type;
    mItemId = shaders.front()->id;
    mPreamble = session.shaderPreamble;
    mIncludePaths = session.shaderIncludePaths;

    for (const Shader *shader : shaders) {
        auto source = QString();
        if (!Singletons::fileCache().getSource(shader->fileName, &source))
            mMessages.insert(shader->id, MessageType::LoadingFileFailed,
                shader->fileName);

        mFileNames += shader->fileName;
        mSources += source + "\n";
        if (!shader->entryPoint.isEmpty())
            mEntryPoint = shader->entryPoint;
        appendLines(mPreamble, shader->preamble);
        appendLines(mIncludePaths, shader->includePaths);
    }

    mEntryPoint = getEntryPoint(mEntryPoint, mSession.shaderLanguage, mType,
        mSources.first());
}

bool ShaderBase::operator==(const ShaderBase &rhs) const
{
    // TODO: check included files for modifications
    if (shaderSessionSettingsDiffer(mSession, rhs.mSession))
        return false;

    const auto tie = [](const ShaderBase &a) {
        return std::tie(a.mType, a.mSources, a.mFileNames, a.mEntryPoint,
            a.mPreamble, a.mIncludePaths);
    };
    return tie(*this) == tie(rhs);
}

QStringList ShaderBase::preprocessorDefinitions() const
{
    auto definitions = QStringList();
    definitions.append("GPUPAD 1");
    switch (mSession.shaderCompiler) {
    case Session::ShaderCompiler::Driver: break;
    case Session::ShaderCompiler::glslang:
        definitions.append("GPUPAD_GLSLANG 1");
        break;
    case Session::ShaderCompiler::D3DCompiler:
        definitions.append("GPUPAD_D3DCOMPILER 1");
        break;
    case Session::ShaderCompiler::DXC:
        definitions.append("GPUPAD_DXC 1");
        break;
    case Session::ShaderCompiler::Slang:
        definitions.append("GPUPAD_SLANG 1");
        break;
    }
    return definitions;
}

QStringList ShaderBase::getPatchedSources(PrintfBase &printf,
    QStringList *usedFileNames)
{
    return (mSession.shaderLanguage == Session::ShaderLanguage::GLSL
            ? getPatchedSourcesGLSL(printf, usedFileNames)
            : getPatchedSourcesHLSL(printf, usedFileNames));
}

QStringList ShaderBase::getPatchedSourcesGLSL(PrintfBase &printf,
    QStringList *usedFileNames)
{
    if (mSources.isEmpty())
        return {};

    auto maxVersion = QString();
    auto sources = QStringList();
    auto extensions = QString();
    for (auto i = 0; i < mSources.size(); ++i)
        sources += substituteIncludes(mSources[i], mFileNames[i], usedFileNames,
            mItemId, mMessages, mIncludePaths, &maxVersion,
            (i > 0 ? &extensions : nullptr));

    for (auto i = 0; i < sources.size(); ++i)
        sources[i] = printf.patchSource(mType, mFileNames[i], sources[i]);

    if (printf.isUsed(mType)) {
        const auto explicitBinding =
            (mSession.renderer == Session::Renderer::Vulkan);
        const auto set = (explicitBinding ? 4 : -1);
        const auto binding = (explicitBinding ? 8 : -1);
        insertAfterExtensions(sources.front(),
            PrintfBase::preambleGLSL(set, binding));
        maxVersion = std::max(maxVersion, PrintfBase::requiredVersionGLSL());
    }

    if (!mPreamble.isEmpty()) {
        const auto preamble = substituteIncludes(mPreamble, mFileNames.front(),
            usedFileNames, mItemId, mMessages, mIncludePaths);
        sources.front().prepend("#line 1\n" + preamble + "\n");
    }

    const auto definitions = preprocessorDefinitions();
    for (const auto &definition : definitions)
        sources.front().prepend("#define " + definition + "\n");

    sources.front().prepend(extensions);

    if (maxVersion.isEmpty()) {
        maxVersion = "#version 450";
        for (const auto &source : std::as_const(sources))
            if (source.contains("gl_FragColor")) {
                maxVersion = "#version 120";
                break;
            }
    }
    sources.front().prepend(maxVersion + "\n");
    return sources;
}

QStringList ShaderBase::getPatchedSourcesHLSL(PrintfBase &printf,
    QStringList *usedFileNames)
{
    if (mSources.isEmpty())
        return {};

    auto sources = QStringList();
    if (usedFileNames) {
        for (auto i = 0; i < mSources.size(); ++i)
            sources += substituteIncludes(mSources[i], mFileNames[i],
                usedFileNames, mItemId, mMessages, mIncludePaths);
    } else {
        sources = mSources;
        sources.front().prepend("#line 1\n");
    }

    for (auto i = 0; i < sources.size(); ++i)
        sources[i] = printf.patchSource(mType, mFileNames[i], sources[i]);

    if (printf.isUsed(mType))
        sources.front().prepend(PrintfBase::preambleHLSL());

    if (!mPreamble.isEmpty())
        sources.front().prepend("#line 1\n" + mPreamble + "\n");

    const auto definitions = preprocessorDefinitions();
    for (const auto &definition : definitions)
        sources.front().prepend("#define " + definition + "\n");

    return sources;
}

ShaderCompiler::Input ShaderBase::getShaderCompilerInput(PrintfBase &printf)
{
    auto usedFileNames = QStringList();
    auto patchedSources = getPatchedSources(printf, &usedFileNames);
    return ShaderCompiler::Input{
        mType,
        patchedSources,
        usedFileNames,
        mEntryPoint,
        mIncludePaths,
        mItemId,
    };
}

bool ShaderBase::validate()
{
    const auto spirv = compileSpirv();
    return !spirv.empty();
}

Reflection ShaderBase::getReflection()
{
    return Reflection(compileSpirv());
}

Spirv ShaderBase::compileSpirv(PrintfBase &printf)
{
    auto input = getShaderCompilerInput(printf);
    auto stages =
        ShaderCompiler::compileSpirv(mSession, { input }, mItemId, mMessages);
    return stages[mType];
}

Spirv ShaderBase::compileSpirv()
{
    auto printf = RemoveShaderPrintf();
    return compileSpirv(printf);
}

QString ShaderBase::generateGLSL()
{
    return ShaderCompiler::generateGLSL(compileSpirv(), mItemId, mMessages);
}

QString ShaderBase::generateHLSL()
{
    return ShaderCompiler::generateHLSL(compileSpirv(), mItemId, mMessages);
}
QString ShaderBase::disassemble()
{
    return ShaderCompiler::disassemble(compileSpirv());
}

QString ShaderBase::preprocess()
{
    if (mSession.shaderLanguage == Session::ShaderLanguage::Slang) {
        mMessages.insert(mItemId, MessageType::NotImplemented,
            "Preprocessing Slang shaders");
        return {};
    }
    auto usedFileNames = QStringList();
    auto printf = RemoveShaderPrintf();
    auto patchedSources = getPatchedSources(printf, &usedFileNames);
    return ShaderCompiler::preprocess(mSession, mType, patchedSources,
        usedFileNames, mEntryPoint, mItemId, mIncludePaths, mMessages);
}

QString ShaderBase::generateGLSLangAST()
{
    if (mSession.shaderLanguage == Session::ShaderLanguage::Slang) {
        mMessages.insert(mItemId, MessageType::NotImplemented,
            "Generating a glslang AST for Slang shaders");
        return {};
    }
    auto usedFileNames = QStringList();
    auto printf = RemoveShaderPrintf();
    auto patchedSources = getPatchedSources(printf, &usedFileNames);
    return ShaderCompiler::generateAST(mSession, mType, patchedSources,
        usedFileNames, mEntryPoint, mItemId, mIncludePaths, mMessages);
}
