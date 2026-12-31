#include "DX12Device.hpp"
#include <d3d12sdklayers.h>

namespace engine::renderer::dx12
{
diagnostics::LocalMemory DX12Device::QueryLocalMemory() const
{
    diagnostics::LocalMemory info{adapterInfo.dedicatedVRAM};
    ComPtr<IDXGIAdapter3> adapter;
    DXGI_QUERY_VIDEO_MEMORY_INFO local{};
    if (factory && native && SUCCEEDED(factory->EnumAdapterByLuid(native->GetAdapterLuid(), IID_PPV_ARGS(&adapter))) &&
        SUCCEEDED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &local))) {
        info.usage = local.CurrentUsage;
        info.budget = local.Budget;
    }
    return info;
}

bool Check(HRESULT hr, const char* operation)
{
    if (SUCCEEDED(hr))
        return true;
    std::fprintf(stderr, "DX12 %s failed (0x%08X)\n", operation, static_cast<unsigned>(hr));
    Debug::LogError("DX12 %s failed (0x%08X)", operation, static_cast<unsigned>(hr));
    return false;
}

static std::vector<AdapterInfo> Enumerate()
{
    std::vector<AdapterInfo> result;
    ComPtr<IDXGIFactory4> factory;
    if (!Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory"))
        return result;
    for (UINT i = 0;; ++i)
    {
        ComPtr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, &adapter)))
            break;
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE))
            continue;
        if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), nullptr)))
            continue;
        AdapterInfo info{};
        char name[512]{};
        WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, name, sizeof(name), nullptr, nullptr);
        info.index = i;
        info.name = name;
        info.dedicatedVRAM = desc.DedicatedVideoMemory;
        info.isDiscrete = info.dedicatedVRAM > 0;
        info.featureLevel = 110;
        result.push_back(std::move(info));
    }
    return result;
}

bool Heap::Init(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count, bool visible)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc{
        type, count, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    stride = device->GetDescriptorHandleIncrementSize(type);
    return Check(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&ptr)), "descriptor heap");
}

bool DX12Device::Initialize(const DeviceDesc& desc)
{
    const char* validate = std::getenv("KROM_DX12_VALIDATION");
    validation = desc.enableDebugLayer || (validate && validate[0] == '1');
    if (initialized)
        return false;
    if (validation)
    {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
            debug->EnableDebugLayer();
        else
        {
            validation = false;
            Debug::LogWarning("DX12 debug layer unavailable");
        }
    }
    const auto adapters = Enumerate();
    auto it =
        std::find_if(adapters.begin(), adapters.end(), [&desc](const auto& a) { return a.index == desc.adapterIndex; });
    if (it == adapters.end())
    {
        Debug::LogError("DX12 hardware adapter %u unavailable", desc.adapterIndex);
        return false;
    }
    adapterInfo = *it;
    cacheTables = !std::getenv("KROM_DX12_NO_TABLE_CACHE");
    ComPtr<IDXGIAdapter1> adapter;
    if (!Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory") ||
        !Check(factory->EnumAdapters1(it->index, &adapter), "adapter") ||
        !Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&native)), "D3D12CreateDevice"))
        return false;
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    indexedImages = !std::getenv("KROM_DX12_NO_BINDLESS") &&
                    SUCCEEDED(native->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options))) &&
                    options.ResourceBindingTier >= D3D12_RESOURCE_BINDING_TIER_2;
    D3D12_COMMAND_QUEUE_DESC q{};
    q.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    if (!Check(native->CreateCommandQueue(&q, IID_PPV_ARGS(&queue)), "queue") ||
        !Check(native->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence"))
        return false;

    D3D12_FEATURE_DATA_SHADER_MODEL sm{D3D_SHADER_MODEL_6_0};
    if (!Check(native->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &sm, sizeof(sm)), "shader model") ||
        sm.HighestShaderModel < D3D_SHADER_MODEL_6_0)
        return false;
    auto* dev = native.Get();
    const UINT capacity = frameCount * (viewCount + (indexedImages ? indexedTextureCount : 0));
    if (!views.Init(dev, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity, true) ||
        !samplers.Init(dev, D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 2048, true) ||
        !rtv.Init(dev, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 4, false) ||
        !dsv.Init(dev, D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false))
        return false;
    queue->GetTimestampFrequency(&frequency);
    for (auto& f : frames)
    {
        D3D12_QUERY_HEAP_DESC hd{D3D12_QUERY_HEAP_TYPE_TIMESTAMP, maxQueries, 0};
        if (!Check(native->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.allocator)),
                   "allocator") ||
            !Check(native->CreateQueryHeap(&hd, IID_PPV_ARGS(&f.queries)), "timestamp heap"))
            return false;
        f.results = RawBuffer(maxQueries * sizeof(UINT64), D3D12_HEAP_TYPE_READBACK);
        if (!f.results)
            return false;
    }
    initialized = Check(native->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Current().allocator.Get(), nullptr,
                                                  IID_PPV_ARGS(&list)),
                        "command list");
    Debug::Log("DX12 native, SM6 / DXIL, adapter %s, validation %d", adapterInfo.name.c_str(), validation);
    return initialized;
}

void DX12Device::CheckMessages()
{
    if (!validation)
        return;
    ComPtr<ID3D12InfoQueue> info;
    if (FAILED(native.As(&info)))
        return;
    for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i)
    {
        SIZE_T bytes = 0;
        info->GetMessage(i, nullptr, &bytes);
        std::vector<BYTE> storage(bytes);
        auto* msg = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
        if (FAILED(info->GetMessage(i, msg, &bytes)))
            continue;
        if (msg->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
        {
            ++errors;
            if (errors <= 10)
                std::fprintf(stderr, "D3D12 error [%d] %s\n", msg->ID, msg->pDescription);
            if (errors <= 20)
                Debug::LogError("D3D12 [%d] %s", msg->ID, msg->pDescription);
        }
        else if (msg->Severity == D3D12_MESSAGE_SEVERITY_WARNING)
        {
            static UINT warnings = 0;
            if (warnings < 4)
                std::fprintf(stderr, "D3D12 warning [%d] %s\n", msg->ID, msg->pDescription);
            if (warnings++ < 25)
                Debug::LogWarning("D3D12 [%d] %s", msg->ID, msg->pDescription);
        }
    }
    info->ClearStoredMessages();
}

void DX12Device::Flush()
{
    if (!initialized || lost)
        return;
    if (!Check(list->Close(), "Close"))
    {
        lost = true;
        CheckMessages();
        return;
    }
    ID3D12CommandList* cmds[] = {list.Get()};
    queue->ExecuteCommandLists(1, cmds);
    ++epoch;
    bound = {};
    lost = !Check(queue->Signal(fence.Get(), ++serial), "queue signal") ||
           !Check(list->Reset(Current().allocator.Get(), nullptr), "reset list") ||
           !Check(native->GetDeviceRemovedReason(), "device status");
    CheckMessages();
}

void DX12Device::WaitIdle()
{
    if (!initialized)
        return;
    Flush();
    if (!lost && !Check(fence->SetEventOnCompletion(serial, nullptr), "wait idle"))
        lost = true;
    for (auto& f : frames)
        f.retired.clear();
    CheckMessages();
}

void DX12Device::Shutdown()
{
    if (!initialized)
        return;
    WaitIdle();
    initialized = false;
    bound = {};
    list.Reset();
    for (auto& f : frames)
        f = {};
    pipelines = {};
    shaders = {};
    targets = {};
    textures = {};
    buffers = {};
    views = {};
    rtv = {};
    dsv = {};
    samplers = {};
    indirect.clear();
    samplerCache.clear();
    completed.clear();
    queue.Reset();
    fence.Reset();
    native.Reset();
    factory.Reset();
}

UINT DX12Device::Timestamp()
{
    auto& f = Current();
    if (!frequency || f.stamps == maxQueries)
        return kInvalidGpuTimestamp;
    list->EndQuery(f.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, f.stamps);
    return f.stamps++;
}
void DX12Device::BeginFrame()
{
    draws = 0;
    stats.descriptorSetUpdates = stats.descriptorSetBinds = 0;
    Current().id = ++frameId;
    Timestamp();
}
void DX12Device::EndFrame()
{
    auto& f = Current();
    Timestamp();
    if (f.stamps)
        list->ResolveQueryData(f.queries.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, f.stamps, f.results.Get(), 0);
    Flush();
    f.done = serial;
    index = (index + 1) % frameCount;
    auto& next = Current();
    if (lost)
        return;
    if (next.done > fence->GetCompletedValue() && !Check(fence->SetEventOnCompletion(next.done, nullptr), "frame wait"))
    {
        lost = true;
        return;
    }
    if (next.stamps > 1)
    {
        UINT64* ticks = nullptr;
        D3D12_RANGE read{0, next.stamps * sizeof(UINT64)};
        if (SUCCEEDED(next.results->Map(0, &read, reinterpret_cast<void**>(&ticks))))
        {
            GpuTimestampFrame times;
            times.frameId = next.id;
            for (UINT i = 0; i < next.stamps; ++i)
                times.timestampsMs.push_back(double(ticks[i] - ticks[0]) * 1000.0 / double(frequency));
            times.valid.resize(next.stamps, true);
            stats.gpuFrameMs = float(times.timestampsMs.back());
            if (next.stamps > 2 && completed.size() < 64)
                completed.push_back(std::move(times));
            D3D12_RANGE none{};
            next.results->Unmap(0, &none);
        }
    }
    next.retired.clear();
    next.stamps = next.views = next.indexedUsed = 0;
    // Do not retain oversized staging allocations after loading a scene.
    std::erase_if(next.uploads, [](const Page& page) { return page.capacity > (4u << 20); });
    if (next.uploads.size() > 8)
        next.uploads.resize(8);
    for (auto& page : next.uploads)
        page.used = 0;
    if (!Check(list->Close(), "close before rotation") || !Check(next.allocator->Reset(), "reset allocator") ||
        !Check(list->Reset(next.allocator.Get(), nullptr), "frame list"))
        lost = true;
}

class Fence final : public IFence
{
    DX12Device& device;
    ComPtr<ID3D12Fence> ptr;

  public:
    Fence(DX12Device& d, ID3D12Fence* f) : device(d), ptr(f) {}
    void Signal(uint64_t value) override
    {
        device.Flush();
        Check(device.queue->Signal(ptr.Get(), value), "fence signal");
    }
    void Wait(uint64_t value, uint64_t timeout) override
    {
        if (GetValue() >= value)
            return;
        if (timeout == UINT64_MAX)
        {
            Check(ptr->SetEventOnCompletion(value, nullptr), "wait");
            return;
        }
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event)
            return;
        if (SUCCEEDED(ptr->SetEventOnCompletion(value, event)))
            WaitForSingleObject(event,
                                DWORD(std::min<UINT64>(timeout / 1000000 + !!(timeout % 1000000), INFINITE - 1)));
        CloseHandle(event);
    }
    uint64_t GetValue() const override { return ptr->GetCompletedValue(); }
};
std::unique_ptr<IFence> DX12Device::CreateFence(uint64_t initial)
{
    ComPtr<ID3D12Fence> handle;
    if (!Check(native->CreateFence(initial, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&handle)), "CreateFence"))
        return {};
    return std::make_unique<Fence>(*this, handle.Get());
}

class Swapchain final : public ISwapchain
{
    struct Buffer
    {
        RenderTargetHandle target;
        TextureHandle texture;
    };
    DX12Device& device;
    ComPtr<IDXGISwapChain3> chain;
    std::vector<Buffer> buffers;
    UINT width, height, count, index = 0;
    Format format;
    bool acquired = false, failed = false;

    void Clear()
    {
        acquired = false;
        for (auto& b : buffers)
            device.DestroyRenderTarget(b.target);
        buffers.clear();
        device.WaitIdle();
    }
    bool CreateViews()
    {
        TextureDesc d;
        d.width = width;
        d.height = height;
        d.format = format;
        d.usage = ResourceUsage::RenderTarget;
        d.lifetime = ResourceLifetimeClass::External;
        for (UINT i = 0; i < count; ++i)
        {
            ComPtr<ID3D12Resource> back;
            if (!Check(chain->GetBuffer(i, IID_PPV_ARGS(&back)), "GetBuffer"))
                return false;
            auto texture = device.Wrap(std::move(back), d);
            buffers.push_back({device.targets.Add({texture, {}}), texture});
        }
        return AcquireForFrame();
    }

  public:
    Swapchain(DX12Device& dev, IDXGISwapChain3* sc, const IDevice::SwapchainDesc& desc, UINT n)
        : device(dev), chain(sc), width(desc.width), height(desc.height), count(n), format(desc.format)
    {
        failed = !CreateViews();
    }
    ~Swapchain() override { Clear(); }
    bool AcquireForFrame() override
    {
        if (failed || buffers.size() != count)
            return false;
        index = chain->GetCurrentBackBufferIndex();
        acquired = true;
        return true;
    }
    void Present(bool vsync) override
    {
        if (!CanRenderFrame())
            return;
        auto* back = device.textures.Get(buffers[index].texture);
        if (!back)
        {
            failed = true;
            return;
        }
        device.Barrier(*back, D3D12_RESOURCE_STATE_PRESENT);
        device.Flush();
        acquired = false;
        failed = device.lost || !Check(chain->Present(vsync ? 1 : 0, 0), "Present");
        if (!failed)
            AcquireForFrame();
    }
    void Resize(uint32_t w, uint32_t h) override
    {
        if (!w || !h || (!failed && w == width && h == height))
            return;
        Clear();
        failed = !Check(chain->ResizeBuffers(count, w, h, DXGI_FORMAT_UNKNOWN, 0), "ResizeBuffers");
        if (failed)
            return;
        width = w;
        height = h;
        failed = !CreateViews();
    }
    uint32_t GetCurrentBackbufferIndex() const override { return index; }
    TextureHandle GetBackbufferTexture(uint32_t i) const override
    {
        return i < buffers.size() ? buffers[i].texture : TextureHandle{};
    }
    RenderTargetHandle GetBackbufferRenderTarget(uint32_t i) const override
    {
        return i < buffers.size() ? buffers[i].target : RenderTargetHandle{};
    }
    uint32_t GetWidth() const override { return width; }
    uint32_t GetHeight() const override { return height; }
    Format GetBackbufferFormat() const override { return format; }
    bool CanRenderFrame() const override { return !failed && acquired && width && height; }
    bool NeedsRecreate() const override { return failed; }
    SwapchainFrameStatus QueryFrameStatus() const override
    {
        SwapchainFrameStatus status{};
        status.phase = CanRenderFrame() ? SwapchainFramePhase::Acquired : SwapchainFramePhase::Uninitialized;
        status.currentBackbufferIndex = index;
        status.bufferCount = count;
        status.hasRenderableBackbuffer = CanRenderFrame();
        return status;
    }
    SwapchainRuntimeDesc GetRuntimeDesc() const override
    {
        SwapchainRuntimeDesc desc{};
        desc.presentQueue = QueueType::Graphics;
        desc.presentMode = "dxgi_flip_discard";
        return desc;
    }
};

std::unique_ptr<ISwapchain> DX12Device::CreateSwapchain(const SwapchainDesc& desc)
{
    if (!initialized || desc.windowHandle.backend != platform::NativeWindowBackend::Win32 || !desc.windowHandle.native)
        return nullptr;
    DXGI_SWAP_CHAIN_DESC1 sc{};
    sc.Width = desc.width;
    sc.Height = desc.height;
    sc.SampleDesc.Count = 1;
    sc.BufferCount = std::clamp<UINT>(desc.bufferCount, 2, DXGI_MAX_SWAP_CHAIN_BUFFERS);
    sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    switch (desc.format)
    {
    case Format::BGRA8_UNORM:
    case Format::BGRA8_UNORM_SRGB:
        sc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        break;
    case Format::RGBA8_UNORM:
    case Format::RGBA8_UNORM_SRGB:
        sc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        break;
    default:
        return nullptr;
    }
    HWND hwnd = static_cast<HWND>(desc.windowHandle.native);
    ComPtr<IDXGISwapChain1> base;
    ComPtr<IDXGISwapChain3> chain;
    if (!Check(factory->CreateSwapChainForHwnd(queue.Get(), hwnd, &sc, nullptr, nullptr, &base),
               "CreateSwapChainForHwnd") ||
        !Check(base.As(&chain), "IDXGISwapChain3"))
        return nullptr;
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    auto result = std::make_unique<Swapchain>(*this, chain.Get(), desc, sc.BufferCount);
    if (!result->CanRenderFrame())
        return nullptr;
    return result;
}

static std::unique_ptr<IDevice> Create()
{
    return std::make_unique<DX12Device>();
}
static DeviceFactory::Registrar registration(DeviceFactory::BackendType::DirectX12, &Create, &Enumerate);
} // namespace engine::renderer::dx12