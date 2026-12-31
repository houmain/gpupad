#include "GLTarget.h"

namespace {
    QString getFramebufferIncompleteMessage(GLenum status)
    {
        switch (status) {
        case GL_NONE: break;
        case GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT:
            return QStringLiteral("incomplete attachment");
        case GL_FRAMEBUFFER_INCOMPLETE_MISSING_ATTACHMENT:
            return QStringLiteral("missing attachment");
        case GL_FRAMEBUFFER_UNSUPPORTED: return QStringLiteral("unsupported");
        case GL_FRAMEBUFFER_INCOMPLETE_MULTISAMPLE:
            return QStringLiteral("sample mismatch");
        case GL_FRAMEBUFFER_INCOMPLETE_LAYER_TARGETS:
            return QStringLiteral("incomplete layer targets");
        default: assert(!"not handled"); break;
        }
        return QStringLiteral("invalid attachment");
    }
} // namespace

GLTarget::GLTarget(const Target &target, GLRenderSession &renderSession)
    : mItemId(target.id)
    , mFrontFace(renderSession.frontFace(target))
    , mCullMode(target.cullMode)
    , mPolygonMode(target.polygonMode)
    , mLogicOperation(target.logicOperation)
    , mBlendConstant(target.blendConstant)
    , mDefaultSamples(target.defaultSamples)
{
    mUsedItems += target.id;
    mUsedItems += renderSession.session().id;

    const auto layout = renderSession.targetLayout(target);
    mDefaultWidth = layout.width;
    mDefaultHeight = layout.height;
    mDefaultLayers = layout.layers;

    auto attachmentIndex = 0;
    for (const auto &item : target.items) {
        if (auto attachment = castItem<Attachment>(item)) {
            static_cast<Attachment &>(mAttachments[attachmentIndex]) =
                *attachment;
            mUsedItems += attachment->id;
        }
        attachmentIndex++;
    }
}

void GLTarget::setTexture(int index, GLTexture *texture)
{
    if (!texture)
        return;

    if (const auto first = mAttachments.first().texture;
        first && texture->samples() != first->samples()) {
        mMessages.insert(mItemId, MessageType::SampleCountMismatch);
        return;
    }
    mAttachments[index].texture = texture;
    mUsedItems += texture->usedItems();
}

bool GLTarget::bind(GLContext &gl)
{
    if (!create(gl))
        return false;

    gl.glBindFramebuffer(GL_FRAMEBUFFER, mFramebufferObject);
    if (!updateAttachments(gl)) {
        gl.glBindFramebuffer(GL_FRAMEBUFFER, GL_NONE);
        return false;
    }

    auto colorAttachments = std::vector<GLenum>();
    for (const GLAttachment &attachment : std::as_const(mAttachments))
        if (attachment.texture && attachment.texture->kind().color)
            colorAttachments.push_back(attachment.attachmentPoint);
    gl.glDrawBuffers(static_cast<GLsizei>(colorAttachments.size()),
        colorAttachments.data());

    applyStates(gl);
    return true;
}

void GLTarget::unbind(GLContext &gl)
{
    gl.glBindFramebuffer(GL_FRAMEBUFFER, GL_NONE);
}

bool GLTarget::create(GLContext &gl)
{
    if (mFramebufferObject)
        return true;

    auto createFBO = [&]() {
        auto fbo = GLuint{ };
        gl.glGenFramebuffers(1, &fbo);
        return fbo;
    };
    auto freeFBO = [](GLContext &gl, GLuint fbo) {
        gl.glDeleteFramebuffers(1, &fbo);
    };

    mFramebufferObject = GLObject(&gl, createFBO(), freeFBO);
    gl.glBindFramebuffer(GL_FRAMEBUFFER, mFramebufferObject);

    auto nextColorAttachment = GLenum(GL_COLOR_ATTACHMENT0);
    for (auto &attachment : mAttachments)
        if (auto texture = attachment.texture) {
            const auto kind = texture->kind();

            if (kind.depth && kind.stencil) {
                attachment.attachmentPoint = GL_DEPTH_STENCIL_ATTACHMENT;
            } else if (kind.depth) {
                attachment.attachmentPoint = GL_DEPTH_ATTACHMENT;
            } else if (kind.stencil) {
                attachment.attachmentPoint = GL_STENCIL_ATTACHMENT;
            } else {
                attachment.attachmentPoint = nextColorAttachment++;
            }
        }

    if (mAttachments.empty()) {
        gl.glFramebufferParameteri(GL_FRAMEBUFFER, GL_FRAMEBUFFER_DEFAULT_WIDTH,
            mDefaultWidth);
        gl.glFramebufferParameteri(GL_FRAMEBUFFER,
            GL_FRAMEBUFFER_DEFAULT_HEIGHT, mDefaultHeight);
        gl.glFramebufferParameteri(GL_FRAMEBUFFER,
            GL_FRAMEBUFFER_DEFAULT_LAYERS, mDefaultLayers);
        gl.glFramebufferParameteri(GL_FRAMEBUFFER,
            GL_FRAMEBUFFER_DEFAULT_SAMPLES, mDefaultSamples);
    }

    auto status = GLenum{ };
    const auto checkFramebufferStatus = [&]() {
        status = gl.glCheckFramebufferStatus(GL_FRAMEBUFFER);
        return (status == GL_FRAMEBUFFER_COMPLETE);
    };
    if (!updateAttachments(gl) || !checkFramebufferStatus()) {
        mMessages.insert(mItemId, MessageType::CreatingTargetFailed,
            getFramebufferIncompleteMessage(status));
        mFramebufferObject.reset();
    }
    gl.glBindFramebuffer(GL_FRAMEBUFFER, GL_NONE);
    return mFramebufferObject;
}

bool GLTarget::updateAttachments(GLContext &gl)
{
    auto maxDrawBuffers = GLint{ };
    auto hasDepth = false;
    auto hasStencil = false;
    for (auto &attachment : mAttachments)
        if (auto texture = attachment.texture) {
            const auto textureId = texture->getReadWriteTextureId(gl);
            if (attachment.attachedTextureId == textureId && attachment.attachedView == attachment.view)
                continue;

            const auto kind = texture->kind();
            if (kind.color) {
                if (!maxDrawBuffers)
                    gl.glGetIntegerv(GL_MAX_DRAW_BUFFERS, &maxDrawBuffers);
                if (attachment.attachmentPoint
                    >= GLenum(GL_COLOR_ATTACHMENT0 + maxDrawBuffers))
                    return false;
            }
            if (kind.depth && std::exchange(hasDepth, true))
                return false;
            if (kind.stencil && std::exchange(hasStencil, true))
                return false;

            if (kind.array && attachment.view.layerCount == 1) {
                gl.glFramebufferTextureLayer(GL_FRAMEBUFFER,
                    attachment.attachmentPoint, textureId, attachment.view.baseLevel,
                    attachment.view.baseLayer);
            } else {
                gl.glFramebufferTexture(GL_FRAMEBUFFER,
                    attachment.attachmentPoint, textureId, attachment.view.baseLevel);
            }
            attachment.attachedTextureId = textureId;
            attachment.attachedView = attachment.view;
        }
    return true;
}

void GLTarget::applyStates(GLContext &gl)
{
    gl.glFrontFace(mFrontFace);
    if (mCullMode != Target::CullMode::NoCulling) {
        gl.glEnable(GL_CULL_FACE);
        gl.glCullFace(mCullMode);
    } else {
        gl.glDisable(GL_CULL_FACE);
    }

    gl.glPolygonMode(GL_FRONT_AND_BACK, mPolygonMode);

    if (mLogicOperation != Target::LogicOperation::NoLogicOperation) {
        gl.glEnable(GL_COLOR_LOGIC_OP);
        gl.glLogicOp(mLogicOperation);
    } else {
        gl.glDisable(GL_COLOR_LOGIC_OP);
    }
    gl.glBlendColor(static_cast<float>(mBlendConstant.redF()),
        static_cast<float>(mBlendConstant.greenF()),
        static_cast<float>(mBlendConstant.blueF()),
        static_cast<float>(mBlendConstant.alphaF()));

    if (!mAttachments.empty()) {
        auto minWidth = 0;
        auto minHeight = 0;
        for (const GLAttachment &attachment : std::as_const(mAttachments))
            if (auto texture = attachment.texture) {
                const auto width =
                    std::max(texture->width() >> attachment.view.baseLevel, 1);
                const auto height =
                    std::max(texture->height() >> attachment.view.baseLevel, 1);
                minWidth = (!minWidth ? width : std::min(minWidth, width));
                minHeight = (!minHeight ? height : std::min(minHeight, height));
                applyAttachmentStates(gl, attachment);
            }
        gl.glViewport(0, 0, minWidth, minHeight);
    } else {
        gl.glViewport(0, 0, mDefaultWidth, mDefaultHeight);
    }
}

void GLTarget::applyAttachmentStates(GLContext &gl, const GLAttachment &a)
{
    auto kind = a.texture->kind();

    if (kind.color) {
        auto index = a.attachmentPoint - GL_COLOR_ATTACHMENT0;
        if (index == 0) {
            gl.glEnable(GL_BLEND);
            gl.glBlendEquationSeparate(a.blendColorEq, a.blendAlphaEq);
            gl.glBlendFuncSeparate(a.blendColorSource, a.blendColorDest,
                a.blendAlphaSource, a.blendAlphaDest);
        } else {
            gl.glEnablei(GL_BLEND, index);
            gl.glBlendEquationSeparatei(index, a.blendColorEq, a.blendAlphaEq);
            gl.glBlendFuncSeparatei(index, a.blendColorSource, a.blendColorDest,
                a.blendAlphaSource, a.blendAlphaDest);
        }

        auto isSet = [](auto v, auto bit) { return (v & (1 << bit)) != 0; };
        gl.glColorMaski(index, isSet(a.colorWriteMask, 0),
            isSet(a.colorWriteMask, 1), isSet(a.colorWriteMask, 2),
            isSet(a.colorWriteMask, 3));
    }

    if (kind.depth) {
        gl.glEnable(GL_DEPTH_TEST);
        gl.glDepthFunc(a.depthComparisonFunc);
        gl.glEnable(GL_POLYGON_OFFSET_POINT);
        gl.glEnable(GL_POLYGON_OFFSET_LINE);
        gl.glEnable(GL_POLYGON_OFFSET_FILL);
        gl.glPolygonOffset(static_cast<float>(a.depthOffsetSlope),
            static_cast<float>(a.depthOffsetConstant));
        if (a.depthClamp)
            gl.glEnable(GL_DEPTH_CLAMP);
        else
            gl.glDisable(GL_DEPTH_CLAMP);
        gl.glDepthMask(a.depthWrite);
    }

    if (kind.stencil) {
        gl.glEnable(GL_STENCIL_TEST);
        gl.glStencilFuncSeparate(GL_FRONT, a.stencilFrontComparisonFunc,
            a.stencilFrontReference, a.stencilFrontReadMask);
        gl.glStencilOpSeparate(GL_FRONT, a.stencilFrontFailOp,
            a.stencilFrontDepthFailOp, a.stencilFrontDepthPassOp);
        gl.glStencilMaskSeparate(GL_FRONT, a.stencilFrontWriteMask);

        gl.glStencilFuncSeparate(GL_BACK, a.stencilBackComparisonFunc,
            a.stencilBackReference, a.stencilFrontReadMask);
        gl.glStencilOpSeparate(GL_BACK, a.stencilBackFailOp,
            a.stencilBackDepthFailOp, a.stencilBackDepthPassOp);
        gl.glStencilMaskSeparate(GL_BACK, a.stencilBackWriteMask);
    }
}
