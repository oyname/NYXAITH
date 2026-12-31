#pragma once
#include "renderer/IDevice.hpp"
#include "renderer/GpuMemorySource.hpp"
#include "core/Debug.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <algorithm>
#include <deque>
#include <map>
#include <mutex>

namespace engine::renderer::dx12
{
using Microsoft::WRL::ComPtr;
using State = D3D12_RESOURCE_STATES;
constexpr State shaderRead = D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
constexpr UINT indexedTextureCount = 16384; // in each frame's shader-visible heap partition
constexpr UINT frameCount = 3, maxQueries = 4096, viewCount = 300000;
inline UINT64 Align(UINT64 n, UINT alignment)
{
    return (n + alignment - 1) & ~UINT64(alignment - 1);
}
bool Check(HRESULT hr, const char* operation);
DXGI_FORMAT FormatOf(Format);
DXGI_FORMAT SampleFormat(Format);
State StateOf(ResourceState);

// Keep handles generation-checked even when slots are recycled before GPU retirement.
template <class H, class T> struct Store
{
    struct Slot
    {
        T data{};
        UINT generation = 0;
        bool live = false;
    };
    std::deque<Slot> slots;
    std::vector<UINT> free;
    H Add(T data)
    {
        UINT i = UINT(slots.size());
        if (free.empty())
            slots.emplace_back();
        else
        {
            i = free.back();
            free.pop_back();
        }
        auto& s = slots[i];
        s.generation = s.generation % H::GEN_MASK + 1;
        s.data = std::move(data);
        s.live = true;
        return H::Make(i + 1, s.generation);
    }
    T* Get(H h)
    {
        if (!h.Index() || h.Index() > slots.size())
            return nullptr;
        auto& s = slots[h.Index() - 1];
        return s.live && s.generation == h.Generation() ? &s.data : nullptr;
    }
    const T* Get(H h) const { return const_cast<Store*>(this)->Get(h); }
    void Remove(H h)
    {
        if (auto* p = Get(h))
        {
            *p = T{};
            slots[h.Index() - 1].live = false;
            free.push_back(h.Index() - 1);
        }
    }
};

struct Heap
{
    ComPtr<ID3D12DescriptorHeap> ptr;
    UINT stride = 0;
    bool Init(ID3D12Device*, D3D12_DESCRIPTOR_HEAP_TYPE, UINT, bool);
    D3D12_CPU_DESCRIPTOR_HANDLE Cpu(UINT i) const
    {
        return {ptr->GetCPUDescriptorHandleForHeapStart().ptr + SIZE_T(i) * stride};
    }
    D3D12_GPU_DESCRIPTOR_HANDLE Gpu(UINT i) const
    {
        return {ptr->GetGPUDescriptorHandleForHeapStart().ptr + UINT64(i) * stride};
    }
};
struct Resource
{
    ComPtr<ID3D12Resource> ptr;
    State state = D3D12_RESOURCE_STATE_COMMON;
    UINT64 epoch = 0;
    bool buffer = false, readback = false, uavReady = false;
};
struct Buffer : Resource
{
    // Queue fence for the latest copy into this readback buffer. Zero means unwritten.
    UINT64 readbackFence = 0;
    // CPU-authored constants and transient geometry are snapshotted in the frame upload pages.
    bool directUpload = false;
    UINT64 uploadEpoch = 0;
    D3D12_GPU_VIRTUAL_ADDRESS uploadAddress = 0;
    BufferDesc desc;
    std::vector<BYTE> mapped;
};
struct Texture : Resource
{
    TextureDesc desc;
    UINT64 indexedEpoch = 0;
    UINT indexedSlot = 0;
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    D3D12_UNORDERED_ACCESS_VIEW_DESC uav{};
};
struct Target
{
    TextureHandle color{}, depth{};
};
struct Binding
{
    D3D12_DESCRIPTOR_RANGE_TYPE type;
    UINT slot;
    D3D_SRV_DIMENSION dimension;
    D3D_SHADER_INPUT_TYPE input;
};
struct Shader
{
    std::vector<BYTE> code;
    std::vector<Binding> bindings;
    ShaderStageMask stage{};
    bool indexedImages = false;
};
// Keys refer to immutable descriptors in the active frame's heap. A renamed
// upload must change its key even when the engine buffer handle is unchanged.
struct DescriptorKey
{
    ID3D12Resource* resource = nullptr;
    D3D12_GPU_VIRTUAL_ADDRESS address = 0;
    UINT size = 0;
    bool operator==(const DescriptorKey&) const = default;
};
struct Table
{
    UINT stage;
    std::vector<Binding> bindings;
    std::vector<DescriptorKey> keys;
    UINT64 epoch = 0;
    D3D12_GPU_DESCRIPTOR_HANDLE handle{};
};
struct Pipeline
{
    PipelineDesc desc;
    std::array<std::shared_ptr<Shader>, 6> shaders;
    std::vector<Table> tables;
    ComPtr<ID3D12RootSignature> root;
    using Layout = std::array<UINT, 7>; // four RTVs, DSV, samples, read-only depth
    std::map<Layout, ComPtr<ID3D12PipelineState>> states;
    bool Init(ID3D12Device*);
    ID3D12PipelineState* Resolve(ID3D12Device*, const Layout&);
};
struct Page
{
    ComPtr<ID3D12Resource> ptr;
    BYTE* cpu = nullptr;
    UINT64 capacity = 0, used = 0;
};
struct Frame
{
    ComPtr<ID3D12CommandAllocator> allocator;
    std::vector<ComPtr<IUnknown>> retired;
    std::vector<Page> uploads;
    ComPtr<ID3D12QueryHeap> queries;
    ComPtr<ID3D12Resource> results;
    UINT64 done = 0, id = 0;
    UINT views = 0, stamps = 0, indexedUsed = 0;
};
struct Slice
{
    ID3D12Resource* resource;
    BYTE* data;
    UINT64 offset;
};

class DX12Device final : public IDevice, public diagnostics::MemorySource
{
  public:
    diagnostics::LocalMemory QueryLocalMemory() const override;
    ~DX12Device() override { Shutdown(); }
    bool Initialize(const DeviceDesc& desc) override;
    void Shutdown() override;
    void WaitIdle() override;

    std::unique_ptr<ISwapchain> CreateSwapchain(const SwapchainDesc& desc) override;

    BufferHandle CreateBuffer(const BufferDesc& desc) override;
    void DestroyBuffer(BufferHandle h) override;
    void* MapBuffer(BufferHandle h) override;
    void UnmapBuffer(BufferHandle h) override;

    TextureHandle CreateTexture(const TextureDesc& desc) override;
    void DestroyTexture(TextureHandle h) override;

    RenderTargetHandle CreateRenderTarget(const RenderTargetDesc& desc) override;
    void DestroyRenderTarget(RenderTargetHandle h) override;
    TextureHandle GetRenderTargetColorTexture(RenderTargetHandle h) const override;
    TextureHandle GetRenderTargetDepthTexture(RenderTargetHandle h) const override;
    [[nodiscard]] void* GetNativeTextureHandle(TextureHandle h) const noexcept override;

    ShaderHandle CreateShaderFromSource(const std::string& src, ShaderStageMask stage, const std::string& entry,
                                        const std::string& dbg) override;
    ShaderHandle CreateShaderFromBytecode(const void* data, size_t sz, ShaderStageMask stage,
                                          const std::string& dbg) override;
    void DestroyShader(ShaderHandle h) override;

    PipelineHandle CreatePipeline(const PipelineDesc& desc) override;
    void DestroyPipeline(PipelineHandle h) override;

    uint32_t CreateSampler(const SamplerDesc& desc) override;

    std::unique_ptr<ICommandList> CreateCommandList(QueueType queue) override;
    std::unique_ptr<IFence> CreateFence(uint64_t initialValue) override;

    bool UploadBufferData(BufferHandle h, const void* data, size_t sz, size_t off) override;
    bool ReadTexturePixels(TextureHandle h, std::vector<uint8_t>& outRgba, uint32_t& outWidth,
                           uint32_t& outHeight) override;
    void UploadTextureData(TextureHandle h, const void* data, size_t sz, uint32_t mip, uint32_t slice) override;

    void BeginFrame() override;
    void EndFrame() override;

    bool IsDeviceLost() const noexcept override { return lost; }
    Format GetTextureFormat(TextureHandle h) const override;
    ResourceStateRecord QueryBufferState(BufferHandle) const override;
    ResourceStateRecord QueryTextureState(TextureHandle) const override;
    ResourceStateRecord QueryRenderTargetState(RenderTargetHandle) const override;
    ResourceAllocationInfo QueryBufferAllocation(BufferHandle) const override;
    ResourceAllocationInfo QueryTextureAllocation(TextureHandle) const override;
    const char* GetBackendName() const override { return "DirectX12"; }
    assets::ShaderTargetProfile GetShaderTargetProfile() const override
    {
        return assets::ShaderTargetProfile::DirectX12_SM6;
    }
    AdapterInfo GetAdapterInfo() const noexcept override { return adapterInfo; }
    bool SupportsFeature(const char*) const override;
    bool SupportsTextureFormat(Format, ResourceUsage) const override;
    bool SupportsDrawIndirect() const noexcept override { return true; }
    bool SupportsDispatchIndirect() const noexcept override { return true; }
    uint32_t GetDrawCallCount() const override { return draws; }
    uint32_t GetGpuTimestampCapacity() const noexcept override { return maxQueries - 2; }
    void SetGpuTimestampsEnabled(bool on) override { timestamps = on; }
    uint64_t GetGpuTimestampFrameId() const noexcept override { return frameId; }
    BackendFrameDiagnostics GetBackendFrameDiagnostics() const noexcept override { return stats; }
    void TakeCompletedGpuTimestamps(std::vector<GpuTimestampFrame>& out) override
    {
        out = std::move(completed);
        completed.clear();
    }

    Frame& Current() { return frames[index]; }
    void Flush();
    void CheckMessages();
    void Barrier(Resource&, State);
    void BindView(Resource&, State);
    bool indexedImages = false;
    bool cacheTables = true;
    struct RootBindings
    {
        ID3D12RootSignature* signature = nullptr;
        std::array<UINT64, 64> tables{};
        UINT imageIndex = UINT_MAX;
    };
    struct CommandState
    {
        ID3D12PipelineState* pipeline = nullptr;
        RootBindings roots[2]{};
    } bound;
    Slice Upload(UINT64 bytes);
    D3D12_GPU_VIRTUAL_ADDRESS BindUpload(Buffer&, State);
    bool MaterializeUpload(Buffer&);
    UINT Timestamp();
    ComPtr<ID3D12Resource> Allocate(const D3D12_RESOURCE_DESC&, D3D12_HEAP_TYPE, State, const std::string&,
                                   const D3D12_CLEAR_VALUE* clear = nullptr);
    TextureHandle CreateImage(const TextureDesc&, const ClearValue&);
    ComPtr<ID3D12Resource> RawBuffer(UINT64, D3D12_HEAP_TYPE, bool uav = false);
    TextureHandle Wrap(ComPtr<ID3D12Resource>, const TextureDesc&);
    Store<BufferHandle, Buffer> buffers;
    Store<TextureHandle, Texture> textures;
    Store<RenderTargetHandle, Target> targets;
    Store<ShaderHandle, std::shared_ptr<Shader>> shaders;
    Store<PipelineHandle, Pipeline> pipelines;
    std::mutex shaderLock;
    AdapterInfo adapterInfo;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device> native;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12GraphicsCommandList> list;
    Heap views, samplers, rtv, dsv;
    std::vector<D3D12_SAMPLER_DESC> samplerCache;
    std::map<std::pair<UINT, UINT>, ComPtr<ID3D12CommandSignature>> indirect;
    Frame frames[frameCount];
    BackendFrameDiagnostics stats{};
    std::vector<GpuTimestampFrame> completed;
    UINT64 serial = 0, frameId = 0, frequency = 0, epoch = 1;
    UINT index = 0, draws = 0, errors = 0;
    bool initialized = false, lost = false, timestamps = false, validation = false;
};
} // namespace engine::renderer::dx12