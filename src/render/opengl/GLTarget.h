#pragma once

#include "GLTexture.h"

class GLTarget
{
public:
    GLTarget(const Target &target, GLRenderSession &renderSession);
    auto &attachments() { return mAttachments; }
    void setTexture(int index, GLTexture *texture);

    bool bind(GLContext &gl);
    void unbind(GLContext &gl);
    const QSet<ItemId> &usedItems() const { return mUsedItems; }

private:
    struct GLAttachment : Attachment
    {
        TextureView view;
        GLTexture *texture{};
        GLenum attachmentPoint{};
        GLuint attachedTextureId{};
        TextureView attachedView;
    };

    bool create(GLContext &gl);
    bool updateAttachments(GLContext &gl);
    void applyStates(GLContext &gl);
    void applyAttachmentStates(GLContext &gl, const GLAttachment &attachment);

    ItemId mItemId{};
    MessageList mMessages;
    QSet<ItemId> mUsedItems;
    Target::FrontFace mFrontFace{};
    Target::CullMode mCullMode{};
    Target::PolygonMode mPolygonMode{};
    Target::LogicOperation mLogicOperation{};
    QColor mBlendConstant{};
    QMap<int, GLAttachment> mAttachments;
    int mDefaultWidth{};
    int mDefaultHeight{};
    int mDefaultLayers{};
    int mDefaultSamples{};
    GLObject mFramebufferObject;
};
