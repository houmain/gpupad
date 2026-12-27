#pragma once
#if defined(D3D_ENABLED)

#  include "D3DPrintf.h"
#  include <map>
#  include "render/ShaderBase.h"

class D3DShader : public ShaderBase
{
public:
    D3DShader(Shader::ShaderType type, const QList<const Shader *> &shaders,
        const Session &session);

    bool validate() override;
    Reflection getReflection() override;
    bool compile(PrintfBase &printf);
    const ComPtr<ID3DBlob> &binary() const { return mBinary; }
    ID3D12ShaderReflection *d3dReflection() const
    {
        return mD3DReflection.Get();
    }
    QString combinedTextureName(UINT space, UINT binding) const
    {
        const auto it = mCombinedTextures.find({ space, binding });
        return it == mCombinedTextures.end() ? QString{} : it->second;
    }
    const Reflection &reflection() const { return mReflection; }

private:
    QStringList preprocessorDefinitions() const override;
    bool compile(const Session &session, const QString &source);

    ComPtr<ID3DBlob> mBinary;
    ComPtr<ID3D12ShaderReflection> mD3DReflection;
    Reflection mReflection;
    std::map<std::pair<UINT, UINT>, QString> mCombinedTextures;
};

Reflection generateSpirvReflection(Shader::ShaderType shaderType,
    const Reflection &spirvReflection, ID3D12ShaderReflection *reflection);

#endif // D3D_ENABLED
