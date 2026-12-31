#include "GLTexture.h"
#include "GLBuffer.h"
#include <QScopeGuard>
#include <cmath>
#include <cstdint>

namespace {
    using TF = Texture::Format;
    using TT = Texture::Target;

    GLObject createFramebuffer(GLContext &gl, GLuint textureId,
        GLenum attachment)
    {
        const auto createFBO = [&]() {
            auto fbo = GLuint{ };
            gl.glCreateFramebuffers(1, &fbo);
            return fbo;
        };
        const auto freeFBO = [](GLContext &gl, GLuint fbo) {
            gl.glDeleteFramebuffers(1, &fbo);
        };

        auto fbo = GLObject(&gl, createFBO(), freeFBO);
        gl.glNamedFramebufferTexture(fbo, attachment, textureId, 0);
        if (attachment != GL_COLOR_ATTACHMENT0) {
            gl.glNamedFramebufferDrawBuffer(fbo, GL_NONE);
            gl.glNamedFramebufferReadBuffer(fbo, GL_NONE);
        }
        if (gl.glCheckNamedFramebufferStatus(fbo, GL_FRAMEBUFFER)
            != GL_FRAMEBUFFER_COMPLETE)
            fbo.reset();
        return fbo;
    }

    bool resolveTexture(GLContext &gl, GLuint sourceTextureId,
        GLuint destTextureId, int width, int height, Texture::Format format)
    {
        auto blitMask = GLbitfield{ };
        auto attachment = GLenum{ };
        switch (format) {
        default:
            blitMask = GL_COLOR_BUFFER_BIT;
            attachment = GL_COLOR_ATTACHMENT0;
            break;

        case TF::D16:
        case TF::D24:
        case TF::D32:
        case TF::D32F:
            blitMask = GL_DEPTH_BUFFER_BIT;
            attachment = GL_DEPTH_ATTACHMENT;
            break;

        case TF::S8:
            blitMask = GL_STENCIL_BUFFER_BIT;
            attachment = GL_STENCIL_ATTACHMENT;
            break;

        case TF::D24S8:
        case TF::D32FS8X24:
            blitMask = GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
            attachment = GL_DEPTH_STENCIL_ATTACHMENT;
            break;
        }
        const auto sourceFbo =
            createFramebuffer(gl, sourceTextureId, attachment);
        const auto destFbo = createFramebuffer(gl, destTextureId, attachment);
        if (!sourceFbo || !destFbo)
            return false;

        gl.glBlitNamedFramebuffer(sourceFbo, destFbo, 0, 0, width, height, 0, 0,
            width, height, blitMask, GL_NEAREST);
        return (glGetError() == GL_NO_ERROR);
    }

    bool uploadMultisample(GLContext &gl, const TextureData &data,
        Texture::Target target, int samples, GLuint textureId)
    {
        gl.glBindTexture(target, textureId);
        if (target == TT::Target2DMultisample) {
            gl.glTexImage2DMultisample(target, samples, data.format(),
                data.width(), data.height(), GL_FALSE);

            // upload single sample and resolve
            auto singleSampleTextureId = GLuint{ };
            const auto cleanup = qScopeGuard(
                [&] { gl.glDeleteTextures(1, &singleSampleTextureId); });
            return (data.uploadGL(&singleSampleTextureId)
                && resolveTexture(gl, singleSampleTextureId, textureId,
                    data.width(), data.height(), data.format()));
        } else {
            Q_ASSERT(target == TT::Target2DMultisampleArray);
            gl.glTexImage3DMultisample(target, samples, data.format(),
                data.width(), data.height(), data.layers(), GL_FALSE);

            // TODO: upload
        }
        Q_ASSERT(!"not implemented");
        return false;
    }

    bool download(GLContext &gl, TextureData &data, Texture::Target target,
        GLuint textureId)
    {
        gl.glBindTexture(target, textureId);
        for (auto level = 0; level < data.levels(); ++level) {
            if (data.isCompressed()) {
                auto size = GLint{ };
                gl.glGetTexLevelParameteriv(target, level,
                    GL_TEXTURE_COMPRESSED_IMAGE_SIZE, &size);
                if (glGetError() != GL_NO_ERROR
                    || size > data.getImageSize(level))
                    return false;
                gl.glGetCompressedTexImage(target, level,
                    data.getWriteonlyData(level, 0, 0));
            } else {
                gl.glGetTexImage(target, level, data.pixelFormat(),
                    data.pixelType(), data.getWriteonlyData(level, 0, 0));
            }
        }
        return (glGetError() == GL_NO_ERROR);
    }

    bool downloadCubemap(GLContext &gl, TextureData &data,
        Texture::Target target, GLuint textureId)
    {
        // TODO: download
        Q_ASSERT(!"not implemented");
        return true;
    }

    bool downloadMultisample(GLContext &gl, TextureData &data,
        Texture::Target target, GLuint textureId)
    {
        if (target == TT::Target2DMultisample) {
            // create single sample texture (=upload), resolve, download
            auto singleSampleTextureId = GLuint{ };
            const auto cleanup = qScopeGuard(
                [&] { gl.glDeleteTextures(1, &singleSampleTextureId); });
            if (!data.uploadGL(&singleSampleTextureId)
                || !resolveTexture(gl, textureId, singleSampleTextureId,
                    data.width(), data.height(), data.format())
                || !download(gl, data, TT::Target2D, singleSampleTextureId))
                return false;

            return true;
        } else {
            Q_ASSERT(target == TT::Target2DMultisampleArray);
            // TODO: download
        }
        Q_ASSERT(!"not implemented");
        return false;
    }

} // namespace

bool GLTexture::operator==(const GLTexture &rhs) const
{
    return (TextureBase::operator==(rhs)
        && mTextureBuffer == rhs.mTextureBuffer);
}

bool GLTexture::upload(GLContext &gl, const TextureData &data,
    Texture::Target target, int samples, GLuint *textureId)
{
    Q_ASSERT(target && textureId);
    if (data.isNull())
        return false;

    auto cleanup = qScopeGuard([&] {
        gl.glDeleteTextures(1, textureId);
        *textureId = GL_NONE;
    });

    if (!*textureId) {
        gl.glGenTextures(1, textureId);
    } else {
        cleanup.dismiss();
    }

    if (isMultisampleTarget(target)) {
        if (!uploadMultisample(gl, data, target, samples, *textureId))
            return false;
    } else {
        if (!data.uploadGL(textureId))
            return false;
    }
    cleanup.dismiss();
    return true;
}

bool GLTexture::download(GLContext &gl, TextureData &data,
    Texture::Target target, GLuint textureId)
{
    Q_ASSERT(glGetError() == GL_NO_ERROR);

    if (isMultisampleTarget(target))
        return downloadMultisample(gl, data, target, textureId);

    if (isCubemapTarget(target))
        return downloadCubemap(gl, data, target, textureId);

    return ::download(gl, data, target, textureId);
}

GLTexture::GLTexture(const Texture &texture, GLRenderSession &renderSession)
    : TextureBase(texture, renderSession)
{
}

GLTexture::GLTexture(const Buffer &buffer, GLBuffer *textureBuffer,
    Texture::Format format, GLRenderSession &renderSession)
    : TextureBase(buffer, format, renderSession)
    , mTextureBuffer(textureBuffer)
{
}

GLTexture::GLTexture(TextureData data, int samples, ItemId itemId)
    : TextureBase(std::move(data), samples, itemId)
{
}

GLuint GLTexture::getReadOnlyTextureId(GLContext &gl)
{
    reload(gl, false);
    createTexture(gl);
    upload(gl);
    return mTextureObject;
}

GLuint GLTexture::getReadWriteTextureId(GLContext &gl)
{
    reload(gl, true);
    createTexture(gl);
    upload(gl);
    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::BottomToTop);
    return mTextureObject;
}

bool GLTexture::clear(GLContext &gl, std::array<double, 4> color, double depth,
    int stencil)
{
    const auto dataType = getTextureDataType(mFormat);
    if (target() == TT::TargetBuffer || dataType == TextureDataType::Compressed)
        return false;

    const auto textureId = getReadWriteTextureId(gl);
    if (!textureId)
        return false;

    if (mKind.depth && mKind.stencil) {
        struct DepthStencilValue
        {
            GLfloat depth;
            GLuint stencil;
        };
        const auto value = DepthStencilValue{ static_cast<GLfloat>(depth),
            static_cast<GLuint>(stencil) };
        gl.glClearTexImage(textureId, 0, GL_DEPTH_STENCIL,
            GL_FLOAT_32_UNSIGNED_INT_24_8_REV, &value);
    } else if (mKind.depth) {
        const auto value = static_cast<GLfloat>(depth);
        gl.glClearTexImage(textureId, 0, GL_DEPTH_COMPONENT, GL_FLOAT, &value);
    } else if (mKind.stencil) {
        const auto value = static_cast<GLuint>(stencil);
        gl.glClearTexImage(textureId, 0, GL_STENCIL_INDEX, GL_UNSIGNED_INT,
            &value);
    } else {
        const auto sampleType = getTextureSampleType(mFormat);

        // input is converted like texture data, so sRGB color values must remain encoded here
        if (sampleType != TextureSampleType::Normalized_sRGB)
            transformClearColor(color, sampleType);

        const auto clearFormat = [](int components, bool integer) {
            switch (components) {
            case 1:
                return static_cast<GLenum>(integer ? GL_RED_INTEGER : GL_RED);
            case 2: return static_cast<GLenum>(integer ? GL_RG_INTEGER : GL_RG);
            case 3:
                return static_cast<GLenum>(integer ? GL_RGB_INTEGER : GL_RGB);
            default:
                return static_cast<GLenum>(integer ? GL_RGBA_INTEGER : GL_RGBA);
            }
        };
        const auto componentCount = getTextureComponentCount(mFormat);

        switch (sampleType) {
        case TextureSampleType::Normalized:
        case TextureSampleType::Normalized_sRGB:
        case TextureSampleType::Float:           {
            const auto values = std::array<float, 4>{
                static_cast<float>(color[0]), static_cast<float>(color[1]),
                static_cast<float>(color[2]), static_cast<float>(color[3])
            };
            gl.glClearTexImage(textureId, 0, clearFormat(componentCount, false),
                GL_FLOAT, values.data());
            break;
        }

        case TextureSampleType::Uint8:
        case TextureSampleType::Uint16:
        case TextureSampleType::Uint32:
        case TextureSampleType::Uint_10_10_10_2: {
            const auto values = std::array<GLuint, 4>{
                static_cast<GLuint>(color[0]), static_cast<GLuint>(color[1]),
                static_cast<GLuint>(color[2]), static_cast<GLuint>(color[3])
            };
            gl.glClearTexImage(textureId, 0, clearFormat(componentCount, true),
                GL_UNSIGNED_INT, values.data());
            break;
        }

        case TextureSampleType::Int8:
        case TextureSampleType::Int16:
        case TextureSampleType::Int32: {
            const auto values = std::array<GLint, 4>{
                static_cast<GLint>(color[0]), static_cast<GLint>(color[1]),
                static_cast<GLint>(color[2]), static_cast<GLint>(color[3])
            };
            gl.glClearTexImage(textureId, 0, clearFormat(componentCount, true),
                GL_INT, values.data());
            break;
        }

        default: return false;
        }
    }
    return (glGetError() == GL_NO_ERROR);
}

bool GLTexture::copy(GLContext &gl, GLTexture &source)
{
    const auto sourceTextureId = source.getReadOnlyTextureId(gl);
    const auto destTextureId = getReadWriteTextureId(gl);
    if (mTarget != source.mTarget || mLayers != source.mLayers
        || mSamples != source.mSamples || mDepth != source.mDepth)
        return false;
    for (auto level = 0; level < std::min(levels(), source.levels()); ++level) {
        const auto width = std::min(source.mData.getLevelWidth(level),
            mData.getLevelWidth(level));
        const auto height = std::min(source.mData.getLevelHeight(level),
            mData.getLevelHeight(level));
        const auto slices = mData.getLevelDepth(level) * mLayers * mData.faces();
        gl.glCopyImageSubData(sourceTextureId, source.target(), level, 0, 0, 0,
            destTextureId, target(), level, 0, 0, 0, width, height, slices);
    }
    mData.setRowOrder(source.mData.rowOrder());
    return (glGetError() == GL_NO_ERROR);
}

bool GLTexture::swap(GLContext &gl, GLTexture &other)
{
    getReadOnlyTextureId(gl);
    other.getReadOnlyTextureId(gl);
    if (!TextureBase::swap(other))
        return false;

    std::swap(mTextureBuffer, other.mTextureBuffer);
    std::swap(mTextureObject, other.mTextureObject);
    std::swap(mViews, other.mViews);
    std::swap(mStorageLevels, other.mStorageLevels);
    std::swap(mShareHandle, other.mShareHandle);
    std::swap(mBindless, other.mBindless);
    return true;
}

bool GLTexture::generateMipmaps(GLContext &gl)
{
    getReadOnlyTextureId(gl);
    if (levels() <= 1)
        return true;
    if (!generateLevels(gl))
        return false;
    mDeviceCopyModified = true;
    return true;
}

bool GLTexture::generateLevels(GLContext &gl)
{
    if (!mTextureObject || !canGenerateMipmaps())
        return false;
    gl.glGenerateTextureMipmap(mTextureObject);
    return gl.glGetError() == GL_NO_ERROR;
}

void GLTexture::reload(GLContext &gl, bool forWriting)
{
    if (mTextureBuffer) {
        if (forWriting)
            mTextureBuffer->getReadWriteBufferId(gl);
        return;
    }

    TextureBase::reload(forWriting);

    if ((mStorageLevels && mStorageLevels != levels())
        || (mBindless && !mStorageLevels && mSystemCopyModified && mTextureObject)) {
        mViews.clear();
        mTextureObject.reset();
        mStorageLevels = 0;
    }
    // set multisample target
    mTarget = mData.getTarget(mSamples);
}

void GLTexture::createTexture(GLContext &gl)
{
    if (mTextureObject) {
        // A buffer swap can change the storage behind the same view.
        if (mTextureBuffer)
            gl.glTextureBuffer(mTextureObject, mFormat,
                mTextureBuffer->getReadWriteBufferId(gl));
        return;
    }

    const auto createTexture = [&]() {
        auto texture = GLuint{ };
        gl.glGenTextures(1, &texture);

        if (mTextureBuffer) {
            gl.glBindTexture(mTarget, texture);
            gl.glTexBuffer(mTarget, mFormat,
                mTextureBuffer->getReadWriteBufferId(gl));
            gl.glBindTexture(mTarget, 0);
        }
        return texture;
    };
    const auto freeTexture = [](GLContext &gl, GLuint texture) {
        gl.glDeleteTextures(1, &texture);
    };

    mTextureObject = GLObject(&gl, createTexture(), freeTexture);

    mShareHandle = std::make_shared<ShareHandleData>(ShareHandleData{
        .type = ShareHandleType::OPENGL_TEXTURE_ID,
        .handle =
            reinterpret_cast<void *>(static_cast<uintptr_t>(mTextureObject)),
    });
}

// Texture views require immutable storage. The KTX GL loader uses glTexImage.
bool GLTexture::uploadImmutable(GLContext &gl)
{
    const auto slices = mLayers * mData.faces();
    if (!mStorageLevels) {
        gl.glBindTexture(mTarget, mTextureObject);
        if (mTarget == TT::Target1D)
            gl.glTextureStorage1D(mTextureObject, levels(), mFormat, mWidth);
        else if (mTarget == TT::Target1DArray || mTarget == TT::Target2D
            || mTarget == TT::TargetCubeMap)
            gl.glTextureStorage2D(mTextureObject, levels(), mFormat, mWidth,
                mTarget == TT::Target1DArray ? slices : mHeight);
        else
            gl.glTextureStorage3D(mTextureObject, levels(), mFormat, mWidth,
                mHeight, mKind.array ? slices : mDepth);
        mStorageLevels = levels();
    }

    for (auto i = 0; i < levels(); ++i) {
        const auto w = mData.getLevelWidth(i);
        const auto h = mTarget == TT::Target1DArray ? slices : mData.getLevelHeight(i);
        const auto d = mTarget == TT::Target1DArray ? 1 : mData.getLevelDepth(i) * slices;
        const auto data = mData.getData(i, 0, 0);
        const auto size = mData.getLevelSize(i);
        const auto format = mData.pixelFormat();
        const auto type = mData.pixelType();
        if (mTarget == TT::Target1D) {
            if (mData.isCompressed())
                gl.glCompressedTextureSubImage1D(mTextureObject, i, 0, w, mFormat, size, data);
            else
                gl.glTextureSubImage1D(mTextureObject, i, 0, w, format, type, data);
        } else if (mTarget == TT::Target1DArray || mTarget == TT::Target2D) {
            if (mData.isCompressed())
                gl.glCompressedTextureSubImage2D(mTextureObject, i, 0, 0, w, h, mFormat, size, data);
            else
                gl.glTextureSubImage2D(mTextureObject, i, 0, 0, w, h, format, type, data);
        } else {
            if (mData.isCompressed())
                gl.glCompressedTextureSubImage3D(mTextureObject, i, 0, 0, 0, w, h, d, mFormat, size, data);
            else
                gl.glTextureSubImage3D(mTextureObject, i, 0, 0, 0, w, h, d, format, type, data);
        }
    }
    return gl.glGetError() == GL_NO_ERROR;
}

GLuint GLTexture::getView(GLContext &gl, TextureView view, bool bindless)
{
    const auto id = getReadOnlyTextureId(gl);
    // A bindless handle freezes texture parameters. Keep the original editable.
    if ((!bindless || !mStorageLevels)
        && view.levelCount == levels() && view.layerCount == layers())
        return id;
    auto &object = mViews[view];
    if (!object) {
        auto name = GLuint{};
        gl.glGenTextures(1, &name);
        const auto faces = mData.faces();
        gl.glTextureView(name, mTarget, id, mFormat, view.baseLevel,
            view.levelCount, view.baseLayer * faces, view.layerCount * faces);
        object = GLObject(&gl, name, [](GLContext &gl, GLuint texture) {
            gl.glDeleteTextures(1, &texture);
        });
    }
    return object;
}

void GLTexture::upload(GLContext &gl)
{
    if (!mSystemCopyModified)
        return;

    auto textureId = static_cast<GLuint>(mTextureObject);
    const auto immutable = mSamples == 1
        && (levels() > 1 || mKind.array || mBindless);
    if (!(immutable ? uploadImmutable(gl)
                    : upload(gl, mData, mTarget, mSamples, &textureId))) {
        mMessages.insert(mItemId, MessageType::UploadingImageFailed);
        return;
    }
    mSystemCopyModified = mDeviceCopyModified = false;
    if (std::exchange(mGenerateOnUpload, false) && !generateLevels(gl))
        mMessages.insert(mItemId, MessageType::GeneratingMipmapsFailed);
}

void GLTexture::beginDownload(GLContext &gl)
{
    if (mData.isNull())
        return;

    if (mTextureBuffer)
        return mTextureBuffer->beginDownload(gl, false);

    if (!mDeviceCopyModified)
        return;

    if (!download(gl, mData, mTarget, mTextureObject)) {
        mMessages.insert(mItemId, MessageType::DownloadingImageFailed);
        return;
    }
    mSystemCopyModified = mDeviceCopyModified = false;
    mDownloaded = true;
}

bool GLTexture::finishDownload()
{
    return std::exchange(mDownloaded, false);
}

GLuint64 GLTexture::obtainBindlessHandle(GLContext &gl, GLuint sampler,
    TextureView view)
{
    if (!gl.hasExtension("GL_ARB_bindless_texture"))
        return 0;

    static const auto getHandle = gl.getProcAddress<PFNGLGETTEXTUREHANDLEARBPROC>(
        "glGetTextureHandleARB");
    static const auto getSamplerHandle =
        gl.getProcAddress<PFNGLGETTEXTURESAMPLERHANDLEARBPROC>(
            "glGetTextureSamplerHandleARB");
    static const auto isResident =
        gl.getProcAddress<PFNGLISTEXTUREHANDLERESIDENTARBPROC>(
            "glIsTextureHandleResidentARB");
    static const auto makeResident =
        gl.getProcAddress<PFNGLMAKETEXTUREHANDLERESIDENTARBPROC>(
            "glMakeTextureHandleResidentARB");
    if (!getHandle || !getSamplerHandle || !isResident || !makeResident)
        return 0;

    mBindless = true;
    const auto handle = sampler
        ? getSamplerHandle(getView(gl, view, true), sampler)
        : getHandle(getReadOnlyTextureId(gl));
    // GL reuses a handle for the same texture/sampler pair. Deleting either
    // object releases its residency in this context.
    if (handle && !isResident(handle)) {
        makeResident(handle);
        if (!isResident(handle))
            return 0;
    }
    return handle;
}
