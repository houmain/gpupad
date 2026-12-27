#include "VKTexture.h"
#include "VKBuffer.h"

VKTexture::VKTexture(const Texture &texture, VKRenderSession &renderSession)
    : TextureBase(texture, renderSession)
{
    mUsage =
        KDGpu::TextureUsageFlags{ KDGpu::TextureUsageFlagBits::TransferSrcBit
            | KDGpu::TextureUsageFlagBits::TransferDstBit };
}

VKTexture::VKTexture(const Buffer &buffer, VKBuffer *textureBuffer,
    Texture::Format format, VKRenderSession &renderSession)
    : TextureBase(buffer, format, renderSession)
    , mTextureBuffer(textureBuffer)
{
}

VKTexture::VKTexture(TextureData data, int samples, ItemId itemId)
    : TextureBase(std::move(data), samples, itemId)
{
    mUsage =
        KDGpu::TextureUsageFlags{ KDGpu::TextureUsageFlagBits::TransferSrcBit
            | KDGpu::TextureUsageFlagBits::TransferDstBit };
}

VKTexture::VKTexture(TextureData data, int samples, KDGpu::Texture texture)
    : TextureBase(std::move(data), samples)
    , mCreated(texture.isValid())
    , mUsage(KDGpu::TextureUsageFlagBits::SampledBit
          | KDGpu::TextureUsageFlagBits::TransferSrcBit
          | KDGpu::TextureUsageFlagBits::TransferDstBit)
    , mTexture(std::move(texture))
    , mCurrentLayout(KDGpu::TextureLayout::Undefined)
    , mCurrentAccessMask(KDGpu::AccessFlagBit::None)
    , mCurrentStage(KDGpu::PipelineStageFlagBit::TopOfPipeBit)
{
    mSystemCopyModified = mDeviceCopyModified = false;
}

bool VKTexture::operator==(const VKTexture &rhs) const
{
    return TextureBase::operator==(rhs) && mUsage == rhs.mUsage;
}

void VKTexture::addUsage(KDGpu::TextureUsageFlags usage)
{
    if ((mUsage & usage) == usage)
        return;

    // TODO: not ideal to update usage of already created texture
    if (mTexture.isValid()) {
        Q_ASSERT(!"unreachable");
        mTexture = { };
    }
    mUsage |= usage;
}

void VKTexture::prepareForSwap(VKTexture &texture)
{
    const auto usage = mUsage | texture.mUsage;
    addUsage(usage);
    texture.addUsage(usage);
}

bool VKTexture::supportsAttachment(KDGpu::Device &device,
    bool blending) const
{
    using T = Texture::Target;
    switch (mTarget) {
    case T::Target2D:
    case T::Target2DArray:
    case T::Target2DMultisample:
    case T::Target2DMultisampleArray:
    case T::TargetRectangle: break;
    default:                 return false;
    }

    if (mTextureBuffer
        || getTextureDataType(mFormat) == TextureDataType::Compressed)
        return false;

    const auto format = toKDGpu(mFormat);
    if (format == KDGpu::Format::UNDEFINED)
        return false;

    const auto features =
        device.adapter()->formatProperties(format).optimalTilingFeatures;
    if (mKind.depth || mKind.stencil)
        return features.testFlag(
            KDGpu::FormatFeatureFlagBit::DepthStencilAttachmentBit);

    return features.testFlag(KDGpu::FormatFeatureFlagBit::ColorAttachmentBit)
        && (!blending
            || features.testFlag(
                KDGpu::FormatFeatureFlagBit::ColorAttachmentBlendBit));
}

KDGpu::TextureView &VKTexture::getView(TextureView range, KDGpu::Format format)
{
    if (!range.levelCount)
        range = { 0, levels(), 0, layers() };
    auto &view = mTextureViews[{ range, format }];
    if (mTexture.isValid() && !view.isValid()) {
        auto options = KDGpu::TextureViewOptions{
            .viewType = getKDViewType(mKind),
            .format = format,
            .range = { .aspectMask = aspectMask() },
        };
        options.range.baseMipLevel = range.baseLevel;
        options.range.levelCount = range.levelCount;
        options.range.baseArrayLayer = range.baseLayer * (mKind.cubeMap ? 6 : 1);
        options.range.layerCount = vkArrayLayerCount(mKind, range.layerCount);
        view = mTexture.createView(options);
    }
    return view;
}

// A single layout for the entire image keeps disjoint views usable together.
bool VKTexture::mixedUsage() const
{
    using U = KDGpu::TextureUsageFlagBits;
    const auto sampled = mUsage.testFlag(U::SampledBit);
    const auto storage = mUsage.testFlag(U::StorageBit);
    const auto attachment = mUsage.testFlag(U::ColorAttachmentBit)
        || mUsage.testFlag(U::DepthStencilAttachmentBit);
    return (sampled && storage) || (attachment && (sampled || storage));
}

bool VKTexture::prepareSampledImage(VKContext &context)
{
    reload(false);
    createAndUpload(context);

    memoryBarrier(*context.commandRecorder,
        mixedUsage() ? KDGpu::TextureLayout::General
                     : KDGpu::TextureLayout::ShaderReadOnlyOptimal,
        KDGpu::AccessFlagBit::MemoryReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    return mTexture.isValid();
}

bool VKTexture::prepareStorageImage(VKContext &context)
{
    reload(false);
    createAndUpload(context);
    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::TopToBottom);

    memoryBarrier(*context.commandRecorder, KDGpu::TextureLayout::General,
        KDGpu::AccessFlagBit::ShaderStorageWriteBit
            | KDGpu::AccessFlagBit::ShaderStorageReadBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    return mTexture.isValid();
}

bool VKTexture::prepareAttachment(VKContext &context)
{
    reload(true);
    createAndUpload(context);
    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::TopToBottom);

    const auto layout = (mKind.depth || mKind.stencil
            ? KDGpu::TextureLayout::DepthStencilAttachmentOptimal
            : KDGpu::TextureLayout::ColorAttachmentOptimal);

    memoryBarrier(*context.commandRecorder,
        mixedUsage() ? KDGpu::TextureLayout::General : layout,
        KDGpu::AccessFlagBit::MemoryReadBit | KDGpu::AccessFlagBit::MemoryWriteBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    return mTexture.isValid();
}

bool VKTexture::prepareTransferSource(VKContext &context)
{
    reload(false);
    createAndUpload(context);

    memoryBarrier(*context.commandRecorder,
        KDGpu::TextureLayout::TransferSrcOptimal,
        KDGpu::AccessFlagBit::MemoryReadBit,
        KDGpu::PipelineStageFlagBit::TransferBit);

    return mTexture.isValid();
}

bool VKTexture::prepareExternalWrite(VKContext &context,
    TextureData::RowOrder rowOrder)
{
    mData.setRowOrder(rowOrder);
    memoryBarrier(*context.commandRecorder, KDGpu::TextureLayout::General,
        KDGpu::AccessFlagBit::MemoryWriteBit,
        KDGpu::PipelineStageFlagBit::AllCommandsBit);

    return mTexture.isValid();
}

bool VKTexture::clear(VKContext &context, std::array<double, 4> color,
    double depth, int stencil)
{
    reload(true);
    createAndUpload(context);
    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::TopToBottom);

    if (!mTexture.isValid())
        return false;

    memoryBarrier(*context.commandRecorder, KDGpu::TextureLayout::General,
        KDGpu::AccessFlagBit::TransferWriteBit,
        KDGpu::PipelineStageFlagBit::TransferBit);

    if (mKind.depth || mKind.stencil) {
        context.commandRecorder->clearDepthStencilTexture({
            .texture = mTexture,
            .layout = mCurrentLayout,
            .depthClearValue = static_cast<float>(depth),
            .stencilClearValue = static_cast<uint32_t>(stencil),
            .ranges = { KDGpu::TextureSubresourceRange{
                .aspectMask = aspectMask(), .levelCount = 1 } },
        });
    } else {
        // cannot clear compressed formats
        if (getTextureDataType(mFormat) == TextureDataType::Compressed)
            return false;

        const auto sampleType = getTextureSampleType(mFormat);
        transformClearColor(color, sampleType);

        context.commandRecorder->clearColorTexture({
            .texture = mTexture,
            .layout = mCurrentLayout,
            .clearValue = KDGpu::ColorClearValue{ static_cast<float>(color[0]),
                static_cast<float>(color[1]), static_cast<float>(color[2]),
                static_cast<float>(color[3]) },
            .ranges = { KDGpu::TextureSubresourceRange{
                .aspectMask = aspectMask(), .levelCount = 1 } },
        });
    }
    return true;
}

bool VKTexture::copy(VKContext &context, VKTexture &source)
{
    if (!source.prepareTransferSource(context))
        return false;

    reload(true);
    createAndUpload(context);
    mDeviceCopyModified = true;

    if (!mTexture.isValid())
        return false;

    memoryBarrier(*context.commandRecorder,
        KDGpu::TextureLayout::TransferDstOptimal,
        KDGpu::AccessFlagBit::TransferWriteBit,
        KDGpu::PipelineStageFlagBit::TransferBit);

    const auto layerCount = vkArrayLayerCount(mKind, mLayers);
    const auto levelCount = std::min(levels(), source.levels());
    auto regions = std::vector<KDGpu::TextureCopyRegion>();
    regions.reserve(static_cast<size_t>(levelCount));
    for (auto level = 0; level < levelCount; ++level) {
        const auto mipLevel = static_cast<uint32_t>(level);
        regions.push_back(KDGpu::TextureCopyRegion{
            .srcSubresource{
                .aspectMask = source.aspectMask(),
                .mipLevel = mipLevel,
                .layerCount = layerCount,
            },
            .dstSubresource{
                .aspectMask = aspectMask(),
                .mipLevel = mipLevel,
                .layerCount = layerCount,
            },
            .extent = {
                // Vulkan defines the copy extent in source-image texels and
                // size-adjusts the destination when block extents differ.
                static_cast<uint32_t>(source.mData.getLevelWidth(level)),
                static_cast<uint32_t>(source.mData.getLevelHeight(level)),
                static_cast<uint32_t>(source.mKind.dimensions == 3
                        ? source.mData.getLevelDepth(level)
                        : 1),
            },
        });
    }

    context.commandRecorder->copyTextureToTexture({
        .srcTexture = source.texture(),
        .srcLayout = source.currentLayout(),
        .dstTexture = texture(),
        .dstLayout = mCurrentLayout,
        .regions = regions,
    });

    mData.setRowOrder(source.mData.rowOrder());
    return true;
}

bool VKTexture::swap(VKContext &context, VKTexture &other)
{
    reload(false);
    createAndUpload(context);
    other.reload(false);
    other.createAndUpload(context);
    if (!TextureBase::swap(other))
        return false;

    std::swap(mTextureBuffer, other.mTextureBuffer);
    std::swap(mCreated, other.mCreated);
    std::swap(mUsage, other.mUsage);
    std::swap(mKtxTexture, other.mKtxTexture);
    std::swap(mTexture, other.mTexture);
    std::swap(mTextureViews, other.mTextureViews);
    std::swap(mCurrentLayout, other.mCurrentLayout);
    std::swap(mCurrentAccessMask, other.mCurrentAccessMask);
    std::swap(mCurrentStage, other.mCurrentStage);
    return true;
}

bool VKTexture::generateMipmaps(VKContext &context)
{
    reload(false);
    createAndUpload(context);
    if (levels() <= 1)
        return true;
    if (!generateLevels(context))
        return false;
    mDeviceCopyModified = true;
    return true;
}

bool VKTexture::generateLevels(VKContext &context)
{
    if (levels() > 1) {
        if (!canGenerateMipmaps() || !mTexture.isValid())
            return false;
        const auto options = KDGpu::GenerateMipMapsOptions{
            .texture = mTexture,
            .layout = mCurrentLayout,
            .srcStages = mCurrentStage,
            .srcMask = mCurrentAccessMask,
            .newLayout = KDGpu::TextureLayout::TransferSrcOptimal,
            .extent = {
                .width = static_cast<uint32_t>(mWidth),
                .height = static_cast<uint32_t>(mHeight),
                .depth = static_cast<uint32_t>(mDepth),
            },
            .mipLevels = static_cast<uint32_t>(levels()),
            .layerCount = vkArrayLayerCount(mKind, mLayers),
        };
        context.commandRecorder->generateMipMaps(options);
        mCurrentStage = KDGpu::PipelineStageFlagBit::TransferBit;
        mCurrentLayout = options.newLayout;
        mCurrentAccessMask = KDGpu::AccessFlagBit::TransferReadBit;
    }
    return true;
}

void VKTexture::release(KDGpu::Device &device)
{
    if (std::exchange(mCreated, false)) {
        const auto textureValid = mTexture.isValid();
        mShareHandle.reset();
        mTextureViews.clear();
        mTexture = { };

        if (textureValid && mKtxTexture.vkDestroyImage) {
            auto vkDevice = static_cast<KDGpu::VulkanDevice *>(
                device.graphicsApi()->resourceManager()->getDevice(device));
            ktxVulkanTexture_Destruct(&mKtxTexture, vkDevice->device, nullptr);
        }
        mKtxTexture = { };
    }
}

KDGpu::Format VKTexture::getVkFormat(KDGpu::Device &device)
{
    const auto requestedFormat = toKDGpu(mFormat);
    if (mFormat != Texture::Format::NoFormat
        && requestedFormat == KDGpu::Format::UNDEFINED) {
        mMessages.insert(mItemId, MessageType::UnsupportedTextureFormat);
        return KDGpu::Format::UNDEFINED;
    }

    const auto dataFormat = static_cast<KDGpu::Format>(mData.getVkFormat());
    const auto format = (dataFormat == KDGpu::Format::UNDEFINED
            ? requestedFormat
            : dataFormat);

    if (format == KDGpu::Format::UNDEFINED) {
        mMessages.insert(mItemId, MessageType::UnsupportedTextureFormat);
        return format;
    }

    const auto properties = device.adapter()->formatProperties(format);
    if (!properties.optimalTilingFeatures) {
        mMessages.insert(mItemId, MessageType::UnsupportedTextureFormat);
        return KDGpu::Format::UNDEFINED;
    }
    return format;
}

void VKTexture::createAndUpload(VKContext &context)
{
    if (mSystemCopyModified)
        release(context.device);

    if (std::exchange(mCreated, true))
        return;

    const auto format = getVkFormat(context.device);
    if (format == KDGpu::Format::UNDEFINED)
        return;

    const auto textureOptions = KDGpu::TextureOptions{
        .type = getKDTextureType(mKind),
        .format = format,
        .extent = {
            static_cast<uint32_t>(mWidth),
            static_cast<uint32_t>(mHeight),
            static_cast<uint32_t>(mDepth),
        },
        .mipLevels = static_cast<uint32_t>(levels()),
        .arrayLayers = vkArrayLayerCount(mKind, mLayers),
        .samples = getKDSampleCount(mSamples),
        .usage = mUsage,
        .memoryUsage = KDGpu::MemoryUsage::GpuOnly,
    };

    if (mSamples == 1 && mKind.color) {
        const auto isSampled =
            (mUsage & KDGpu::TextureUsageFlagBits::SampledBit);
        const auto finalLayout = (isSampled
                ? KDGpu::TextureLayout::ShaderReadOnlyOptimal
                : KDGpu::TextureLayout::TransferSrcOptimal);

        if (mData.uploadVK(&context.ktxDeviceInfo, &mKtxTexture,
                static_cast<VkImageUsageFlags>(mUsage.toInt()),
                static_cast<VkImageLayout>(finalLayout))) {
            auto vkApi = static_cast<KDGpu::VulkanGraphicsApi *>(
                context.device.graphicsApi());
            mTexture = vkApi->createTextureFromExistingVkImage(context.device,
                textureOptions, mKtxTexture.image);
            mCurrentLayout = finalLayout;
            mCurrentAccessMask = (isSampled
                    ? KDGpu::AccessFlagBit::MemoryReadBit
                    : KDGpu::AccessFlagBit::TransferReadBit);
            mCurrentStage = KDGpu::PipelineStageFlagBit::AllCommandsBit;
        } else {
            mMessages.insert(mItemId, MessageType::UploadingImageFailed);
        }
    }

    if (!mTexture.isValid()) {
        mTexture = context.device.createTexture(textureOptions);
        mCurrentLayout = textureOptions.initialLayout;
    }

    updateShareHandle();

    mSystemCopyModified = mDeviceCopyModified = false;
    if (std::exchange(mGenerateOnUpload, false) && !generateLevels(context))
        mMessages.insert(mItemId, MessageType::GeneratingMipmapsFailed);
}

void VKTexture::updateShareHandle()
{
    mShareHandle = std::make_shared<ShareHandleData>(ShareHandleData{
        ShareHandleType::VK_TEXTURE_PTR,
        const_cast<VKTexture *>(this),
    });
}

void VKTexture::beginDownload(VKContext &context)
{
    if (!mTexture.isValid() || mData.isNull())
        return;

    // Detach before computing offsets. KTX2 stores levels in reverse order.
    mData.getWriteonlyData();
    Q_ASSERT(!mDownloadBuffer.isValid());
    mDownloadBuffer = context.device.createBuffer(KDGpu::BufferOptions{
        .size = static_cast<size_t>(mData.getDataSize()),
        .usage = KDGpu::BufferUsageFlagBits::TransferDstBit
            | KDGpu::BufferUsageFlagBits::TransferSrcBit,
        .memoryUsage = KDGpu::MemoryUsage::CpuOnly,
    });

    if (samples() > 1) {
        Q_ASSERT(levels() == 1);
        mResolveTexture = context.device.createTexture(KDGpu::TextureOptions{
            .type = KDGpu::TextureType::TextureType2D,
            .format = toKDGpu(format()),
            .extent = { static_cast<uint32_t>(width()),
                static_cast<uint32_t>(height()), static_cast<uint32_t>(1) },
            .mipLevels = 1,
            .arrayLayers = static_cast<uint32_t>(layers()),
            .samples = KDGpu::SampleCountFlagBits::Samples1Bit,
            .tiling = KDGpu::TextureTiling::Optimal,
            .usage = KDGpu::TextureUsageFlagBits::TransferDstBit
                | KDGpu::TextureUsageFlagBits::TransferSrcBit,
            .memoryUsage = KDGpu::MemoryUsage::GpuOnly,
        });
        Q_ASSERT(mResolveTexture.isValid());
    }

    const auto range =
        KDGpu::TextureSubresourceRange{ .aspectMask = aspectMask() };

    prepareTransferSource(context);

    auto copySource = KDGpu::Handle<KDGpu::Texture_t>(texture());

    if (mResolveTexture.isValid()) {
        context.commandRecorder->textureMemoryBarrier({
            .srcStages = KDGpu::PipelineStageFlagBit::TransferBit,
            .srcMask = KDGpu::AccessFlagBit::None,
            .dstStages = KDGpu::PipelineStageFlagBit::TransferBit,
            .dstMask = KDGpu::AccessFlagBit::TransferWriteBit,
            .oldLayout = KDGpu::TextureLayout::Undefined,
            .newLayout = KDGpu::TextureLayout::TransferDstOptimal,
            .texture = mResolveTexture,
            .range = range,
        });

        context.commandRecorder->resolveTexture({ 
                    .srcTexture = texture(),
                    .srcLayout = KDGpu::TextureLayout::TransferSrcOptimal,
                    .dstTexture = mResolveTexture,
                    .dstLayout = KDGpu::TextureLayout::TransferDstOptimal,
                    .regions = { { .extent = {
                                       .width = static_cast<uint32_t>(width()),
                                       .height = static_cast<uint32_t>(height()),
                                       .depth = 1,
                                   }, } }, 
                  });

        context.commandRecorder->textureMemoryBarrier({
            .srcStages = KDGpu::PipelineStageFlagBit::TransferBit,
            .srcMask = KDGpu::AccessFlagBit::TransferWriteBit,
            .dstStages = KDGpu::PipelineStageFlagBit::TransferBit,
            .dstMask = KDGpu::AccessFlagBit::TransferReadBit,
            .oldLayout = KDGpu::TextureLayout::TransferDstOptimal,
            .newLayout = KDGpu::TextureLayout::TransferSrcOptimal,
            .texture = mResolveTexture,
            .range = range,
        });

        copySource = mResolveTexture;
    }

    context.commandRecorder->bufferMemoryBarrier({
        .srcStages = KDGpu::PipelineStageFlagBit::TransferBit,
        .srcMask = KDGpu::AccessFlagBit::None,
        .dstStages = KDGpu::PipelineStageFlagBit::TransferBit,
        .dstMask = KDGpu::AccessFlagBit::TransferWriteBit,
        .buffer = mDownloadBuffer,
    });

    auto regions = std::vector<KDGpu::BufferTextureCopyRegion>();
    for (auto level = 0; level < levels(); ++level)
        for (auto layer = 0; layer < mData.layers(); ++layer)
            for (auto face = 0; face < mData.faces(); ++face)
                regions.push_back(KDGpu::BufferTextureCopyRegion{
                    .bufferOffset = mData.getOffset(level, layer, face),
                    .textureSubResource{
                        .aspectMask = aspectMask(),
                        .mipLevel = static_cast<uint32_t>(level),
                        .baseArrayLayer = static_cast<uint32_t>(
                            layer * mData.faces() + face),
                    },
                    .textureExtent{
                        .width = static_cast<uint32_t>(mData.getLevelWidth(level)),
                        .height = static_cast<uint32_t>(mData.getLevelHeight(level)),
                        .depth = static_cast<uint32_t>(mData.getLevelDepth(level)),
                    },
                });
    context.commandRecorder->copyTextureToBuffer({
        .srcTexture = copySource,
        .srcTextureLayout = KDGpu::TextureLayout::TransferSrcOptimal,
        .dstBuffer = mDownloadBuffer,
        .regions = regions,
    });

    context.commandRecorder->bufferMemoryBarrier({
        .srcStages = KDGpu::PipelineStageFlagBit::TransferBit,
        .srcMask = KDGpu::AccessFlagBit::TransferWriteBit,
        .dstStages = KDGpu::PipelineStageFlagBit::TransferBit,
        .dstMask = KDGpu::AccessFlagBit::MemoryReadBit,
        .buffer = mDownloadBuffer,
    });

    mSystemCopyModified = mDeviceCopyModified = false;
}

bool VKTexture::finishDownload()
{
    if (!mDownloadBuffer.isValid())
        return false;

    const auto mappedData = mDownloadBuffer.map();
    const auto rowOrder = mData.rowOrder();
    std::memcpy(mData.getWriteonlyData() - mData.getOffset(0, 0, 0), mappedData,
        mData.getDataSize());
    mData.setRowOrder(rowOrder);
    mDownloadBuffer.unmap();
    mDownloadBuffer = { };
    return true;
}

KDGpu::TextureAspectFlagBits VKTexture::aspectMask() const
{
    const auto depthStencilBits = static_cast<KDGpu::TextureAspectFlagBits>(
        static_cast<uint32_t>(KDGpu::TextureAspectFlagBits::DepthBit)
        | static_cast<uint32_t>(KDGpu::TextureAspectFlagBits::StencilBit));
    return (mKind.stencil && mKind.depth ? depthStencilBits
            : mKind.stencil ? KDGpu::TextureAspectFlagBits::StencilBit
            : mKind.depth   ? KDGpu::TextureAspectFlagBits::DepthBit
                            : KDGpu::TextureAspectFlagBits::ColorBit);
}

void VKTexture::memoryBarrier(KDGpu::CommandRecorder &commandRecorder,
    KDGpu::TextureLayout layout, KDGpu::AccessFlags accessMask,
    KDGpu::PipelineStageFlags stage)
{
    if (!mTexture.isValid())
        return;

    if (layout == KDGpu::TextureLayout::General
        && stage == KDGpu::PipelineStageFlagBit::AllCommandsBit)
        accessMask = KDGpu::AccessFlagBit::MemoryReadBit | KDGpu::AccessFlagBit::MemoryWriteBit;
    commandRecorder.textureMemoryBarrier(KDGpu::TextureMemoryBarrierOptions{
        .srcStages = mCurrentStage,
        .srcMask = mCurrentAccessMask,
        .dstStages = stage,
        .dstMask = accessMask,
        .oldLayout = mCurrentLayout,
        .newLayout = layout,
        .texture = mTexture,
        .range = { .aspectMask = aspectMask() },
    });
    mCurrentStage = stage;
    mCurrentLayout = layout;
    mCurrentAccessMask = accessMask;
}

ShareHandleData VKTexture::getExternalMemoryShareHandle(VKContext &context)
{
    if (!std::exchange(mCreated, true)) {
        const auto format = getVkFormat(context.device);
        if (format == KDGpu::Format::UNDEFINED)
            return { };

        const auto textureOptions = KDGpu::TextureOptions{
            .type = getKDTextureType(mKind),
            .format = format,
            .extent = {
                static_cast<uint32_t>(mWidth),
                static_cast<uint32_t>(mHeight),
                static_cast<uint32_t>(mDepth),
            },
            .mipLevels = static_cast<uint32_t>(levels()),
            .arrayLayers = vkArrayLayerCount(mKind, mLayers),
            .samples = getKDSampleCount(mSamples),
            .usage = mUsage,
            .memoryUsage = KDGpu::MemoryUsage::GpuOnly,
#if defined(KDGPU_PLATFORM_WIN32)
            .externalMemoryHandleType =
                KDGpu::ExternalMemoryHandleTypeFlagBits::OpaqueWin32,
#elif defined(KDGPU_PLATFORM_LINUX)
            .externalMemoryHandleType =
                KDGpu::ExternalMemoryHandleTypeFlagBits::OpaqueFD,
#endif
        };
        mTexture = context.device.createTexture(textureOptions);
        mSystemCopyModified = mDeviceCopyModified = false;
    }

    const auto memory = mTexture.externalMemoryHandle();
    if (memory.handle.index() == 0)
        return { };

#if defined(KDGPU_PLATFORM_WIN32)
    return {
        ShareHandleType::OPAQUE_WIN32,
        std::get<HANDLE>(memory.handle),
        memory.allocationSize,
        memory.allocationOffset,
        true,
    };
#else
    return {
        ShareHandleType::OPAQUE_FD,
        reinterpret_cast<void *>(intptr_t{ std::get<int>(memory.handle) }),
        memory.allocationSize,
        memory.allocationOffset,
        true,
    };
#endif
}
