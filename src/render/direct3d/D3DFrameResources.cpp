#include "D3DFrameResources.h"
#include "D3DBuffer.h"
#include <algorithm>
#include <cstring>

namespace {
    constexpr UINT64 uploadPageSize = 256 * 1024;
}

void D3DFrameResources::beginFrame()
{
    for (auto &page : mViews)
        page.used = 0;
    for (auto &page : mSamplers)
        page.used = 0;
    // Release oversized pages after an idle frame, e.g. after loading a scene.
    std::erase_if(mUploads, [](const auto &page) {
        return !page.used && page.capacity > uploadPageSize;
    });
    for (auto &page : mUploads)
        page.used = 0;
}

auto D3DFrameResources::allocateDescriptors(D3D12_DESCRIPTOR_HEAP_TYPE type,
    UINT count) -> Descriptors
{
    if (!count)
        return {};

    // A draw can bind only one heap of each type. Keep all its tables of
    // that type together, even if the request exceeds the usual page size.
    const auto sampler = type == D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
    Q_ASSERT(sampler || type == D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    auto &pages = sampler ? mSamplers : mViews;
    auto it = std::find_if(pages.begin(), pages.end(), [&](const auto &page) {
        return count <= page.capacity - page.used;
    });
    if (it == pages.end()) {
        auto page = DescriptorPage{};
        page.capacity = std::max(count, sampler ? 512u : 2048u);
        const auto desc = D3D12_DESCRIPTOR_HEAP_DESC{
            .Type = type,
            .NumDescriptors = page.capacity,
            .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,
        };
        if (FAILED(mDevice.CreateDescriptorHeap(&desc, IID_PPV_ARGS(&page.heap))))
            return {};
        it = pages.insert(it, std::move(page));
    }

    const auto stride = mDevice.GetDescriptorHandleIncrementSize(type);
    const auto offset = it->used;
    it->used += count;
    return { it->heap.Get(),
        CD3DX12_CPU_DESCRIPTOR_HANDLE(it->heap->GetCPUDescriptorHandleForHeapStart(),
            offset, stride),
        CD3DX12_GPU_DESCRIPTOR_HANDLE(it->heap->GetGPUDescriptorHandleForHeapStart(),
            offset, stride),
        stride };
}

auto D3DFrameResources::upload(std::span<const std::byte> data) -> Upload
{
    if (data.empty())
        return {};

    // Constant buffers require 256-byte alignment, which also satisfies
    // ray-tracing shader table alignment.
    constexpr auto alignment = UINT64{ D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT };
    const auto size = (data.size() + alignment - 1) & ~(alignment - 1);
    auto it = std::find_if(mUploads.begin(), mUploads.end(), [&](const auto &page) {
        return (size > uploadPageSize || page.capacity == uploadPageSize)
            && size <= page.capacity - page.used;
    });
    if (it == mUploads.end()) {
        auto page = UploadPage{};
        page.capacity = std::max(size, uploadPageSize);
        page.resource = createBuffer(mDevice, page.capacity, D3D12_HEAP_TYPE_UPLOAD,
            D3D12_RESOURCE_STATE_GENERIC_READ);
        const auto noReads = D3D12_RANGE{ 0, 0 };
        void *mapped = nullptr;
        if (!page.resource || FAILED(page.resource->Map(0, &noReads, &mapped)))
            return {};
        // Upload pages stay mapped for their entire lifetime.
        page.mapped = static_cast<std::byte *>(mapped);
        it = mUploads.insert(it, std::move(page));
    }

    const auto offset = it->used;
    it->used += size;
    std::memcpy(it->mapped + offset, data.data(), data.size());
    return { it->resource.Get(), offset, size };
}
