#pragma once

#include "PrintfBase.h"
#include "ShaderCompiler.h"
#include "Reflection.h"

class ShaderBase
{
public:
    ShaderBase(Shader::ShaderType type, const QList<const Shader *> &shaders,
        const Session &session);
    virtual ~ShaderBase() = default;

    bool operator==(const ShaderBase &rhs) const;
    ItemId itemId() const { return mItemId; }
    Shader::ShaderType type() const { return mType; }
    const QStringList &sources() const { return mSources; }
    const QStringList &fileNames() const { return mFileNames; }
    const QString &entryPoint() const { return mEntryPoint; }
    MessageList resetMessages() { return std::exchange(mMessages, {}); }
    ShaderCompiler::Input getShaderCompilerInput(PrintfBase &printf);
    virtual bool validate();
    virtual Reflection getReflection();
    Spirv compileSpirv();
    QString preprocess();
    QString generateGLSL();
    QString generateHLSL();
    QString disassemble();
    QString generateGLSLangAST();

protected:
    virtual QStringList preprocessorDefinitions() const;
    Spirv compileSpirv(PrintfBase &printf);
    QStringList getPatchedSources(PrintfBase &printf,
        QStringList *usedFileNames);
    QStringList getPatchedSourcesGLSL(PrintfBase &printf,
        QStringList *usedFileNames);
    QStringList getPatchedSourcesHLSL(PrintfBase &printf,
        QStringList *usedFileNames = nullptr);

    ItemId mItemId{};
    MessageList mMessages;
    QStringList mFileNames;
    QStringList mSources;
    QString mPreamble;
    QString mIncludePaths;
    Shader::ShaderType mType{};
    QString mEntryPoint;
    Session mSession{};
};

QString resolveIncludePath(const QString &currentFile, const QString &relative,
    const QString &includePaths);
bool shaderSessionSettingsDiffer(const Session &a, const Session &b);

// A task shader, when present, receives the dispatched mesh workgroups.
template <typename T>
const T *dispatchShader(const std::vector<T> &shaders)
{
    const T *mesh = nullptr;
    for (const auto &shader : shaders) {
        const auto type = shader.type();
        if (type == Shader::ShaderType::Compute || type == Shader::ShaderType::Task)
            return &shader;
        if (type == Shader::ShaderType::Mesh)
            mesh = &shader;
    }
    return mesh;
}
