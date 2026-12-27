
#include "TextureBase.h"
#include "FileCache.h"
#include "FileDialog.h"
#include "Singletons.h"
#include "RenderSessionBase.h"
#include <cmath>

Texture::Format toPowerOfTwoByteFormat(Texture::Format format)
{
    switch (format) {
    case Texture::Format::RGB8_UNorm: return Texture::Format::RGBA8_UNorm;
    case Texture::Format::RGB8_SNorm: return Texture::Format::RGBA8_SNorm;
    case Texture::Format::RGB8U:      return Texture::Format::RGBA8U;
    case Texture::Format::RGB8I:      return Texture::Format::RGBA8I;
    case Texture::Format::SRGB8:      return Texture::Format::SRGB8_Alpha8;
    case Texture::Format::RGB16_UNorm: return Texture::Format::RGBA16_UNorm;
    case Texture::Format::RGB16_SNorm: return Texture::Format::RGBA16_SNorm;
    case Texture::Format::RGB16U:      return Texture::Format::RGBA16U;
    case Texture::Format::RGB16I:      return Texture::Format::RGBA16I;
    case Texture::Format::RGB16F:      return Texture::Format::RGBA16F;
    default:                          return format;
    }
}

void transformClearColor(std::array<double, 4> &color,
    TextureSampleType sampleType)
{
    const auto srgbToLinear = [](auto value) {
        if (value <= 0.0404482362771082)
            return value / 12.92;
        return std::pow((value + 0.055) / 1.055, 2.4);
    };
    const auto multiplyRGBA = [&](auto factor) {
        for (auto &c : color)
            c *= factor;
    };

    switch (sampleType) {
    case TextureSampleType::Normalized_sRGB:
    case TextureSampleType::Float:
        for (auto i = 0u; i < 3; ++i)
            color[i] = srgbToLinear(color[i]);
        break;
    case TextureSampleType::Int8:   multiplyRGBA(0x7F); break;
    case TextureSampleType::Int16:  multiplyRGBA(0x7FFF); break;
    case TextureSampleType::Int32:  multiplyRGBA(0x7FFFFFFF); break;
    case TextureSampleType::Uint8:  multiplyRGBA(0xFF); break;
    case TextureSampleType::Uint16: multiplyRGBA(0xFFFF); break;
    case TextureSampleType::Uint32: multiplyRGBA(0xFFFFFFFF); break;
    case TextureSampleType::Uint_10_10_10_2:
        for (auto i = 0u; i < 3; ++i)
            color[i] *= 1024.0;
        color[3] *= 4.0;
        break;
    default: break;
    }
}

TextureBase::TextureBase(const Texture &texture,
    RenderSessionBase &renderSession)
    : mItemId(texture.id)
    , mFileName(texture.fileName)
    , mSourceType(texture.sourceType)
    , mRowOrder(texture.flipVertically ? TextureData::RowOrder::BottomToTop
                                       : TextureData::RowOrder::TopToBottom)
    , mTarget(texture.target)
    , mFormat(texture.format)
    , mSamples(texture.samples)
    , mKind(getKind(texture))
{
    renderSession.evaluateTextureProperties(texture, &mWidth, &mHeight, &mDepth,
        &mLayers);

    const auto size = TextureData::extent(mTarget, mWidth, mHeight, mDepth);
    mWidth = size[0];
    mHeight = size[1];
    mDepth = size[2];
    if (mLayers <= 0 || !mKind.array)
        mLayers = 1;
    if (mSamples <= 0)
        mSamples = 1;

    mRequestedLevels = renderSession.evaluateLevels(texture);
    const auto maximum = TextureData::maximumLevels(mTarget, mSamples,
        mWidth, mHeight, mDepth);
    if (mRequestedLevels > maximum
        || (mRequestedLevels < 0 && !texture.levels.trimmed().isEmpty())) {
        mMessages.insert(texture.id, MessageType::InvalidMipLevels,
            QString::number(maximum));
        mRequestedLevels = 1;
    } else if (mRequestedLevels == 0) {
        mRequestedLevels = maximum;
    }
    mUsedItems += texture.id;
}

TextureBase::TextureBase(const Buffer &buffer, Texture::Format format,
    RenderSessionBase &renderSession)
    : mItemId(buffer.id)
    , mTarget(Texture::Target::TargetBuffer)
    , mFormat(format)
    , mWidth(renderSession.getBufferSize(buffer))
    , mHeight(1)
    , mDepth(1)
    , mLayers(1)
    , mSamples(1)
    , mKind()
{
    mUsedItems += buffer.id;
}

TextureBase::TextureBase(TextureData data, int samples, ItemId itemId)
    : mItemId(itemId)
    , mRowOrder(data.rowOrder())
    , mTarget(data.getTarget(samples))
    , mFormat(toPowerOfTwoByteFormat(data.format()))
    , mWidth(std::max(data.width(), 1))
    , mHeight(std::max(data.height(), 1))
    , mDepth(std::max(data.depth(), 1))
    , mLayers(std::max(data.layers(), 1))
    , mSamples(std::max(samples, 1))
    , mData(data.convert(mFormat, mWidth, mHeight, mDepth, mLayers, mRowOrder))
    , mKind(getKind(mTarget, mFormat))
    , mSystemCopyModified(true)
{
    if (mKind.dimensions < 2)
        mHeight = 1;
    if (mKind.dimensions < 3)
        mDepth = 1;
    if (mKind.cubeMap)
        mHeight = mWidth;
    if (!mKind.array)
        mLayers = 1;
}

bool TextureBase::operator==(const TextureBase &rhs) const
{
    const auto properties = [](const TextureBase &a) {
        return std::tie(a.mFileName, a.mSourceType, a.mRowOrder, a.mTarget,
            a.mFormat, a.mWidth, a.mHeight, a.mDepth, a.mLayers, a.mSamples,
            a.mRequestedLevels);
    };
    return properties(*this) == properties(rhs);
}

bool TextureBase::swap(TextureBase &other)
{
    if (mTarget != other.mTarget || mFormat != other.mFormat
        || mWidth != other.mWidth || mHeight != other.mHeight
        || mDepth != other.mDepth || mLayers != other.mLayers
        || mSamples != other.mSamples || levels() != other.levels())
        return false;

    const auto rowOrder = mData.rowOrder();
    mData.setRowOrder(other.mData.rowOrder());
    other.mData.setRowOrder(rowOrder);

    mDeviceCopyModified = true;
    other.mDeviceCopyModified = true;
    return true;
}

bool TextureView::overlaps(const TextureView &other) const
{
    return baseLevel < other.baseLevel + other.levelCount
        && other.baseLevel < baseLevel + levelCount
        && baseLayer < other.baseLayer + other.layerCount
        && other.baseLayer < baseLayer + layerCount;
}

bool TextureBase::resolveView(TextureView &view)
{
    if (mTarget == Texture::Target::TargetBuffer)
        return true;
    reload(false);
    const auto resolve = [](int base, int &count, int size) {
        if (base < 0 || base >= size || count < 0 || count > size - base)
            return false;
        if (!count)
            count = size - base;
        return true;
    };
    return resolve(view.baseLevel, view.levelCount, levels())
        && resolve(view.baseLayer, view.layerCount, layers());
}

bool TextureBase::canGenerateMipmaps() const
{
    return mSamples == 1 && TextureData::canGenerateMipmaps(mTarget, mFormat);
}

int TextureBase::resolveLevels(const TextureData &source) const
{
    if (mRequestedLevels > 0)
        return mRequestedLevels;
    if (mSourceType != Texture::SourceType::NoSource)
        return 1;
    return source.automaticLevels(mTarget, mFormat,
        TextureData::maximumLevels(mTarget, mSamples, mWidth, mHeight, mDepth));
}

void TextureBase::setDataOverride(TextureData fileData)
{
    mDataOverride = true;
    mGenerateOnUpload = false;
    const auto data =
        fileData.convert(mFormat, mWidth, mHeight, mDepth, mLayers, mRowOrder)
            .withLevels(resolveLevels(fileData));
    if (!data.isNull() && !mData.isSharedWith(data)) {
        mData = data;
        mSystemCopyModified = true;
    }
}

void TextureBase::reload(bool forWriting)
{
    if (mDataOverride)
        return;

    auto fileData = TextureData{ };
    const auto resolution = QSize(mWidth, mHeight);
    if (Singletons::fileCache().getTexture(
            MediaSource{ mFileName, mSourceType, mTarget, resolution },
            &fileData)) {
        // check if cache still matches the file before conversion
        if (!mFileData.isSharedWith(fileData)) {
            mFileData = fileData;
            // The editor can publish our own CPU copy after a GPU write.
            // Reorienting it would upload stale pixels over the current result.
            if (mDeviceCopyModified && mData.isSharedWith(fileData))
                return;

            const auto data = fileData.convert(mFormat, mWidth, mHeight, mDepth,
                mLayers, mRowOrder).withLevels(resolveLevels(fileData));
            if (!data.isNull()) {
                if (!mData.isSharedWith(data)) {
                    mSystemCopyModified = true;
                    mData = data;
                    mGenerateOnUpload = mSourceType == Texture::SourceType::NoSource
                        && fileData.isPlainImage() && levels() > 1 && canGenerateMipmaps();
                }
            } else if (!forWriting) {
                mMessages.insert(mItemId, MessageType::ConvertingFileFailed,
                    mFileName);
            }
        }
    } else if (!FileDialog::isEmptyOrUntitled(mFileName) && !forWriting) {
        mMessages.insert(mItemId, MessageType::LoadingFileFailed, mFileName);
    }

    if (mData.isNull()) {
        if (!mData.create(mTarget, mFormat, mWidth, mHeight, mDepth, mLayers,
                resolveLevels({}))) {
            mData.create(mTarget, Texture::Format::RGBA8_UNorm, 1, 1, 1, 1, 1);
            mMessages.insert(mItemId, MessageType::CreatingTextureFailed);
        }
        mData.clear();
        mSystemCopyModified = true;
    }
}
