#include "DX12Device.hpp"

namespace engine::renderer::dx12
{
namespace
{
struct View
{
    BufferHandle buffer;
    TextureHandle texture;
};
struct Registers
{
    std::array<BufferBinding, 128> constants{};
    std::array<View, 128> srv{}, uav{};
    std::array<UINT, 128> samplers{};
};

class Commands final : public ICommandList
{
    DX12Device& d;
    ID3D12GraphicsCommandList* c;
    Registers regs[6]{};
    PipelineHandle pipeline{};
    Pipeline::Layout layout{};
    std::array<BufferBinding, 32> vertices{};
    BufferBinding indices{};
    D3D12_VIEWPORT viewport{};
    D3D12_RECT scissor{};
    UINT64 last = 0;
    TextureHandle depth{}, colors[4]{};
    template <class F> void Set(UINT slot, ShaderStageMask stages, F update)
    {
        if (slot >= 128)
            return;
        for (UINT i = 0; i < 6; ++i)
            if (UINT(stages) & (1u << i))
                update(regs[i]);
    }
    DescriptorKey Resolve(const Binding&, const Registers&);
    void Write(const Binding&, const Registers&, const DescriptorKey&, D3D12_CPU_DESCRIPTOR_HANDLE);
    bool Prepare(bool compute, bool indexed = false);
    void Indirect(D3D12_INDIRECT_ARGUMENT_TYPE, BufferHandle, UINT64, UINT, UINT);

  public:
    explicit Commands(DX12Device& device) : d(device), c(d.list.Get()) {}
    void* GetNativeCommandBuffer() const noexcept override { return c; }
    uint64_t GetLastSubmittedFenceValue() const override { return last; }
    void Begin() override;
    void End() override;
    uint32_t WriteGpuTimestamp() override;
    void BeginRenderPass(const RenderPassBeginInfo& info) override;
    void EndRenderPass() override;
    void SetPipeline(PipelineHandle pipeline) override;
    void SetVertexBuffer(uint32_t slot, BufferHandle buf, uint32_t offset) override;
    void SetIndexBuffer(BufferHandle buf, bool is32bit, uint32_t offset) override;
    void SetConstantBuffer(uint32_t slot, BufferHandle buf, ShaderStageMask stages) override;
    void SetConstantBufferRange(uint32_t slot, BufferBinding binding, ShaderStageMask stages) override;
    void SetShaderResource(uint32_t slot, TextureHandle tex, ShaderStageMask stages) override;
    void SetShaderResource(uint32_t slot, BufferHandle buf, ShaderStageMask stages) override;
    void SetUnorderedAccess(uint32_t slot, TextureHandle tex, ShaderStageMask stages) override;
    void SetUnorderedAccess(uint32_t slot, BufferHandle buf, ShaderStageMask stages) override;
    void SetSampler(uint32_t slot, uint32_t samplerIdx, ShaderStageMask stages) override;
    void SetViewport(float x, float y, float w, float h, float mn, float mx) override;
    void SetScissor(int32_t x, int32_t y, uint32_t w, uint32_t h) override;
    void Draw(uint32_t verts, uint32_t inst, uint32_t firstVert, uint32_t firstInst) override;
    void DrawIndexed(uint32_t idx, uint32_t inst, uint32_t firstIdx, int32_t voff, uint32_t firstInst) override;
    void DrawIndirect(BufferHandle args, uint64_t byteOffset, uint32_t drawCount, uint32_t stride) override;
    void DrawIndexedIndirect(BufferHandle args, uint64_t byteOffset, uint32_t drawCount, uint32_t stride) override;
    void Dispatch(uint32_t gx, uint32_t gy, uint32_t gz) override;
    void DispatchIndirect(BufferHandle args, uint64_t byteOffset) override;
    void TransitionResource(BufferHandle buf, ResourceState b, ResourceState a) override;
    void TransitionResource(TextureHandle tex, ResourceState b, ResourceState a) override;
    void TransitionRenderTarget(RenderTargetHandle rt, ResourceState b, ResourceState a) override;
    void CopyBuffer(BufferHandle dst, uint64_t dstOff, BufferHandle src, uint64_t srcOff, uint64_t size) override;
    void CopyTexture(TextureHandle dst, uint32_t dstMip, TextureHandle src, uint32_t srcMip) override;
    void Submit(QueueType queue) override;
};

void Commands::Begin()
{
    for (auto& r : regs)
        r = {};
    pipeline = {};
    vertices = {};
    indices = {};
    layout = {};
}
void Commands::End() {}
void Commands::Submit(QueueType)
{
    d.Flush();
    last = d.serial;
}
UINT Commands::WriteGpuTimestamp()
{
    return d.timestamps && d.Current().stamps < maxQueries - 1 ? d.Timestamp() : kInvalidGpuTimestamp;
}

void Commands::BeginRenderPass(const RenderPassBeginInfo& pass)
{
    layout = {};
    for (auto& r : regs)
        r.srv = {};
    for (auto& color : colors)
        color = {};
    auto* rt = d.targets.Get(pass.renderTarget);
    auto* dt = pass.depthTarget ? d.targets.Get(pass.depthTarget) : rt;
    depth = dt ? dt->depth : TextureHandle{};
    UINT count = 0;
    auto bind = [&](TextureHandle h, bool clear, const ClearValue& value) {
        auto* t = d.textures.Get(h);
        if (!t)
            return;
        d.Barrier(*t, D3D12_RESOURCE_STATE_RENDER_TARGET);
        colors[count] = h;
        D3D12_RENDER_TARGET_VIEW_DESC v{};
        v.Format = FormatOf(t->desc.format);
        v.ViewDimension = t->desc.sampleCount > 1 ? D3D12_RTV_DIMENSION_TEXTURE2DMS : D3D12_RTV_DIMENSION_TEXTURE2D;
        layout[5] = t->desc.sampleCount;
        layout[count] = v.Format;
        auto dest = d.rtv.Cpu(count++);
        d.native->CreateRenderTargetView(t->ptr.Get(), &v, dest);
        if (clear)
            c->ClearRenderTargetView(dest, value.color, 0, nullptr);
    };
    if (rt && !pass.depthOnly && rt->color)
    {
        bind(rt->color, pass.clearColor, pass.colorClear);
        for (UINT i = 0; i < std::min(pass.extraColorTargetCount, kMaxExtraColorTargets); ++i)
            bind(d.GetRenderTargetColorTexture(pass.extraColorTargets[i]), pass.clearExtraColors,
                 pass.extraColorClears[i]);
    }
    auto colorStart = d.rtv.Cpu(0), depthStart = d.dsv.Cpu(0);
    auto* t = d.textures.Get(depth);
    if (t)
    {
        bool read = pass.readOnlyDepth && !pass.clearDepth && !pass.clearStencil;
        d.Barrier(*t, read ? shaderRead | D3D12_RESOURCE_STATE_DEPTH_READ : D3D12_RESOURCE_STATE_DEPTH_WRITE);
        D3D12_DEPTH_STENCIL_VIEW_DESC v{};
        v.Format = FormatOf(t->desc.format);
        v.ViewDimension = t->desc.sampleCount > 1 ? D3D12_DSV_DIMENSION_TEXTURE2DMS : D3D12_DSV_DIMENSION_TEXTURE2D;
        bool stencil = t->desc.format == Format::D24_UNORM_S8_UINT || t->desc.format == Format::D32_FLOAT_S8X24_UINT;
        if (read)
            v.Flags = stencil ? D3D12_DSV_FLAG_READ_ONLY_DEPTH | D3D12_DSV_FLAG_READ_ONLY_STENCIL
                              : D3D12_DSV_FLAG_READ_ONLY_DEPTH;
        layout[4] = v.Format;
        layout[5] = t->desc.sampleCount;
        layout[6] = read;
        d.native->CreateDepthStencilView(t->ptr.Get(), &v, depthStart);
        UINT flags = (pass.clearDepth ? D3D12_CLEAR_FLAG_DEPTH : 0) |
                     (pass.clearStencil && stencil ? D3D12_CLEAR_FLAG_STENCIL : 0);
        if (flags)
            c->ClearDepthStencilView(depthStart, D3D12_CLEAR_FLAGS(flags),
                                     pass.reversedZ ? 1.f - pass.depthClear.depth : pass.depthClear.depth,
                                     pass.depthClear.stencil, 0, nullptr);
    }
    c->OMSetRenderTargets(count, count ? &colorStart : nullptr, TRUE, t ? &depthStart : nullptr);
}
void Commands::EndRenderPass()
{
    c->OMSetRenderTargets(0, nullptr, FALSE, nullptr);
    depth = {};
    layout = {};
    for (auto& color : colors)
        color = {};
}
void Commands::SetPipeline(PipelineHandle h)
{
    pipeline = h;
}
void Commands::SetVertexBuffer(UINT i, BufferHandle b, UINT offset)
{
    if (i < vertices.size())
        vertices[i] = {b, offset, 0};
}
void Commands::SetIndexBuffer(BufferHandle b, bool wide, UINT at)
{
    indices = {b, at, wide ? 4u : 2u};
}
void Commands::SetConstantBuffer(UINT i, BufferHandle b, ShaderStageMask mask)
{
    SetConstantBufferRange(i, {b, 0, 0}, mask);
}
void Commands::SetConstantBufferRange(UINT i, BufferBinding b, ShaderStageMask mask)
{
    Set(i, mask, [&](Registers& r) { r.constants[i] = b; });
}
void Commands::SetShaderResource(UINT i, TextureHandle t, ShaderStageMask mask)
{
    Set(i, mask, [&](Registers& r) { r.srv[i] = {{}, t}; });
}
void Commands::SetShaderResource(UINT i, BufferHandle b, ShaderStageMask mask)
{
    Set(i, mask, [&](Registers& r) { r.srv[i] = {b, {}}; });
}
void Commands::SetUnorderedAccess(UINT i, TextureHandle t, ShaderStageMask mask)
{
    Set(i, mask, [&](Registers& r) { r.uav[i] = {{}, t}; });
}
void Commands::SetUnorderedAccess(UINT i, BufferHandle b, ShaderStageMask mask)
{
    Set(i, mask, [&](Registers& r) { r.uav[i] = {b, {}}; });
}
void Commands::SetSampler(UINT i, UINT s, ShaderStageMask mask)
{
    Set(i, mask, [&](Registers& r) { r.samplers[i] = s; });
}
void Commands::SetViewport(float x, float y, float w, float h, float mn, float mx)
{
    viewport = {x, y, w, h, mn, mx};
}
void Commands::SetScissor(int32_t x, int32_t y, UINT w, UINT h)
{
    scissor = {x, y, x + LONG(w), y + LONG(h)};
}

// Resolve on every use, including a cache hit: the view is immutable but
// the underlying resource may have changed state or upload address.
DescriptorKey Commands::Resolve(const Binding& b, const Registers& r)
{
    if (b.type == D3D12_DESCRIPTOR_RANGE_TYPE_CBV)
    {
        const auto cb = r.constants[b.slot];
        auto* buf = d.buffers.Get(cb.buffer);
        if (!buf || cb.offset >= buf->desc.byteSize)
            return {};
        const auto address = d.BindUpload(*buf, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
        if (!address)
            return {};
        const auto available = buf->desc.byteSize - cb.offset;
        const auto bytes = std::min<UINT64>(cb.size ? std::min<UINT64>(cb.size, available) : available, 65536);
        return {nullptr, address + cb.offset, UINT(Align(bytes, 256))};
    }
    const bool write = b.type == D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    auto view = write ? r.uav[b.slot] : r.srv[b.slot];
    State state = write ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : shaderRead;
    if (b.dimension == D3D_SRV_DIMENSION_BUFFER || b.dimension == D3D_SRV_DIMENSION_BUFFEREX)
    {
        auto* buf = d.buffers.Get(view.buffer);
        if (buf)
            d.BindView(*buf, state);
        return {buf ? buf->ptr.Get() : nullptr};
    }
    auto* tex = d.textures.Get(view.texture);
    if (tex && view.texture == depth)
    {
        if (!layout[6])
            tex = nullptr;
        else
            state |= D3D12_RESOURCE_STATE_DEPTH_READ;
    }
    for (auto h : colors)
        if (h == view.texture)
            tex = nullptr;
    if (tex && write && !HasFlag(tex->desc.usage, ResourceUsage::UnorderedAccess))
        tex = nullptr;
    if (tex)
        d.BindView(*tex, state);
    return {tex ? tex->ptr.Get() : nullptr};
}

void Commands::Write(const Binding& b, const Registers& r, const DescriptorKey& key, D3D12_CPU_DESCRIPTOR_HANDLE dest)
{
    auto* dev = d.native.Get();
    if (b.type == D3D12_DESCRIPTOR_RANGE_TYPE_CBV)
    {
        D3D12_CONSTANT_BUFFER_VIEW_DESC view{key.address, key.size};
        dev->CreateConstantBufferView(key.address ? &view : nullptr, dest);
        return;
    }
    const bool write = b.type == D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    auto view = write ? r.uav[b.slot] : r.srv[b.slot];
    if (b.dimension == D3D_SRV_DIMENSION_BUFFER || b.dimension == D3D_SRV_DIMENSION_BUFFEREX)
    {
        auto* buf = d.buffers.Get(view.buffer);
        auto* resource = buf ? buf->ptr.Get() : nullptr;
        bool raw = b.input == D3D_SIT_BYTEADDRESS || b.input == D3D_SIT_UAV_RWBYTEADDRESS;
        UINT stride = raw ? 0 : buf && buf->desc.stride ? buf->desc.stride : 4;
        UINT elements = buf ? UINT(buf->desc.byteSize / (stride ? stride : 4)) : 1;
        if (write)
        {
            D3D12_UNORDERED_ACCESS_VIEW_DESC u{};
            u.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            u.Buffer.NumElements = elements;
            u.Buffer.StructureByteStride = stride;
            if (raw)
            {
                u.Format = DXGI_FORMAT_R32_TYPELESS;
                u.Buffer.Flags = D3D12_BUFFER_UAV_FLAG_RAW;
            }
            dev->CreateUnorderedAccessView(resource, nullptr, &u, dest);
        }
        else
        {
            D3D12_SHADER_RESOURCE_VIEW_DESC s{};
            s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            s.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            s.Buffer.NumElements = elements;
            s.Buffer.StructureByteStride = stride;
            if (raw)
            {
                s.Format = DXGI_FORMAT_R32_TYPELESS;
                s.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
            }
            dev->CreateShaderResourceView(resource, &s, dest);
        }
        return;
    }
    auto* tex = key.resource ? d.textures.Get(view.texture) : nullptr;
    if (write)
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC u{};
        u.Format = DXGI_FORMAT_R32_FLOAT;
        u.ViewDimension = D3D12_UAV_DIMENSION(b.dimension);
        dev->CreateUnorderedAccessView(tex ? tex->ptr.Get() : nullptr, nullptr, tex ? &tex->uav : &u, dest);
    }
    else
    {
        D3D12_SHADER_RESOURCE_VIEW_DESC s{};
        s.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        s.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        s.ViewDimension = D3D12_SRV_DIMENSION(b.dimension);
        s.Texture2D.MipLevels = 1;
        dev->CreateShaderResourceView(tex ? tex->ptr.Get() : nullptr, tex ? &tex->srv : &s, dest);
    }
}
bool Commands::Prepare(bool compute, bool indexed)
{
    std::lock_guard lock(d.shaderLock);
    auto* p = d.pipelines.Get(pipeline);
    if (!p || bool(p->shaders[2]) != compute || d.lost)
        return false;
    auto* state = p->Resolve(d.native.Get(), compute ? Pipeline::Layout{} : layout);
    if (!state)
        return false;
    // The device owns one native list. Flush invalidates both root namespaces.
    auto& bound = d.bound;
    if (!bound.pipeline || !d.cacheTables)
    {
        ID3D12DescriptorHeap* heaps[] = {d.views.ptr.Get(), d.samplers.ptr.Get()};
        c->SetDescriptorHeaps(2, heaps);
    }
    if (bound.pipeline != state || !d.cacheTables)
    {
        c->SetPipelineState(state);
        bound.pipeline = state;
    }
    auto& root = bound.roots[compute ? 1 : 0];
    if (root.signature != p->root.Get() || !d.cacheTables)
    {
        root.signature = p->root.Get();
        root.tables.fill(0);
        root.imageIndex = UINT_MAX;
        if (compute)
            c->SetComputeRootSignature(root.signature);
        else
            c->SetGraphicsRootSignature(root.signature);
    }
    if (!compute)
    {
        c->RSSetViewports(1, &viewport);
        constexpr D3D12_RECT full{0, 0, LONG_MAX, LONG_MAX};
        c->RSSetScissorRects(1, p->desc.rasterizer.scissorTest ? &scissor : &full);
        constexpr D3D_PRIMITIVE_TOPOLOGY topology[] = {
            D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP, D3D_PRIMITIVE_TOPOLOGY_LINELIST,
            D3D_PRIMITIVE_TOPOLOGY_LINESTRIP, D3D_PRIMITIVE_TOPOLOGY_POINTLIST};
        c->IASetPrimitiveTopology(topology[UINT(p->desc.topology)]);
        for (auto& binding : p->desc.vertexLayout.bindings)
        {
            if (binding.binding >= vertices.size())
                return false;
            auto v = vertices[binding.binding];
            auto* buf = d.buffers.Get(v.buffer);
            if (!buf || v.offset >= buf->desc.byteSize)
                return false;
            const auto address = d.BindUpload(*buf, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
            if (!address)
                return false;
            D3D12_VERTEX_BUFFER_VIEW vb{address + v.offset,
                                        UINT(buf->desc.byteSize - v.offset),
                                        buf->desc.stride ? buf->desc.stride : binding.stride};
            c->IASetVertexBuffers(binding.binding, 1, &vb);
        }
        if (indexed)
        {
            auto* buf = d.buffers.Get(indices.buffer);
            if (!buf || indices.offset >= buf->desc.byteSize)
                return false;
            const auto address = d.BindUpload(*buf, D3D12_RESOURCE_STATE_INDEX_BUFFER);
            if (!address)
                return false;
            D3D12_INDEX_BUFFER_VIEW ib{address + indices.offset,
                                       UINT(buf->desc.byteSize - indices.offset),
                                       indices.size == 4 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT};
            c->IASetIndexBuffer(&ib);
        }
    }
    if (!compute && p->shaders[1] && p->shaders[1]->indexedImages)
    {
        auto image = regs[1].srv[0].texture;
        auto* tex = d.textures.Get(image);
        if (!tex || tex->srv.ViewDimension != D3D12_SRV_DIMENSION_TEXTURE2D ||
            image == depth || std::find(std::begin(colors), std::end(colors), image) != std::end(colors))
            return false;
        d.Barrier(*tex, shaderRead);
        const UINT base = frameCount * viewCount + d.index * indexedTextureCount;
        const UINT slot = UINT(p->tables.size());
        if (tex->indexedEpoch != d.epoch)
        {
            auto& count = d.Current().indexedUsed;
            if (count >= indexedTextureCount)
            {
                Debug::LogError("DX12 indexed image table exhausted");
                return false;
            }
            tex->indexedEpoch = d.epoch;
            tex->indexedSlot = count++;
            d.native->CreateShaderResourceView(tex->ptr.Get(), &tex->srv, d.views.Cpu(base + tex->indexedSlot));
            ++d.stats.descriptorSetUpdates;
        }
        if (!root.tables[slot])
        {
            const auto gpu = d.views.Gpu(base);
            c->SetGraphicsRootDescriptorTable(slot, gpu);
            root.tables[slot] = gpu.ptr;
            ++d.stats.descriptorSetBinds;
        }
        if (root.imageIndex != tex->indexedSlot)
        {
            c->SetGraphicsRoot32BitConstant(slot + 1, tex->indexedSlot, 0);
            root.imageIndex = tex->indexedSlot;
        }
    }
    for (UINT i = 0; i < p->tables.size(); ++i)
    {
        auto& table = p->tables[i];
        auto& r = regs[table.stage];
        auto& first = table.bindings.front();
        D3D12_GPU_DESCRIPTOR_HANDLE handle{};
        if (first.type == D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER)
        {
            if (d.samplerCache.empty())
                d.CreateSampler({});
            UINT s = r.samplers[first.slot];
            handle = d.samplers.Gpu(s < d.samplerCache.size() ? s : 0);
        }
        else
        {
            bool dirty = !d.cacheTables || table.epoch != d.epoch;
            for (size_t j = 0; j < table.bindings.size(); ++j)
            {
                const auto key = Resolve(table.bindings[j], r);
                dirty |= !(key == table.keys[j]);
                table.keys[j] = key;
            }
            if (dirty)
            {
                auto& at = d.Current().views;
                if (at + table.bindings.size() > viewCount)
                {
                    table.epoch = 0;
                    Debug::LogError("DX12 exhausted frame descriptor space");
                    return false;
                }
                UINT start = d.index * viewCount + at;
                table.handle = d.views.Gpu(start);
                for (size_t j = 0; j < table.bindings.size(); ++j)
                    Write(table.bindings[j], r, table.keys[j], d.views.Cpu(start++));
                at += UINT(table.bindings.size());
                table.epoch = d.epoch;
                ++d.stats.descriptorSetUpdates;
            }
            handle = table.handle;
        }
        if (d.cacheTables && root.tables[i] == handle.ptr)
            continue;
        root.tables[i] = handle.ptr;
        ++d.stats.descriptorSetBinds;
        if (compute)
            c->SetComputeRootDescriptorTable(i, handle);
        else
            c->SetGraphicsRootDescriptorTable(i, handle);
    }
    return true;
}

void Commands::Draw(UINT n, UINT instances, UINT first, UINT start)
{
    if (Prepare(false))
    {
        c->DrawInstanced(n, instances, first, start);
        ++d.draws;
    }
}
void Commands::DrawIndexed(UINT n, UINT instances, UINT first, int32_t offset, UINT start)
{
    if (Prepare(false, true))
    {
        c->DrawIndexedInstanced(n, instances, first, offset, start);
        ++d.draws;
    }
}
void Commands::Dispatch(UINT x, UINT y, UINT z)
{
    if (Prepare(true))
        c->Dispatch(x, y, z);
}

void Commands::Indirect(D3D12_INDIRECT_ARGUMENT_TYPE type, BufferHandle h, UINT64 at, UINT n, UINT stride)
{
    auto* b = d.buffers.Get(h);
    bool dispatch = type == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    bool indexed = type == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
    UINT size = dispatch  ? sizeof(D3D12_DISPATCH_ARGUMENTS)
                : indexed ? sizeof(D3D12_DRAW_INDEXED_ARGUMENTS)
                          : sizeof(D3D12_DRAW_ARGUMENTS);
    if (!stride)
        stride = size;
    if (!b || !n || stride < size || at > b->desc.byteSize || UINT64(n - 1) * stride + size > b->desc.byteSize - at ||
        !Prepare(dispatch, indexed))
        return;
    auto& sig = d.indirect[{type, stride}];
    if (!sig)
    {
        D3D12_INDIRECT_ARGUMENT_DESC arg{};
        arg.Type = type;
        D3D12_COMMAND_SIGNATURE_DESC desc{stride, 1, &arg, 0};
        if (!Check(d.native->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&sig)), "command signature"))
            return;
    }
    d.Barrier(*b, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    c->ExecuteIndirect(sig.Get(), n, b->ptr.Get(), at, nullptr, 0);
    if (!dispatch)
        d.draws += n;
}
void Commands::DrawIndirect(BufferHandle b, UINT64 offset, UINT count, UINT stride)
{
    Indirect(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW, b, offset, count, stride);
}
void Commands::DrawIndexedIndirect(BufferHandle b, UINT64 offset, UINT count, UINT stride)
{
    Indirect(D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, b, offset, count, stride);
}
void Commands::DispatchIndirect(BufferHandle b, UINT64 offset)
{
    Indirect(D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH, b, offset, 1, sizeof(D3D12_DISPATCH_ARGUMENTS));
}
void Commands::TransitionResource(BufferHandle h, ResourceState, ResourceState next)
{
    if (auto* b = d.buffers.Get(h))
        d.Barrier(*b, StateOf(next));
}
void Commands::TransitionResource(TextureHandle h, ResourceState, ResourceState next)
{
    if (auto* t = d.textures.Get(h))
        d.Barrier(*t, StateOf(next));
}
void Commands::TransitionRenderTarget(RenderTargetHandle h, ResourceState before, ResourceState after)
{
    if (auto* rt = d.targets.Get(h))
    {
        bool isDepth = after == ResourceState::DepthRead || after == ResourceState::DepthWrite;
        TransitionResource(isDepth || !rt->color ? rt->depth : rt->color, before, after);
    }
}
void Commands::CopyBuffer(BufferHandle dst, UINT64 at, BufferHandle src, UINT64 offset, UINT64 size)
{
    auto* a = d.buffers.Get(src);
    auto* b = d.buffers.Get(dst);
    if (!a || !b || a == b || !size || offset > a->desc.byteSize || at > b->desc.byteSize ||
        size > a->desc.byteSize - offset || size > b->desc.byteSize - at)
        return;
    if (!d.MaterializeUpload(*a) || !d.MaterializeUpload(*b))
        return;
    d.Barrier(*a, D3D12_RESOURCE_STATE_COPY_SOURCE);
    d.Barrier(*b, D3D12_RESOURCE_STATE_COPY_DEST);
    c->CopyBufferRegion(b->ptr.Get(), at, a->ptr.Get(), offset, size);
    // Flush signals this value immediately after executing the open direct list.
    if (b->readback)
        b->readbackFence = d.serial + 1;
}
void Commands::CopyTexture(TextureHandle dst, UINT dm, TextureHandle src, UINT sm)
{
    auto* a = d.textures.Get(src);
    auto* b = d.textures.Get(dst);
    if (!a || !b || a == b)
        return;
    if (a->desc.sampleCount > 1 && b->desc.sampleCount == 1)
    {
        d.Barrier(*a, D3D12_RESOURCE_STATE_RESOLVE_SOURCE);
        d.Barrier(*b, D3D12_RESOURCE_STATE_RESOLVE_DEST);
        c->ResolveSubresource(b->ptr.Get(), dm, a->ptr.Get(), sm, FormatOf(b->desc.format));
        return;
    }
    d.Barrier(*a, D3D12_RESOURCE_STATE_COPY_SOURCE);
    d.Barrier(*b, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION from{}, to{};
    from.pResource = a->ptr.Get();
    from.SubresourceIndex = sm;
    to.pResource = b->ptr.Get();
    to.SubresourceIndex = dm;
    c->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
}
} // namespace
std::unique_ptr<ICommandList> DX12Device::CreateCommandList(QueueType)
{
    return std::make_unique<Commands>(*this);
}
} // namespace engine::renderer::dx12