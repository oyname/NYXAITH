#include "DX12Device.hpp"

namespace engine::renderer::dx12
{
DXGI_FORMAT FormatOf(Format fmt)
{
    switch (fmt)
    {
    case Format::R8_UNORM:
        return DXGI_FORMAT_R8_UNORM;
    case Format::R8_SNORM:
        return DXGI_FORMAT_R8_SNORM;
    case Format::R8_UINT:
        return DXGI_FORMAT_R8_UINT;
    case Format::R8_SINT:
        return DXGI_FORMAT_R8_SINT;
    case Format::RG8_UNORM:
        return DXGI_FORMAT_R8G8_UNORM;
    case Format::RGBA8_UNORM:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case Format::RGBA8_SNORM:
        return DXGI_FORMAT_R8G8B8A8_SNORM;
    case Format::RGBA8_UNORM_SRGB:
        return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    case Format::BGRA8_UNORM:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case Format::BGRA8_UNORM_SRGB:
        return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    case Format::R16_FLOAT:
        return DXGI_FORMAT_R16_FLOAT;
    case Format::RG16_FLOAT:
        return DXGI_FORMAT_R16G16_FLOAT;
    case Format::RGBA16_FLOAT:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case Format::R16_UINT:
        return DXGI_FORMAT_R16_UINT;
    case Format::RG16_UINT:
        return DXGI_FORMAT_R16G16_UINT;
    case Format::RGBA16_UINT:
        return DXGI_FORMAT_R16G16B16A16_UINT;
    case Format::R16_SNORM:
        return DXGI_FORMAT_R16_SNORM;
    case Format::RG16_SNORM:
        return DXGI_FORMAT_R16G16_SNORM;
    case Format::RGBA16_SNORM:
        return DXGI_FORMAT_R16G16B16A16_SNORM;
    case Format::R32_FLOAT:
        return DXGI_FORMAT_R32_FLOAT;
    case Format::RG32_FLOAT:
        return DXGI_FORMAT_R32G32_FLOAT;
    case Format::RGB32_FLOAT:
        return DXGI_FORMAT_R32G32B32_FLOAT;
    case Format::RGBA32_FLOAT:
        return DXGI_FORMAT_R32G32B32A32_FLOAT;
    case Format::R32_UINT:
        return DXGI_FORMAT_R32_UINT;
    case Format::RG32_UINT:
        return DXGI_FORMAT_R32G32_UINT;
    case Format::RGB32_UINT:
        return DXGI_FORMAT_R32G32B32_UINT;
    case Format::RGBA32_UINT:
        return DXGI_FORMAT_R32G32B32A32_UINT;
    case Format::R32_SINT:
        return DXGI_FORMAT_R32_SINT;
    case Format::R11G11B10_FLOAT:
        return DXGI_FORMAT_R11G11B10_FLOAT;
    case Format::RGB10A2_UNORM:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case Format::BC1_UNORM:
        return DXGI_FORMAT_BC1_UNORM;
    case Format::BC1_UNORM_SRGB:
        return DXGI_FORMAT_BC1_UNORM_SRGB;
    case Format::BC2_UNORM:
        return DXGI_FORMAT_BC2_UNORM;
    case Format::BC3_UNORM:
        return DXGI_FORMAT_BC3_UNORM;
    case Format::BC3_UNORM_SRGB:
        return DXGI_FORMAT_BC3_UNORM_SRGB;
    case Format::BC4_UNORM:
        return DXGI_FORMAT_BC4_UNORM;
    case Format::BC5_UNORM:
        return DXGI_FORMAT_BC5_UNORM;
    case Format::BC5_SNORM:
        return DXGI_FORMAT_BC5_SNORM;
    case Format::BC7_UNORM:
        return DXGI_FORMAT_BC7_UNORM;
    case Format::BC7_UNORM_SRGB:
        return DXGI_FORMAT_BC7_UNORM_SRGB;
    case Format::D16_UNORM:
        return DXGI_FORMAT_D16_UNORM;
    case Format::D24_UNORM_S8_UINT:
        return DXGI_FORMAT_D24_UNORM_S8_UINT;
    case Format::D32_FLOAT:
        return DXGI_FORMAT_D32_FLOAT;
    case Format::D32_FLOAT_S8X24_UINT:
        return DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
    default:
        return DXGI_FORMAT_UNKNOWN;
    }
}

DXGI_FORMAT SampleFormat(Format fmt)
{
    switch (fmt)
    {
    case Format::D16_UNORM:
        return DXGI_FORMAT_R16_UNORM;
    case Format::D24_UNORM_S8_UINT:
        return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case Format::D32_FLOAT:
        return DXGI_FORMAT_R32_FLOAT;
    case Format::D32_FLOAT_S8X24_UINT:
        return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    default:
        return FormatOf(fmt);
    }
}

static DXGI_FORMAT StorageFormat(Format fmt)
{
    switch (fmt)
    {
    case Format::D16_UNORM:
        return DXGI_FORMAT_R16_TYPELESS;
    case Format::D24_UNORM_S8_UINT:
        return DXGI_FORMAT_R24G8_TYPELESS;
    case Format::D32_FLOAT:
        return DXGI_FORMAT_R32_TYPELESS;
    case Format::D32_FLOAT_S8X24_UINT:
        return DXGI_FORMAT_R32G8X24_TYPELESS;
    default:
        return FormatOf(fmt);
    }
}

bool DX12Device::SupportsFeature(const char* name) const
{
    std::string_view s = name ? name : "";
    if (s == "indexed-images")
        return indexedImages;
    return s == "compute" || s == "wireframe" || s == "mrt";
}

bool DX12Device::SupportsTextureFormat(Format format, ResourceUsage usage) const
{
    if (!native || FormatOf(format) == DXGI_FORMAT_UNKNOWN)
        return false;
    auto supported = [&](DXGI_FORMAT fmt, D3D12_FORMAT_SUPPORT1 flag) {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT data{fmt};
        return SUCCEEDED(native->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &data, sizeof(data))) &&
               (data.Support1 & flag) == flag;
    };
    return supported(FormatOf(format), D3D12_FORMAT_SUPPORT1_TEXTURE2D) &&
           (!HasFlag(usage, ResourceUsage::ShaderResource) ||
            supported(SampleFormat(format), D3D12_FORMAT_SUPPORT1_SHADER_LOAD)) &&
           (!HasFlag(usage, ResourceUsage::RenderTarget) ||
            supported(FormatOf(format), D3D12_FORMAT_SUPPORT1_RENDER_TARGET)) &&
           (!HasFlag(usage, ResourceUsage::DepthStencil) ||
            supported(FormatOf(format), D3D12_FORMAT_SUPPORT1_DEPTH_STENCIL)) &&
           (!HasFlag(usage, ResourceUsage::UnorderedAccess) ||
            supported(FormatOf(format), D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW));
}

State StateOf(ResourceState s)
{
    switch (s)
    {
    case ResourceState::ConstantBuffer:
    case ResourceState::VertexBuffer:
        return D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    case ResourceState::IndexBuffer:
        return D3D12_RESOURCE_STATE_INDEX_BUFFER;
    case ResourceState::DepthWrite:
        return D3D12_RESOURCE_STATE_DEPTH_WRITE;
    case ResourceState::DepthRead:
        return D3D12_RESOURCE_STATE_DEPTH_READ | shaderRead;
    case ResourceState::RenderTarget:
        return D3D12_RESOURCE_STATE_RENDER_TARGET;
    case ResourceState::ShaderRead:
        return shaderRead;
    case ResourceState::UnorderedAccess:
        return D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    case ResourceState::CopyDest:
        return D3D12_RESOURCE_STATE_COPY_DEST;
    case ResourceState::CopySource:
        return D3D12_RESOURCE_STATE_COPY_SOURCE;
    case ResourceState::IndirectArg:
        return D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT;
    default:
        return D3D12_RESOURCE_STATE_COMMON;
    }
}

static ResourceState EngineState(State state)
{
    switch (state)
    {
    case D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER:
        return ResourceState::VertexBuffer;
    case D3D12_RESOURCE_STATE_INDEX_BUFFER:
        return ResourceState::IndexBuffer;
    case D3D12_RESOURCE_STATE_DEPTH_WRITE:
        return ResourceState::DepthWrite;
    case D3D12_RESOURCE_STATE_RENDER_TARGET:
        return ResourceState::RenderTarget;
    case D3D12_RESOURCE_STATE_UNORDERED_ACCESS:
        return ResourceState::UnorderedAccess;
    case D3D12_RESOURCE_STATE_COPY_DEST:
        return ResourceState::CopyDest;
    case D3D12_RESOURCE_STATE_COPY_SOURCE:
        return ResourceState::CopySource;
    case D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT:
        return ResourceState::IndirectArg;
    case D3D12_RESOURCE_STATE_COMMON:
        return ResourceState::Common;
    default:
        if (state & D3D12_RESOURCE_STATE_DEPTH_READ)
            return ResourceState::DepthRead;
        return state & shaderRead ? ResourceState::ShaderRead : ResourceState::Unknown;
    }
}
ResourceStateRecord DX12Device::QueryBufferState(BufferHandle h) const
{
    auto* b = buffers.Get(h);
    if (!b)
        return {};
    auto state = b->readback         ? ResourceState::CopyDest
                 : b->epoch == epoch ? EngineState(b->state)
                                     : ResourceState::Common;
    if (state == ResourceState::VertexBuffer && b->desc.type == BufferType::Constant)
        state = ResourceState::ConstantBuffer;
    return {state, ResourceStateAuthority::BackendResource, serial};
}
ResourceStateRecord DX12Device::QueryTextureState(TextureHandle h) const
{
    auto* t = textures.Get(h);
    if (!t)
        return {};
    bool external = t->desc.lifetime == ResourceLifetimeClass::External;
    return {external && t->state == D3D12_RESOURCE_STATE_PRESENT ? ResourceState::Present : EngineState(t->state),
            external ? ResourceStateAuthority::ExternalSwapchain : ResourceStateAuthority::BackendResource, serial};
}
ResourceStateRecord DX12Device::QueryRenderTargetState(RenderTargetHandle h) const
{
    auto* rt = targets.Get(h);
    return rt ? QueryTextureState(rt->color ? rt->color : rt->depth) : ResourceStateRecord{};
}
ResourceAllocationInfo DX12Device::QueryBufferAllocation(BufferHandle h) const
{
    auto* b = buffers.Get(h);
    if (!b)
        return {};
    return {b->readback ? MemoryHeapKind::Readback : MemoryHeapKind::Default, b->desc.lifetime,
            b->readback ? ResourceState::CopyDest : ResourceState::Common, b->readback, !b->readback};
}
ResourceAllocationInfo DX12Device::QueryTextureAllocation(TextureHandle h) const
{
    auto* t = textures.Get(h);
    if (!t)
        return {};
    return {MemoryHeapKind::Default, t->desc.lifetime,
            t->desc.lifetime == ResourceLifetimeClass::External ? ResourceState::Present : ResourceState::Common, false,
            true};
}

void DX12Device::Barrier(Resource& r, State after)
{
    if (r.readback)
        return;
    // Buffers decay to COMMON at each ExecuteCommandLists boundary.
    if (r.buffer && r.epoch != epoch)
    {
        r.state = D3D12_RESOURCE_STATE_COMMON;
        r.epoch = epoch;
    }
    D3D12_RESOURCE_BARRIER b{};
    if (r.state != after)
    {
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {r.ptr.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, r.state, after};
        r.state = after;
    }
    else if (after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS)
    {
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        b.UAV.pResource = r.ptr.Get();
    }
    else
        return;
    list->ResourceBarrier(1, &b);
    r.uavReady = after == D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
}

void DX12Device::BindView(Resource& resource, State state)
{
    // An explicit transition or UAV barrier already orders the first use.
    // Once bound, another writer must be ordered even on a descriptor cache hit.
    const bool ordered = state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS && resource.uavReady &&
                         resource.state == state && (!resource.buffer || resource.epoch == epoch);
    if (!ordered)
        Barrier(resource, state);
    resource.uavReady = false;
}

ComPtr<ID3D12Resource> DX12Device::Allocate(const D3D12_RESOURCE_DESC& d, D3D12_HEAP_TYPE type, State initial,
                                            const std::string& name, const D3D12_CLEAR_VALUE* clear)
{
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1;
    ComPtr<ID3D12Resource> ptr;
    if (!Check(native->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, initial, clear, IID_PPV_ARGS(&ptr)),
               name.empty() ? "CreateCommittedResource" : name.c_str()))
        return {};
    if (!name.empty())
        ptr->SetName(std::wstring(name.begin(), name.end()).c_str());
    return ptr;
}

ComPtr<ID3D12Resource> DX12Device::RawBuffer(UINT64 bytes, D3D12_HEAP_TYPE type, bool uav)
{
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = bytes;
    d.Height = d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (uav)
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    return Allocate(d, type,
                    type == D3D12_HEAP_TYPE_READBACK ? D3D12_RESOURCE_STATE_COPY_DEST
                    : type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ
                                                     : D3D12_RESOURCE_STATE_COMMON,
                    "");
}

Slice DX12Device::Upload(UINT64 bytes)
{
    auto& pages = Current().uploads;
    auto n = Align(bytes, D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
    for (auto& page : pages)
    {
        if (page.capacity - page.used < n)
            continue;
        auto at = page.used;
        page.used += n;
        return {page.ptr.Get(), page.cpu + at, at};
    }
    Page page;
    page.capacity = std::max<UINT64>(n, 4 << 20);
    page.ptr = RawBuffer(page.capacity, D3D12_HEAP_TYPE_UPLOAD);
    D3D12_RANGE none{};
    if (!page.ptr || !Check(page.ptr->Map(0, &none, reinterpret_cast<void**>(&page.cpu)), "upload map"))
        return {};
    page.used = n;
    pages.push_back(page);
    return {page.ptr.Get(), page.cpu, 0};
}

BufferHandle DX12Device::CreateBuffer(const BufferDesc& d)
{
    if (!d.byteSize)
        return {};
    Buffer b;
    b.desc = d;
    b.buffer = true;
    b.readback = d.access == MemoryAccess::CpuRead;
    const bool constant = d.type == BufferType::Constant &&
                          d.byteSize <= D3D12_REQ_CONSTANT_BUFFER_ELEMENT_COUNT * 16u &&
                          !HasFlag(d.usage, ResourceUsage::UnorderedAccess | ResourceUsage::ShaderResource |
                                            ResourceUsage::VertexBuffer | ResourceUsage::IndexBuffer | ResourceUsage::IndirectArgs);
    const bool stream = d.lifetime == ResourceLifetimeClass::PerFrameTransient &&
                        ((d.type == BufferType::Vertex && d.usage == ResourceUsage::VertexBuffer) ||
                         (d.type == BufferType::Index && d.usage == ResourceUsage::IndexBuffer));
    b.directUpload = d.access == MemoryAccess::CpuWrite && (constant || stream);
    b.ptr = RawBuffer(Align(d.byteSize, 256), b.readback ? D3D12_HEAP_TYPE_READBACK : D3D12_HEAP_TYPE_DEFAULT,
                      !b.readback && HasFlag(d.usage, ResourceUsage::UnorderedAccess));
    if (!b.ptr)
        return {};
    if (!d.debugName.empty())
        b.ptr->SetName(std::wstring(d.debugName.begin(), d.debugName.end()).c_str());
    return buffers.Add(std::move(b));
}

void DX12Device::DestroyBuffer(BufferHandle h)
{
    if (auto* b = buffers.Get(h))
        Current().retired.push_back(b->ptr);
    buffers.Remove(h);
}

void* DX12Device::MapBuffer(BufferHandle h)
{
    auto* b = buffers.Get(h);
    if (!b)
        return nullptr;
    if (b->readback)
    {
        // Older frame counters are usually ready. Leave unrelated work on the
        // open command list and only wait for the copy producing this buffer.
        const UINT64 target = b->readbackFence;
        if (target > serial)
            Flush();
        if (lost)
            return nullptr;
        UINT64 done = fence->GetCompletedValue();
        if (done < target)
        {
            if (!Check(fence->SetEventOnCompletion(target, nullptr), "readback fence"))
                return nullptr;
            done = fence->GetCompletedValue();
        }
        if (done == UINT64_MAX)
        {
            lost = true;
            return nullptr;
        }
        void* data = nullptr;
        return Check(b->ptr->Map(0, nullptr, &data), "readback") ? data : nullptr;
    }
    b->mapped.resize(b->desc.byteSize);
    return b->mapped.data();
}
void DX12Device::UnmapBuffer(BufferHandle h)
{
    auto* b = buffers.Get(h);
    if (!b)
        return;
    if (b->readback)
    {
        D3D12_RANGE none{};
        b->ptr->Unmap(0, &none);
    }
    else if (!b->mapped.empty())
        UploadBufferData(h, b->mapped.data(), b->mapped.size(), 0);
}

bool DX12Device::UploadBufferData(BufferHandle h, const void* data, size_t n, size_t at)
{
    auto* b = buffers.Get(h);
    if (!b || !data || !n || b->readback || at > b->desc.byteSize || n > b->desc.byteSize - at)
        return false;
    if (b->directUpload)
    {
        b->mapped.resize(b->desc.byteSize);
        if (b->mapped.data() + at != data)
            memmove(b->mapped.data() + at, data, n);
        b->uploadEpoch = 0;
        return true;
    }
    auto src = Upload(n);
    if (!src.data)
        return false;
    memcpy(src.data, data, n);
    Barrier(*b, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(b->ptr.Get(), at, src.resource, src.offset, n);
    return true;
}
D3D12_GPU_VIRTUAL_ADDRESS DX12Device::BindUpload(Buffer& b, State state)
{
    if (!b.directUpload || b.mapped.empty())
    {
        Barrier(b, state);
        return b.ptr->GetGPUVirtualAddress();
    }
    // A flush changes epoch before any page can be recycled. Never modify a
    // slice already referenced by a draw or dispatch, even within this list.
    if (b.uploadEpoch != epoch)
    {
        auto slice = Upload(b.mapped.size());
        if (!slice.data)
            return 0;
        memcpy(slice.data, b.mapped.data(), b.mapped.size());
        if (b.desc.type == BufferType::Constant)
            memset(slice.data + b.mapped.size(), 0, Align(b.mapped.size(), 256) - b.mapped.size());
        b.uploadAddress = slice.resource->GetGPUVirtualAddress() + slice.offset;
        b.uploadEpoch = epoch;
    }
    return b.uploadAddress;
}
bool DX12Device::MaterializeUpload(Buffer& b)
{
    if (!b.directUpload)
        return true;
    // Explicit GPU copies require the default resource, including untouched
    // bytes of a partial destination. It remains authoritative thereafter.
    if (!b.mapped.empty())
    {
        auto slice = Upload(b.mapped.size());
        if (!slice.data)
            return false;
        memcpy(slice.data, b.mapped.data(), b.mapped.size());
        Barrier(b, D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyBufferRegion(b.ptr.Get(), 0, slice.resource, slice.offset, b.mapped.size());
    }
    b.directUpload = false;
    return true;
}
TextureHandle DX12Device::Wrap(ComPtr<ID3D12Resource> ptr, const TextureDesc& d)
{
    Texture t;
    t.ptr = std::move(ptr);
    t.desc = d;
    auto& srv = t.srv;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Format = SampleFormat(d.format);
    auto& uav = t.uav;
    uav.Format = srv.Format;
    UINT layers = t.ptr->GetDesc().DepthOrArraySize;
    if (d.dimension == TextureDimension::Tex3D)
    {
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE3D;
        srv.Texture3D.MipLevels = d.mipLevels;
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
        uav.Texture3D.WSize = d.depth;
    }
    else if (d.dimension == TextureDimension::Tex1D)
    {
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE1D;
        srv.Texture1D.MipLevels = d.mipLevels;
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1D;
    }
    else if (layers > 1 || d.dimension == TextureDimension::Tex2DArray)
    {
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
        uav.Texture2DArray.ArraySize = layers;
        if (d.dimension == TextureDimension::Cubemap)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            srv.TextureCube.MipLevels = d.mipLevels;
        }
        else if (d.dimension == TextureDimension::CubemapArray)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            srv.TextureCubeArray.MipLevels = d.mipLevels;
            srv.TextureCubeArray.NumCubes = layers / 6;
        }
        else if (d.sampleCount > 1)
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DMSARRAY;
            srv.Texture2DMSArray.ArraySize = layers;
        }
        else
        {
            srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            srv.Texture2DArray.MipLevels = d.mipLevels;
            srv.Texture2DArray.ArraySize = layers;
        }
    }
    else
    {
        srv.ViewDimension = d.sampleCount > 1 ? D3D12_SRV_DIMENSION_TEXTURE2DMS : D3D12_SRV_DIMENSION_TEXTURE2D;
        if (d.sampleCount == 1)
            srv.Texture2D.MipLevels = d.mipLevels;
        uav.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
    }
    return textures.Add(std::move(t));
}

TextureHandle DX12Device::CreateTexture(const TextureDesc& d)
{
    return CreateImage(d, {});
}

TextureHandle DX12Device::CreateImage(const TextureDesc& d, const ClearValue& value)
{
    D3D12_RESOURCE_DESC rd{};
    rd.Dimension = d.dimension == TextureDimension::Tex3D   ? D3D12_RESOURCE_DIMENSION_TEXTURE3D
                   : d.dimension == TextureDimension::Tex1D ? D3D12_RESOURCE_DIMENSION_TEXTURE1D
                                                            : D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    rd.Width = d.width;
    rd.Height = d.height;
    rd.MipLevels = UINT16(d.mipLevels);
    rd.DepthOrArraySize = UINT16(d.dimension == TextureDimension::Tex3D          ? d.depth
                                 : d.dimension == TextureDimension::Cubemap      ? 6
                                 : d.dimension == TextureDimension::CubemapArray ? 6 * std::max(1u, d.arraySize)
                                                                                 : std::max(1u, d.arraySize));
    rd.Format = StorageFormat(d.format);
    rd.SampleDesc.Count = d.sampleCount;
    if (HasFlag(d.usage, ResourceUsage::DepthStencil))
        rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    if (HasFlag(d.usage, ResourceUsage::RenderTarget))
        rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (HasFlag(d.usage, ResourceUsage::UnorderedAccess))
        rd.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = FormatOf(d.format);
    if (HasFlag(d.usage, ResourceUsage::DepthStencil))
        clear.DepthStencil = {kSceneDepthReversed ? 1.f - value.depth : value.depth, value.stencil};
    else
        std::copy_n(value.color, 4, clear.Color);
    const bool attachment = HasFlag(d.usage, ResourceUsage::DepthStencil) || HasFlag(d.usage, ResourceUsage::RenderTarget);
    auto ptr = Allocate(rd, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, d.debugName, attachment ? &clear : nullptr);
    if (!ptr)
        return {};
    return Wrap(std::move(ptr), d);
}

void DX12Device::DestroyTexture(TextureHandle h)
{
    if (auto* t = textures.Get(h))
        Current().retired.push_back(t->ptr);
    textures.Remove(h);
}
Format DX12Device::GetTextureFormat(TextureHandle h) const
{
    auto* t = textures.Get(h);
    return t ? t->desc.format : Format::Unknown;
}
void* DX12Device::GetNativeTextureHandle(TextureHandle h) const noexcept
{
    // The editor resolves the token through KROM at draw time, after frame rotation.
    return textures.Get(h) ? reinterpret_cast<void*>(uintptr_t(h.value)) : nullptr;
}
RenderTargetHandle DX12Device::CreateRenderTarget(const RenderTargetDesc& d)
{
    TextureDesc td;
    td.width = d.width;
    td.height = d.height;
    td.sampleCount = d.sampleCount;
    Target rt;
    if (d.hasColor)
    {
        td.debugName = d.debugName + " color";
        td.format = d.colorFormat;
        td.usage = ResourceUsage::RenderTarget | ResourceUsage::ShaderResource;
        rt.color = CreateImage(td, d.colorClear);
        if (!rt.color)
            return {};
    }
    if (d.hasDepth)
    {
        td.debugName = d.debugName + " depth";
        td.format = d.depthFormat;
        td.usage = ResourceUsage::DepthStencil | ResourceUsage::ShaderResource;
        rt.depth = CreateImage(td, d.depthClear);
        if (!rt.depth)
        {
            DestroyTexture(rt.color);
            return {};
        }
    }
    return targets.Add(rt);
}
void DX12Device::DestroyRenderTarget(RenderTargetHandle h)
{
    if (auto* rt = targets.Get(h))
    {
        DestroyTexture(rt->color);
        DestroyTexture(rt->depth);
        targets.Remove(h);
    }
}
TextureHandle DX12Device::GetRenderTargetColorTexture(RenderTargetHandle h) const
{
    auto* rt = targets.Get(h);
    return rt ? rt->color : TextureHandle{};
}
TextureHandle DX12Device::GetRenderTargetDepthTexture(RenderTargetHandle h) const
{
    auto* rt = targets.Get(h);
    return rt ? rt->depth : TextureHandle{};
}

void DX12Device::UploadTextureData(TextureHandle h, const void* bytes, size_t size, UINT mip, UINT slice)
{
    auto* t = textures.Get(h);
    if (!t || !bytes)
        return;
    auto rd = t->ptr->GetDesc();
    if (mip >= rd.MipLevels || slice >= rd.DepthOrArraySize || rd.SampleDesc.Count > 1)
        return;
    UINT sub = mip + slice * rd.MipLevels, rows = 0;
    UINT64 pitch = 0, total = 0;
    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    auto& fp = src.PlacedFootprint;
    native->GetCopyableFootprints(&rd, sub, 1, 0, &fp, &rows, &pitch, &total);
    if (size < pitch * rows * fp.Footprint.Depth)
    {
        Debug::LogError("DX12 short upload %s", t->desc.debugName.c_str());
        return;
    }
    auto upload = Upload(total);
    if (!upload.data)
        return;
    src.pResource = upload.resource;
    fp.Offset = upload.offset;
    for (UINT i = 0; i < rows * fp.Footprint.Depth; ++i)
        memcpy(upload.data + size_t(i) * fp.Footprint.RowPitch, static_cast<const BYTE*>(bytes) + i * pitch, pitch);
    dst.pResource = t->ptr.Get();
    dst.SubresourceIndex = sub;
    Barrier(*t, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
}

bool DX12Device::ReadTexturePixels(TextureHandle h, std::vector<uint8_t>& out, UINT& w, UINT& height)
{
    auto* t = textures.Get(h);
    if (!t || t->desc.sampleCount != 1)
        return false;
    auto fmt = t->desc.format;
    bool bgra = fmt == Format::BGRA8_UNORM || fmt == Format::BGRA8_UNORM_SRGB;
    if (!bgra && fmt != Format::RGBA8_UNORM && fmt != Format::RGBA8_UNORM_SRGB)
        return false;
    auto rd = t->ptr->GetDesc();
    D3D12_TEXTURE_COPY_LOCATION src{}, dst{};
    dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    UINT64 size = 0;
    native->GetCopyableFootprints(&rd, 0, 1, 0, &dst.PlacedFootprint, nullptr, nullptr, &size);
    auto result = RawBuffer(size, D3D12_HEAP_TYPE_READBACK);
    if (!result)
        return false;
    dst.pResource = result.Get();
    src.pResource = t->ptr.Get();
    auto before = t->state;
    Barrier(*t, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    Barrier(*t, before);
    WaitIdle();
    BYTE* p = nullptr;
    if (lost || FAILED(result->Map(0, nullptr, reinterpret_cast<void**>(&p))))
        return false;
    w = t->desc.width;
    height = t->desc.height;
    out.resize(size_t(w) * height * 4);
    for (UINT i = 0; i < height; ++i)
        memcpy(out.data() + i * w * 4, p + i * dst.PlacedFootprint.Footprint.RowPitch, w * 4);
    if (bgra)
        for (size_t i = 0; i < out.size(); i += 4)
            std::swap(out[i], out[i + 2]);
    D3D12_RANGE none{};
    result->Unmap(0, &none);
    return true;
}

UINT DX12Device::CreateSampler(const SamplerDesc& d)
{
    D3D12_SAMPLER_DESC s{};
    auto mode = [](WrapMode m) {
        return m == WrapMode::Repeat   ? D3D12_TEXTURE_ADDRESS_MODE_WRAP
               : m == WrapMode::Mirror ? D3D12_TEXTURE_ADDRESS_MODE_MIRROR
               : m == WrapMode::Border ? D3D12_TEXTURE_ADDRESS_MODE_BORDER
                                       : D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    };
    s.AddressU = mode(d.addressU);
    s.AddressV = mode(d.addressV);
    s.AddressW = mode(d.addressW);
    s.MaxAnisotropy = std::clamp(d.maxAniso, 1u, 16u);
    s.ComparisonFunc = D3D12_COMPARISON_FUNC(UINT(d.compareFunc) + 1);
    auto reduction = d.compareFunc == CompareFunc::Never ? D3D12_FILTER_REDUCTION_TYPE_STANDARD
                                                         : D3D12_FILTER_REDUCTION_TYPE_COMPARISON;
    // KROM requests anisotropic filtering through maxAniso even for LinearWrap.
    s.Filter = s.MaxAnisotropy > 1 || d.minFilter == FilterMode::Anisotropic || d.magFilter == FilterMode::Anisotropic
                   ? D3D12_ENCODE_ANISOTROPIC_FILTER(reduction)
                   : D3D12_ENCODE_BASIC_FILTER(UINT(d.minFilter), UINT(d.magFilter), UINT(d.mipFilter), reduction);
    s.MinLOD = d.minLod;
    s.MaxLOD = d.maxLod;
    s.MipLODBias = d.mipLodBias;
    memcpy(s.BorderColor, d.borderColor, sizeof(s.BorderColor));
    for (UINT i = 0; i < samplerCache.size(); ++i)
        if (!memcmp(&s, &samplerCache[i], sizeof(s)))
            return i;
    UINT samplerId = UINT(samplerCache.size());
    if (samplerId >= 2048)
    {
        Debug::LogError("D3D12 sampler heap exhausted");
        return 0;
    }
    native->CreateSampler(&s, samplers.Cpu(samplerId));
    samplerCache.push_back(s);
    return samplerId;
}
} // namespace engine::renderer::dx12