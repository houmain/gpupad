#pragma once

#include "GLContext.h"
#include "render/TextureBase.h"
#include <QOpenGLTexture>

class GLBuffer;

class GLTexture : public TextureBase
{
public:
    static bool upload(GLContext &gl, const TextureData &data,
        Texture::Target target, int samples, GLuint *textureId);
    static bool download(GLContext &gl, TextureData &data,
        Texture::Target target, GLuint textureId);

    GLTexture(const Texture &texture, GLRenderSession &renderSession);
    GLTexture(const Buffer &buffer, GLBuffer *textureBuffer,
        Texture::Format format, GLRenderSession &renderSession);
    void setTextureBuffer(GLBuffer *buffer) { mTextureBuffer = buffer; }
    GLTexture(TextureData data, int samples, ItemId itemId = 0);
    bool operator==(const GLTexture &rhs) const;

    void boundAsSampler() { }
    void boundAsImage() { }

    GLuint64 obtainBindlessHandle(GLContext &gl, GLuint sampler = 0,
        TextureView view = { });
    bool clear(GLContext &gl, std::array<double, 4> color, double depth,
        int stencil);
    bool copy(GLContext &gl, GLTexture &source);
    bool swap(GLContext &gl, GLTexture &other);
    bool generateMipmaps(GLContext &context);
    GLuint getView(GLContext &gl, TextureView view, bool bindless = false);
    GLuint getReadOnlyTextureId(GLContext &gl);
    GLuint getReadWriteTextureId(GLContext &gl);
    void beginDownload(GLContext &context);
    bool finishDownload();

private:
    bool generateLevels(GLContext &gl);
    void reload(GLContext &gl, bool forWriting);
    void createTexture(GLContext &gl);
    void upload(GLContext &gl);
    bool uploadImmutable(GLContext &gl);

    GLBuffer *mTextureBuffer{};
    GLObject mTextureObject;
    std::map<TextureView, GLObject> mViews;
    int mStorageLevels{};
    bool mBindless{};
    bool mDownloaded{};
};
