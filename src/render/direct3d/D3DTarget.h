#pragma once
#if defined(D3D_ENABLED)

#  include "D3DTexture.h"

class D3DTarget
{
public:
    D3DTarget(const Target &target, D3DRenderSession &renderSession);
    auto &attachments() { return mAttachments; }
    void setTexture(int index, D3DTexture *texture);
    const QSet<ItemId> &usedItems() const { return mUsedItems; };
    bool setupPipelineState(D3DContext &context,
        D3D12_GRAPHICS_PIPELINE_STATE_DESC &state, const Attachment *&independentMasks);
    bool bind(D3DContext &context);

private:
    struct D3DAttachment : Attachment
    {
        TextureView view;
        D3DTexture *texture{};
    };

    ItemId mItemId{};
    MessageList mMessages;
    QSet<ItemId> mUsedItems;
    Target::FrontFace mFrontFace{};
    Target::CullMode mCullMode{};
    Target::PolygonMode mPolygonMode{};
    Target::LogicOperation mLogicOperation{};
    QColor mBlendConstant{};
    QMap<int, D3DAttachment> mAttachments;
    int mSamples{};
    int mDefaultWidth{};
    int mDefaultHeight{};
    int mDefaultLayers{};
    bool mFlipViewport{};
};

#endif // D3D_ENABLED
