#include "D3DTexture.h"
#include "SynchronizeLogic.h"
#include "D3DBuffer.h"
#include <QScopeGuard>
#include <cmath>

namespace {
    D3D12_RESOURCE_DIMENSION toResourceDimension(Texture::Target target)
    {
        using T = Texture::Target;
        switch (target) {
        case T::TargetBuffer:  return D3D12_RESOURCE_DIMENSION_BUFFER;
        case T::Target1D:
        case T::Target1DArray: return D3D12_RESOURCE_DIMENSION_TEXTURE1D;
        default:               return D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        case T::Target3D:      return D3D12_RESOURCE_DIMENSION_TEXTURE3D;
        }
    }

    D3D12_SRV_DIMENSION toSRVDimension(Texture::Target target, int samples)
    {
        using T = Texture::Target;
        switch (target) {
        case T::TargetBuffer:  return D3D12_SRV_DIMENSION_BUFFER;
        case T::Target1D:      return D3D12_SRV_DIMENSION_TEXTURE1D;
        case T::Target1DArray: return D3D12_SRV_DIMENSION_TEXTURE1DARRAY;
        case T::Target2DMultisample:
        case T::Target2D:
            return (samples <= 1 ? D3D12_SRV_DIMENSION_TEXTURE2D
                                 : D3D12_SRV_DIMENSION_TEXTURE2DMS);
        case T::Target2DMultisampleArray:
        case T::Target2DArray:
            return (samples <= 1 ? D3D12_SRV_DIMENSION_TEXTURE2DARRAY
                                 : D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY);
        case T::Target3D:           return D3D12_SRV_DIMENSION_TEXTURE3D;
        case T::TargetCubeMap:      return D3D12_SRV_DIMENSION_TEXTURECUBE;
        case T::TargetCubeMapArray: return D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
        //return D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        default:                    break;
        }
        Q_ASSERT(!"not handled target");
        return D3D12_SRV_DIMENSION_UNKNOWN;
    }

    D3D12_UAV_DIMENSION toUAVDimension(Texture::Target target, int samples)
    {
        using T = Texture::Target;
        switch (target) {
        case T::TargetBuffer:  return D3D12_UAV_DIMENSION_BUFFER;
        case T::Target1D:      return D3D12_UAV_DIMENSION_TEXTURE1D;
        case T::Target1DArray: return D3D12_UAV_DIMENSION_TEXTURE1DARRAY;
        case T::Target2DMultisample:
        case T::Target2D:
            return (samples <= 1 ? D3D12_UAV_DIMENSION_TEXTURE2D
                                 : D3D12_UAV_DIMENSION_TEXTURE2DMS);
        case T::TargetCubeMap:
        case T::TargetCubeMapArray:
        case T::Target2DMultisampleArray:
        case T::Target2DArray:
            return (samples <= 1 ? D3D12_UAV_DIMENSION_TEXTURE2DARRAY
                                 : D3D12_UAV_DIMENSION_TEXTURE2DMSARRAY);
        case T::Target3D: return D3D12_UAV_DIMENSION_TEXTURE3D;
        default:          break;
        }
        Q_ASSERT(!"not handled target");
        return D3D12_UAV_DIMENSION_UNKNOWN;
    }

    D3D12_RTV_DIMENSION toRTVDimension(Texture::Target target, int samples)
    {
        using T = Texture::Target;
        switch (target) {
        case T::TargetBuffer:  return D3D12_RTV_DIMENSION_BUFFER;
        case T::Target1D:      return D3D12_RTV_DIMENSION_TEXTURE1D;
        case T::Target1DArray: return D3D12_RTV_DIMENSION_TEXTURE1DARRAY;
        case T::Target2DMultisample:
        case T::Target2D:
            return (samples <= 1 ? D3D12_RTV_DIMENSION_TEXTURE2D
                                 : D3D12_RTV_DIMENSION_TEXTURE2DMS);
        case T::TargetCubeMap:
        case T::TargetCubeMapArray:
        case T::Target2DMultisampleArray:
        case T::Target2DArray:
            return (samples <= 1 ? D3D12_RTV_DIMENSION_TEXTURE2DARRAY
                                 : D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY);
        case T::Target3D: return D3D12_RTV_DIMENSION_TEXTURE3D;
        default:          break;
        }
        return D3D12_RTV_DIMENSION_UNKNOWN;
    }

    D3D12_DSV_DIMENSION toDSVDimension(Texture::Target target, int samples)
    {
        using T = Texture::Target;
        switch (target) {
        case T::Target1D:      return D3D12_DSV_DIMENSION_TEXTURE1D;
        case T::Target1DArray: return D3D12_DSV_DIMENSION_TEXTURE1DARRAY;
        case T::Target2DMultisample:
        case T::Target2D:
            return (samples <= 1 ? D3D12_DSV_DIMENSION_TEXTURE2D
                                 : D3D12_DSV_DIMENSION_TEXTURE2DMS);
        case T::TargetCubeMap:
        case T::TargetCubeMapArray:
        case T::Target2DMultisampleArray:
        case T::Target2DArray:
            return (samples <= 1 ? D3D12_DSV_DIMENSION_TEXTURE2DARRAY
                                 : D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY);
        default: break;
        }
        return D3D12_DSV_DIMENSION_UNKNOWN;
    }
} // namespace

D3DTexture::D3DTexture(const Texture &texture, D3DRenderSession &renderSession)
    : TextureBase(texture, renderSession)
{
}

D3DTexture::D3DTexture(const Buffer &buffer, D3DBuffer *textureBuffer,
    Texture::Format format, D3DRenderSession &renderSession)
    : TextureBase(buffer, format, renderSession)
    , mTextureBuffer(textureBuffer)
{
}

D3DTexture::D3DTexture(TextureData data, int samples, ItemId itemId)
    : TextureBase(std::move(data), samples, itemId)
{
}

D3DTexture::~D3DTexture()
{
    mShareHandle.reset();
}

D3D12_SHADER_RESOURCE_VIEW_DESC D3DTexture::shaderResourceViewDesc(
    TextureView view) const
{
    auto desc = D3D12_SHADER_RESOURCE_VIEW_DESC{
        .Format = toDXGIShaderResourceFormat(mFormat),
        .ViewDimension = toSRVDimension(mTarget, mSamples),
        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
    };
    const auto level = static_cast<UINT>(view.baseLevel);
    const auto faces = mKind.cubeMap ? 6u : 1u;
    const auto first = view.baseLayer * faces;
    const auto count = (view.layerCount ? view.layerCount : layers()) * faces;
    const auto mips = static_cast<UINT>(view.levelCount);
    switch (desc.ViewDimension) {
    case D3D12_SRV_DIMENSION_TEXTURE1D:
        desc.Texture1D = { level, mips };
        break;
    case D3D12_SRV_DIMENSION_TEXTURE1DARRAY:
        desc.Texture1DArray = { level, mips, first, count };
        break;
    case D3D12_SRV_DIMENSION_TEXTURE2D:
        desc.Texture2D = { level, mips };
        break;
    case D3D12_SRV_DIMENSION_TEXTURE2DARRAY:
        desc.Texture2DArray = { level, mips, first, count };
        break;
    case D3D12_SRV_DIMENSION_TEXTURE2DMS: break;
    case D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY:
        desc.Texture2DMSArray = { first, count };
        break;
    case D3D12_SRV_DIMENSION_TEXTURE3D:
        desc.Texture3D = { level, mips };
        break;
    case D3D12_SRV_DIMENSION_TEXTURECUBE:
        desc.TextureCube = { level, mips };
        break;
    case D3D12_SRV_DIMENSION_TEXTURECUBEARRAY:
        desc.TextureCubeArray = { level, mips, first, static_cast<UINT>(view.layerCount) };
        break;
    default: break;
    }
    return desc;
}

D3D12_UNORDERED_ACCESS_VIEW_DESC D3DTexture::unorderedAccessViewDesc(
    TextureView view) const
{
    auto desc = D3D12_UNORDERED_ACCESS_VIEW_DESC{
        .Format = toDXGIFormat(mFormat),
        .ViewDimension = toUAVDimension(mTarget, mSamples),
    };
    const auto level = static_cast<UINT>(view.baseLevel);
    const auto faces = mKind.cubeMap ? 6u : 1u;
    const auto first = view.baseLayer * faces;
    const auto count = (view.layerCount ? view.layerCount : layers()) * faces;
    switch (desc.ViewDimension) {
    case D3D12_UAV_DIMENSION_TEXTURE1D:
        desc.Texture1D = { level };
        break;
    case D3D12_UAV_DIMENSION_TEXTURE1DARRAY:
        desc.Texture1DArray = { level, first, count };
        break;
    case D3D12_UAV_DIMENSION_TEXTURE2D:
        desc.Texture2D = { level };
        break;
    case D3D12_UAV_DIMENSION_TEXTURE2DARRAY:
        desc.Texture2DArray = { level, first, count };
        break;
    case D3D12_UAV_DIMENSION_TEXTURE2DMS: break;
    case D3D12_UAV_DIMENSION_TEXTURE2DMSARRAY:
        desc.Texture2DMSArray = { first, count };
        break;
    case D3D12_UAV_DIMENSION_TEXTURE3D:
        desc.Texture3D = { level, 0, ~UINT{ 0 } };
        break;
    default: break;
    }
    return desc;
}

D3D12_RENDER_TARGET_VIEW_DESC D3DTexture::renderTargetViewDesc(
    TextureView view) const
{
    auto desc = D3D12_RENDER_TARGET_VIEW_DESC{
        .Format = toDXGIFormat(mFormat),
        .ViewDimension = toRTVDimension(mTarget, mSamples),
    };
    const auto level = static_cast<UINT>(view.baseLevel);
    const auto faces = mKind.cubeMap ? 6u : 1u;
    const auto first = view.baseLayer * faces;
    const auto count = (view.layerCount ? view.layerCount : layers()) * faces;
    switch (desc.ViewDimension) {
    case D3D12_RTV_DIMENSION_TEXTURE1D:
        desc.Texture1D = { level };
        break;
    case D3D12_RTV_DIMENSION_TEXTURE1DARRAY:
        desc.Texture1DArray = { level, first, count };
        break;
    case D3D12_RTV_DIMENSION_TEXTURE2D:
        desc.Texture2D = { level };
        break;
    case D3D12_RTV_DIMENSION_TEXTURE2DARRAY:
        desc.Texture2DArray = { level, first, count };
        break;
    case D3D12_RTV_DIMENSION_TEXTURE2DMS: break;
    case D3D12_RTV_DIMENSION_TEXTURE2DMSARRAY:
        desc.Texture2DMSArray = { first, count };
        break;
    case D3D12_RTV_DIMENSION_TEXTURE3D:
        desc.Texture3D = { level, 0, ~UINT{ 0 } };
        break;
    default: break;
    }
    return desc;
}

D3D12_DEPTH_STENCIL_VIEW_DESC D3DTexture::depthStencilViewDesc(
    TextureView view) const
{
    auto desc = D3D12_DEPTH_STENCIL_VIEW_DESC{
        .Format = toDXGIFormat(mFormat),
        .ViewDimension = toDSVDimension(mTarget, mSamples),
    };
    const auto level = static_cast<UINT>(view.baseLevel);
    const auto faces = mKind.cubeMap ? 6u : 1u;
    const auto first = view.baseLayer * faces;
    const auto count = (view.layerCount ? view.layerCount : layers()) * faces;
    switch (desc.ViewDimension) {
    case D3D12_DSV_DIMENSION_TEXTURE1D:
        desc.Texture1D = { level };
        break;
    case D3D12_DSV_DIMENSION_TEXTURE1DARRAY:
        desc.Texture1DArray = { level, first, count };
        break;
    case D3D12_DSV_DIMENSION_TEXTURE2D:
        desc.Texture2D = { level };
        break;
    case D3D12_DSV_DIMENSION_TEXTURE2DARRAY:
        desc.Texture2DArray = { level, first, count };
        break;
    case D3D12_DSV_DIMENSION_TEXTURE2DMS: break;
    case D3D12_DSV_DIMENSION_TEXTURE2DMSARRAY:
        desc.Texture2DMSArray = { first, count };
        break;
    default: break;
    }
    return desc;
}

void D3DTexture::prepareShaderResourceView(D3DContext &context,
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor, TextureView view)
{
    if (mTextureBuffer) {
        const auto texelSize = getTextureStride(mFormat);
        mTextureBuffer->prepareTextureBufferShaderResourceView(context,
            descriptor, toDXGIFormat(mFormat), texelSize);
        return;
    }

    reload(false);
    create(context);
    upload(context);
    resourceBarrier(context, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE, view);

    const auto srvDesc = shaderResourceViewDesc(view);
    context.device.CreateShaderResourceView(resource(), &srvDesc, descriptor);
}

void D3DTexture::prepareUnorderedAccessView(D3DContext &context,
    D3D12_CPU_DESCRIPTOR_HANDLE descriptor, TextureView view)
{
    if (mTextureBuffer) {
        const auto texelSize = getTextureStride(mFormat);
        mTextureBuffer->prepareTextureBufferUnorderedAccessView(context,
            descriptor, toDXGIFormat(mFormat), texelSize);
        return;
    }

    reload(true);
    create(context);
    upload(context);
    resourceBarrier(context, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, view);

    const auto uavDesc = unorderedAccessViewDesc(view);
    context.device.CreateUnorderedAccessView(resource(), nullptr, &uavDesc,
        descriptor);

    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::TopToBottom);
}

void D3DTexture::prepareRenderTargetView(D3DContext &context, TextureView view)
{
    reload(true);
    create(context);
    upload(context);
    resourceBarrier(context, D3D12_RESOURCE_STATE_RENDER_TARGET, view);
    mSystemCopyModified = false;
    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::TopToBottom);
}

void D3DTexture::prepareDepthStencilView(D3DContext &context, TextureView view)
{
    reload(true);
    create(context);
    resourceBarrier(context, D3D12_RESOURCE_STATE_DEPTH_WRITE, view);
    mSystemCopyModified = false;
    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::TopToBottom);
}

bool D3DTexture::clear(D3DContext &context, std::array<double, 4> color,
    double depth, int stencil)
{
    reload(true);
    if (mKind.color
        && getTextureDataType(mFormat) == TextureDataType::Compressed)
        return false;

    const auto format = toDXGIFormat(mFormat);
    auto formatSupport = D3D12_FEATURE_DATA_FORMAT_SUPPORT{
        .Format = format,
    };
    const auto requiredSupport = (mKind.depth || mKind.stencil
            ? D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL
            : D3D12_FORMAT_SUPPORT1_RENDER_TARGET);
    if (!format
        || FAILED(
            context.device.CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT,
                &formatSupport, sizeof(formatSupport)))
        || !(formatSupport.Support1 & requiredSupport))
        return false;

    if (mSamples > 1) {
        auto sampleSupport = D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS{
            .Format = format,
            .SampleCount = static_cast<UINT>(mSamples),
        };
        if (FAILED(context.device.CheckFeatureSupport(
                D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &sampleSupport,
                sizeof(sampleSupport)))
            || !sampleSupport.NumQualityLevels)
            return false;
    }

    mDeviceCopyModified = true;
    mData.setRowOrder(TextureData::RowOrder::TopToBottom);

    mClearValue.Format = toDXGIFormat(mFormat);

    if (mKind.depth || mKind.stencil) {
        mClearValue.DepthStencil = {
            .Depth = static_cast<float>(depth),
            .Stencil = static_cast<uint8_t>(stencil),
        };
        create(context);
        if (!mResource)
            return false;

        auto flags = D3D12_CLEAR_FLAGS{ };
        if (mKind.depth)
            flags |= D3D12_CLEAR_FLAG_DEPTH;
        if (mKind.stencil)
            flags |= D3D12_CLEAR_FLAG_STENCIL;

        const auto desc = depthStencilViewDesc();
        if (!desc.Format || !desc.ViewDimension)
            return false;

        prepareDepthStencilView(context);
        context.renderTargetHelper.ClearDepthStencilView(
            context.graphicsCommandList.Get(), resource(), &desc, flags,
            static_cast<float>(depth), static_cast<uint8_t>(stencil), 0,
            nullptr);

    } else {
        const auto sampleType = getTextureSampleType(mFormat);
        transformClearColor(color, sampleType);

        float clearColor[4] = {
            static_cast<float>(color[0]),
            static_cast<float>(color[1]),
            static_cast<float>(color[2]),
            static_cast<float>(color[3]),
        };
        std::copy(std::begin(clearColor), std::end(clearColor),
            std::begin(mClearValue.Color));
        create(context);
        if (!mResource)
            return false;

        const auto desc = renderTargetViewDesc();
        if (!desc.ViewDimension)
            return false;

        prepareRenderTargetView(context);
        context.renderTargetHelper.ClearRenderTargetView(
            context.graphicsCommandList.Get(), resource(), &desc, clearColor, 0,
            nullptr);
    }
    return true;
}

bool D3DTexture::copy(D3DContext &context, D3DTexture &source)
{
    reload(true);
    create(context);
    upload(context);
    source.reload(false);
    source.create(context);
    source.upload(context);
    if (!mResource || !source.mResource)
        return false;

    resourceBarrier(context, D3D12_RESOURCE_STATE_COPY_DEST);
    source.resourceBarrier(context, D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (mTarget != source.mTarget || mSamples != source.mSamples
        || mLayers != source.mLayers || mDepth != source.mDepth)
        return false;
    const auto slices = mLayers * mData.faces();
    for (auto slice = 0; slice < slices; ++slice)
        for (auto level = 0; level < std::min(levels(), source.levels()); ++level) {
            const auto dest = CD3DX12_TEXTURE_COPY_LOCATION(resource(),
                static_cast<UINT>(slice * levels() + level));
            const auto src = CD3DX12_TEXTURE_COPY_LOCATION(source.resource(),
                static_cast<UINT>(slice * source.levels() + level));
            context.graphicsCommandList->CopyTextureRegion(&dest, 0, 0, 0,
                &src, nullptr);
        }
    mSystemCopyModified = false;
    mDeviceCopyModified = true;
    mData.setRowOrder(source.mData.rowOrder());
    return true;
}

bool D3DTexture::swap(D3DContext &context, D3DTexture &other)
{
    reload(false);
    create(context);
    upload(context);
    other.reload(false);
    other.create(context);
    other.upload(context);
    if (!TextureBase::swap(other))
        return false;

    std::swap(mTextureBuffer, other.mTextureBuffer);
    std::swap(mCreated, other.mCreated);
    std::swap(mResource, other.mResource);
    std::swap(mShareHandle, other.mShareHandle);
    std::swap(mCurrentState, other.mCurrentState);
    std::swap(mSubresourceStates, other.mSubresourceStates);
    std::swap(mClearValue, other.mClearValue);
    return true;
}

void D3DTexture::prepareExternalRead(D3DContext &context)
{
    if (mDeviceCopyModified)
        resourceBarrier(context, D3D12_RESOURCE_STATE_COMMON);
}

void D3DTexture::create(D3DContext &context)
{
    if (std::exchange(mCreated, true))
        return;

    const auto useTypelessFormat = (mKind.depth || mKind.stencil
        || mFormat == Texture::Format::SRGB8_Alpha8);
    auto dxgiFormat = (useTypelessFormat ? toDXGITypelessFormat(format())
                                         : toDXGIFormat(format()));
    if (!dxgiFormat) {
        mMessages.insert(mItemId, MessageType::UnsupportedTextureFormat);
        return;
    }

    if (mClearValue.Format == DXGI_FORMAT_UNKNOWN
        && (mKind.depth || mKind.stencil))
        mClearValue = {
            .Format = toDXGIFormat(format()),
            .DepthStencil = {
                .Depth = 1.0f,
                .Stencil = 0,
            },
        };

    auto flags = D3D12_RESOURCE_FLAGS{ mData.isCompressed()
            ? D3D12_RESOURCE_FLAG_NONE
            : mKind.depth || mKind.stencil
            ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL
            : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET };
    if (!mData.isCompressed() && !mKind.depth && !mKind.stencil
        && samples() == 1)
        flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS
            | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS;

    const auto faceSlices = depth() * (isCubemapTarget(target()) ? 6 : 1);
    const auto resourceDesc = D3D12_RESOURCE_DESC{
        .Dimension = toResourceDimension(target()),
        .Alignment = 0,
        .Width = static_cast<UINT64>(width()),
        .Height = static_cast<UINT>(height()),
        .DepthOrArraySize = static_cast<UINT16>(faceSlices * layers()),
        .MipLevels = static_cast<UINT16>(levels()),
        .Format = dxgiFormat,
        .SampleDesc = toDXGISampleDesc(samples()),
        .Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN,
        .Flags = flags,
    };
    const auto heapProperties =
        CD3DX12_HEAP_PROPERTIES(D3D12_HEAP_TYPE_DEFAULT);
    const auto cannotShare = samples() > 1 && (mKind.depth || mKind.stencil);
    const auto heapFlags =
        (cannotShare ? D3D12_HEAP_FLAG_NONE : D3D12_HEAP_FLAG_SHARED);
    if (FAILED(context.device.CreateCommittedResource(&heapProperties,
            heapFlags, &resourceDesc, D3D12_RESOURCE_STATE_COMMON,
            (mClearValue.Format != DXGI_FORMAT_UNKNOWN ? &mClearValue
                                                       : nullptr),
            IID_PPV_ARGS(&mResource)))) {
        mMessages.insert(mItemId, MessageType::CreatingTextureFailed);
        return;
    }

    if (cannotShare)
        return;

    auto shareHandle = HANDLE{ };
    AssertIfFailed(context.device.CreateSharedHandle(resource(), nullptr,
        GENERIC_ALL, nullptr, &shareHandle));
    mShareHandle = ShareHandleSource(
        new ShareHandleData{ ShareHandleType::D3D12_RESOURCE, shareHandle },
        [](const ShareHandleData *data) {
            if (data->handle)
                CloseHandle(static_cast<HANDLE>(data->handle));
            delete data;
        });
}

ComPtr<ID3D12Resource> D3DTexture::createStagingBuffer(D3DContext &context,
    D3D12_HEAP_TYPE type, uint64_t size)
{
    const auto stagingHeapProperties = CD3DX12_HEAP_PROPERTIES(type);
    const auto stagingBufferDesc = CD3DX12_RESOURCE_DESC::Buffer(size);
    const auto initialState = (type == D3D12_HEAP_TYPE_UPLOAD
            ? D3D12_RESOURCE_STATE_COPY_SOURCE
            : D3D12_RESOURCE_STATE_COPY_DEST);
    auto stagingBuffer = ComPtr<ID3D12Resource>();
    AssertIfFailed(context.device.CreateCommittedResource(
        &stagingHeapProperties, D3D12_HEAP_FLAG_NONE, &stagingBufferDesc,
        initialState, nullptr, IID_PPV_ARGS(&stagingBuffer)));

    context.stagingBuffers.push_back(stagingBuffer);
    return stagingBuffer;
}

void D3DTexture::upload(D3DContext &context)
{
    if (!mSystemCopyModified)
        return;

    if (!mResource || samples() > 1)
        return;

    const auto texDesc = mResource->GetDesc();
    const auto faceCount = (mKind.cubeMap ? 6 : 1);
    const auto arraySlices = (mKind.dimensions == 3 ? 1 : layers() * faceCount);
    const auto numSubresources = texDesc.MipLevels * arraySlices;
    auto stagingBufferSize = uint64_t{ };
    context.device.GetCopyableFootprints(&texDesc, 0, numSubresources, 0,
        nullptr, nullptr, nullptr, &stagingBufferSize);
    const auto stagingBuffer =
        createStagingBuffer(context, D3D12_HEAP_TYPE_UPLOAD, stagingBufferSize);

    resourceBarrier(context, D3D12_RESOURCE_STATE_COPY_DEST);

    auto subresourceData = std::vector<D3D12_SUBRESOURCE_DATA>();
    subresourceData.reserve(numSubresources);
    for (auto arraySlice = 0; arraySlice < arraySlices; ++arraySlice) {
        const auto layer = arraySlice / faceCount;
        const auto face = arraySlice % faceCount;
        for (auto level = 0; level < texDesc.MipLevels; ++level) {
            subresourceData.push_back({
                .pData = mData.getData(level, layer, face),
                .RowPitch = mData.getLevelStride(level),
                .SlicePitch = mData.getImageSize(level),
            });
        }
    }

    UpdateSubresources(context.graphicsCommandList.Get(), resource(),
        stagingBuffer.Get(), 0, 0, static_cast<UINT>(subresourceData.size()),
        subresourceData.data());

    mSystemCopyModified = mDeviceCopyModified = false;
    if (std::exchange(mGenerateOnUpload, false) && !generateLevels(context))
        mMessages.insert(mItemId, MessageType::GeneratingMipmapsFailed);
}

void D3DTexture::beginDownload(D3DContext &context)
{
    if (!mDeviceCopyModified)
        return;

    if (mData.isNull() || !mResource)
        return;

    if (samples() > 1)
        return;

    const auto texDesc = mResource->GetDesc();
    const auto faceCount = (mKind.cubeMap ? 6 : 1);
    const auto arraySlices = (mKind.dimensions == 3 ? 1 : layers() * faceCount);
    const auto numSubresources = texDesc.MipLevels * arraySlices;
    auto layouts =
        std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT>(numSubresources);
    auto rowCounts = std::vector<UINT>(numSubresources);
    auto rowSizes = std::vector<UINT64>(numSubresources);
    auto stagingBufferSize = UINT64{ };
    context.device.GetCopyableFootprints(&texDesc, 0, numSubresources, 0,
        layouts.data(), rowCounts.data(), rowSizes.data(), &stagingBufferSize);
    const auto stagingBuffer = createStagingBuffer(context,
        D3D12_HEAP_TYPE_READBACK, stagingBufferSize);

    resourceBarrier(context, D3D12_RESOURCE_STATE_COPY_SOURCE);

    mDownloadSubresources.clear();
    mDownloadSubresources.reserve(numSubresources);
    for (auto arraySlice = 0; arraySlice < arraySlices; ++arraySlice) {
        const auto layer = arraySlice / faceCount;
        const auto face = arraySlice % faceCount;
        for (auto level = 0; level < texDesc.MipLevels; ++level) {
            const auto i =
                static_cast<UINT>(level + arraySlice * texDesc.MipLevels);
            auto source = CD3DX12_TEXTURE_COPY_LOCATION(resource(), i);
            auto dest =
                CD3DX12_TEXTURE_COPY_LOCATION(stagingBuffer.Get(), layouts[i]);
            context.graphicsCommandList->CopyTextureRegion(&dest, 0, 0, 0,
                &source, nullptr);
            mDownloadSubresources.push_back(
                { layouts[i], rowCounts[i], rowSizes[i], level, layer, face });
        }
    }

    Q_ASSERT(!mDownloadBuffer);
    mDownloadBuffer = stagingBuffer;
    mSystemCopyModified = mDeviceCopyModified = false;
}

bool D3DTexture::finishDownload()
{
    if (!mDownloadBuffer)
        return false;

    auto mappedData = std::add_pointer_t<void>();
    auto readRange =
        D3D12_RANGE{ 0, static_cast<SIZE_T>(mDownloadBuffer->GetDesc().Width) };
    AssertIfFailed(mDownloadBuffer->Map(0, &readRange, &mappedData));
    const auto *sourceBase = static_cast<const uchar *>(mappedData);
    for (const auto &subresource : mDownloadSubresources) {
        const auto &footprint = subresource.layout.Footprint;
        const auto depth = static_cast<int>(footprint.Depth);
        for (auto z = 0; z < depth; ++z) {
            const auto faceSlice =
                (mKind.dimensions == 3 ? z : subresource.faceSlice);
            auto *dest = mData.getWriteonlyData(subresource.level,
                subresource.layer, faceSlice);
            if (!dest)
                continue;
            const auto *source = sourceBase + subresource.layout.Offset
                + static_cast<size_t>(z) * footprint.RowPitch
                    * subresource.rowCount;
            const auto destStride = mData.getLevelStride(subresource.level);
            const auto bytesPerRow = static_cast<size_t>(
                std::min<UINT64>(subresource.rowSize, destStride));
            for (auto row = 0u; row < subresource.rowCount; ++row)
                std::memcpy(dest + static_cast<size_t>(row) * destStride,
                    source + static_cast<size_t>(row) * footprint.RowPitch,
                    bytesPerRow);
        }
    }
    mDownloadBuffer->Unmap(0, nullptr);
    mDownloadBuffer.Reset();
    mDownloadSubresources.clear();
    return true;
}

void D3DTexture::resourceBarrier(D3DContext &context,
    D3D12_RESOURCE_STATES state, TextureView view)
{
    if (!mResource)
        return;

    const auto transition = [&](D3D12_RESOURCE_STATES &before, UINT index) {
        if (before == state)
            return;
        const auto barrier = CD3DX12_RESOURCE_BARRIER::Transition(resource(),
            before, state, index);
        context.graphicsCommandList->ResourceBarrier(1, &barrier);
        before = state;
    };
    if (state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
        const auto barrier = CD3DX12_RESOURCE_BARRIER::UAV(resource());
        context.graphicsCommandList->ResourceBarrier(1, &barrier);
    }

    const auto whole = !view.levelCount
        || (view.levelCount == levels() && view.layerCount == layers());
    if (whole && mSubresourceStates.empty()) {
        transition(mCurrentState, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES);
        return;
    }
    const auto faces = mKind.cubeMap ? 6 : 1;
    if (whole)
        view = { 0, levels(), 0, layers() };
    if (mSubresourceStates.empty())
        mSubresourceStates.resize(levels() * layers() * faces, mCurrentState);
    for (auto layer = view.baseLayer * faces;
         layer < (view.baseLayer + view.layerCount) * faces; ++layer)
        for (auto i = 0; i < view.levelCount; ++i) {
            const auto index = layer * levels() + view.baseLevel + i;
            transition(mSubresourceStates[index], index);
        }
    if (whole) {
        mCurrentState = state;
        mSubresourceStates.clear();
    }
}
