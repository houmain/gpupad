#pragma once
#if defined(D3D_ENABLED)

#  include "render/ShaderCompiler_Microsoft.h"
#  include "d3dx12.h"
#  include <span>
#  include <vector>

// The session waits for its fence before reusing any recorded ranges.
class D3DFrameResources
{
public:
    explicit D3DFrameResources(ID3D12Device &device) : mDevice(device) { }

    struct Descriptors
    {
        ID3D12DescriptorHeap *heap{};
        D3D12_CPU_DESCRIPTOR_HANDLE cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE gpu{};
        UINT stride{};
    };

    struct Upload
    {
        ID3D12Resource *resource{};
        UINT64 offset{};
        UINT64 size{};

        D3D12_GPU_VIRTUAL_ADDRESS address() const
        {
            return resource->GetGPUVirtualAddress() + offset;
        }
    };

    void beginFrame();
    Descriptors allocateDescriptors(D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count);
    Upload upload(std::span<const std::byte> data);

private:
    struct DescriptorPage
    {
        ComPtr<ID3D12DescriptorHeap> heap;
        UINT capacity{};
        UINT used{};
    };

    struct UploadPage
    {
        ComPtr<ID3D12Resource> resource;
        std::byte *mapped{};
        UINT64 capacity{};
        UINT64 used{};
    };

    ID3D12Device &mDevice;
    std::vector<DescriptorPage> mViews;
    std::vector<DescriptorPage> mSamplers;
    std::vector<UploadPage> mUploads;
};

#endif // D3D_ENABLED
