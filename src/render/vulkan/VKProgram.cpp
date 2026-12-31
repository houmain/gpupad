#include "VKProgram.h"
#include <QRegularExpression>

namespace {
    bool isRaytracingProgram(const Program &program)
    {
        for (const auto &item : program.items)
            if (auto shader = castItem<Shader>(item))
                if (shader->shaderType == Shader::ShaderType::RayGeneration)
                    return true;
        return false;
    }
} // namespace

VKProgram::VKProgram(const Program &program, const Session &session)
    : mItemId(program.id)
    , mSession(session)
{
    mUsedItems += program.id;
    mUsedItems += session.id;
    mCompileShadersSeparately = isRaytracingProgram(program)
        || (session.shaderLanguage == Session::ShaderLanguage::HLSL
            && session.shaderCompiler == Session::ShaderCompiler::glslang);

    if (mCompileShadersSeparately) {
        for (const auto &item : program.items)
            if (auto shader = castItem<Shader>(item)) {
                mUsedItems += shader->id;
                const auto type = shader->shaderType;
                const auto list = QList<const Shader *>{ shader };
                (type == Shader::ShaderType::Includable ? mIncludableShaders
                                                        : mShaders)
                    .emplace_back(type, list, session);
            }
    } else {
        // create one Shader per stage
        auto shaders = std::map<Shader::ShaderType, QList<const Shader *>>();
        for (const auto &item : program.items)
            if (auto shader = castItem<Shader>(item)) {
                mUsedItems += shader->id;
                shaders[shader->shaderType].append(shader);
            }

        for (const auto &[type, list] : shaders)
            (type == Shader::ShaderType::Includable ? mIncludableShaders
                                                    : mShaders)
                .emplace_back(type, list, session);
    }

    for (auto i = 0; i < static_cast<int>(mShaders.size()); ++i)
        mShaders[i].setShaderIndex(i);
}

bool VKProgram::operator==(const VKProgram &rhs) const
{
    return (std::tie(mShaders, mIncludableShaders)
            == std::tie(rhs.mShaders, rhs.mIncludableShaders)
        && !shaderSessionSettingsDiffer(mSession, rhs.mSession));
}

bool VKProgram::link(VKContext &context)
{
    if (mFailed)
        return false;
    if (!mReflection.empty())
        return true;

    const auto createShader = [&](VKShader &shader, const auto &spirv) {
        if (!shader.create(context.device, spirv)) {
            mFailed = true;
            return false;
        }
        mReflection[shader.getShaderStage().stage] = shader.reflection();
        return true;
    };
    if (mCompileShadersSeparately) {
        for (auto &shader : mShaders) {
            auto inputs = std::vector<ShaderCompiler::Input>();
            inputs.push_back(shader.getShaderCompilerInput(mPrintf));

            auto stages = ShaderCompiler::compileSpirv(mSession, inputs,
                mItemId, mLinkMessages);
            if (stages.empty()) {
                mFailed = true;
                return false;
            }
            if (!createShader(shader, stages[shader.type()]))
                return false;
        }
    } else {
        auto inputs = std::vector<ShaderCompiler::Input>();
        for (auto &shader : mShaders)
            inputs.push_back(shader.getShaderCompilerInput(mPrintf));

        auto stages = ShaderCompiler::compileSpirv(mSession, inputs, mItemId,
            mLinkMessages);
        if (stages.empty()) {
            mFailed = true;
            return false;
        }
        for (auto &shader : mShaders) {
            if (!createShader(shader, stages[shader.type()]))
                return false;
        }
    }
    if (const auto shader = dispatchShader(mShaders);
        shader && shader->reflection()) {
        const auto stage = shader->getShaderStage();
        if (const auto entry = spvReflectGetEntryPoint(&*shader->reflection(),
                stage.entryPoint.c_str())) {
            const auto [x, y, z] = entry->local_size;
            constexpr auto spec = uint32_t(SPV_REFLECT_EXECUTION_MODE_SPEC_CONSTANT);
            if (x != spec && y != spec && z != spec)
                mLocalSize = { x, y, z };
        }
    }
    return true;
}

std::vector<KDGpu::ShaderStage> VKProgram::getShaderStages()
{
    auto stages = std::vector<KDGpu::ShaderStage>();
    for (const auto &shader : mShaders)
        stages.push_back(shader.getShaderStage());
    return stages;
}

const VKShader *VKProgram::getShader(ItemId itemId) const
{
    for (const auto &shader : mShaders)
        if (shader.itemId() == itemId)
            return &shader;
    return nullptr;
}
