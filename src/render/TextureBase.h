#pragma once

#include "message/MessageList.h"
#include "TextureData.h"
#include "session/Item.h"
#include "render/ShareHandle.h"

class RenderSessionBase;

struct TextureView
{
    int baseLevel{};
    int levelCount{};
    int baseLayer{};
    int layerCount{};

    auto operator<=>(const TextureView &) const = default;
    static TextureView image(int level, int layer)
    {
        return { level, 1, layer == -1 ? 0 : layer, layer == -1 ? 0 : 1 };
    }
    bool overlaps(const TextureView &other) const;
};

class TextureBase
{
public:
    TextureBase(const Texture &texture, RenderSessionBase &renderSession);
    TextureBase(const Buffer &buffer, Texture::Format format,
        RenderSessionBase &renderSession);
    TextureBase(TextureData data, int samples, ItemId itemId = 0);
    TextureBase(TextureBase &&) noexcept = default;
    TextureBase &operator=(TextureBase &&) noexcept = default;
    virtual ~TextureBase() = default;
    bool operator==(const TextureBase &rhs) const;

    int historyIndex{};
    ItemId itemId() const { return mItemId; }
    const QString &fileName() const { return mFileName; }
    Texture::SourceType sourceType() const { return mSourceType; }
    TextureKind kind() const { return mKind; }
    Texture::Target target() const { return mTarget; }
    int width() const { return mWidth; }
    int height() const { return mHeight; }
    int depth() const { return mDepth; }
    int samples() const { return mSamples; }
    int layers() const { return mLayers; }
    int levels() const { return (mSamples > 1 ? 1 : mData.levels()); }
    Texture::Format format() const { return mFormat; }
    const TextureData &data() const { return mData; }
    const QSet<ItemId> &usedItems() const { return mUsedItems; }
    bool deviceCopyModified() const { return mDeviceCopyModified; }
    ShareHandle shareHandle() const { return mShareHandle; }
    bool resolveView(TextureView &view);
    void setDataOverride(TextureData data);

protected:
    bool swap(TextureBase &other);
    void reload(bool forWriting);
    int resolveLevels(const TextureData &source) const;
    bool canGenerateMipmaps() const;

    ItemId mItemId{ };
    MessageList mMessages;
    QString mFileName;
    Texture::SourceType mSourceType{ };
    TextureData::RowOrder mRowOrder{ };
    Texture::Target mTarget{ };
    Texture::Format mFormat{ };
    int mWidth{ };
    int mHeight{ };
    int mDepth{ };
    int mLayers{ };
    int mSamples{ };
    TextureData mData;
    QSet<ItemId> mUsedItems;
    TextureKind mKind{ };
    TextureData mFileData;
    bool mSystemCopyModified{ };
    bool mDeviceCopyModified{ };
    int mRequestedLevels{ -1 };
    bool mGenerateOnUpload{};
    bool mDataOverride{ };
    ShareHandleSource mShareHandle;
};

void transformClearColor(std::array<double, 4> &color,
    TextureSampleType sampleType);
