#include "ImGuiKromRenderer.hpp"
#include "imgui.h"
#include <algorithm>

namespace engine::renderer::addons::editor::ImGuiKromRenderer
{
namespace
{
struct State
{
    IDevice& device;
    BufferHandle vb{}, ib{}, cb{};
    size_t vertices = 0, indices = 0;
    PipelineHandle pipeline{};
    uint32_t linear = 0, nearest = 0;

    BufferHandle Buffer(BufferType type, ResourceUsage usage, size_t count, uint32_t stride)
    {
        BufferDesc desc;
        desc.type = type;
        desc.access = MemoryAccess::CpuWrite;
        desc.lifetime = ResourceLifetimeClass::PerFrameTransient;
        desc.usage = usage;
        desc.byteSize = count * stride;
        desc.stride = stride;
        desc.debugName = "ImGui";
        return device.CreateBuffer(desc);
    }
    void Destroy(ImTextureData* tex)
    {
        if (tex->TexID != ImTextureID_Invalid)
            device.DestroyTexture(TextureHandle{uint32_t(tex->TexID)});
        tex->SetTexID(ImTextureID_Invalid);
        tex->SetStatus(ImTextureStatus_Destroyed);
    }
    void Update(ImTextureData* tex)
    {
        if (tex->Status == ImTextureStatus_WantDestroy)
        {
            Destroy(tex);
            return;
        }
        if (tex->Status == ImTextureStatus_WantCreate)
        {
            TextureDesc desc;
            desc.width = tex->Width;
            desc.height = tex->Height;
            desc.debugName = "ImGui atlas";
            auto handle = device.CreateTexture(desc);
            if (!handle)
                return;
            tex->SetTexID(handle.value);
        }
        if (tex->Status == ImTextureStatus_WantCreate || tex->Status == ImTextureStatus_WantUpdates)
        {
            device.UploadTextureData(TextureHandle{uint32_t(tex->TexID)}, tex->GetPixels(), tex->GetSizeInBytes());
            tex->SetStatus(ImTextureStatus_OK);
        }
    }
};
void Reset(const ImDrawList*, const ImDrawCmd*) {}
void Linear(const ImDrawList*, const ImDrawCmd*) {}
void Nearest(const ImDrawList*, const ImDrawCmd*) {}
} // namespace

bool Init(IDevice& device)
{
    constexpr auto source = R"(
        cbuffer Projection : register(b0) { float2 scale; float2 translate; };
        struct Vertex { float4 position:SV_Position; float4 color:COLOR0; float2 uv:TEXCOORD0; };
        Vertex vs(float2 p:POSITION,float2 uv:TEXCOORD0,float4 color:COLOR0) {
            Vertex v;
            v.position=float4(p*scale+translate,0.5,1.0); v.color=color; v.uv=uv;
            return v;
        }
#ifdef KROM_INDEXED_IMAGES
        Texture2D images[16384] : register(t0, space1);
        cbuffer KromImageSelector : register(b0, space1) { uint imageIndex; };
        #define image images[imageIndex]
#else
        Texture2D image : register(t0);
#endif
        SamplerState filtering : register(s0);
        float4 ps(Vertex v):SV_Target { return v.color*image.Sample(filtering,v.uv); }
    )";
    auto vs = device.CreateShaderFromSource(source, ShaderStageMask::Vertex, "vs", "ImGui VS");
    const std::string pixel = device.SupportsFeature("indexed-images")
        ? std::string("#define KROM_INDEXED_IMAGES 1\n") + source : source;
    auto ps = device.CreateShaderFromSource(pixel, ShaderStageMask::Fragment, "ps", "ImGui PS");
    PipelineDesc p;
    p.debugName = "ImGui";
    p.shaderStages = {{vs, ShaderStageMask::Vertex, "vs"}, {ps, ShaderStageMask::Fragment, "ps"}};
    p.vertexLayout.bindings = {{0, sizeof(ImDrawVert)}};
    p.vertexLayout.attributes = {{VertexSemantic::Position, Format::RG32_FLOAT, 0, offsetof(ImDrawVert, pos)},
                                 {VertexSemantic::TexCoord0, Format::RG32_FLOAT, 0, offsetof(ImDrawVert, uv)},
                                 {VertexSemantic::Color0, Format::RGBA8_UNORM, 0, offsetof(ImDrawVert, col)}};
    p.rasterizer.scissorTest = true;
    p.rasterizer.cullMode = CullMode::None;
    p.depthStencil.depthEnable = p.depthStencil.depthWrite = false;
    auto& blend = p.blendStates[0];
    blend.blendEnable = true;
    blend.srcBlend = BlendFactor::SrcAlpha;
    blend.dstBlend = blend.dstBlendAlpha = BlendFactor::InvSrcAlpha;
    auto pipe = vs && ps ? device.CreatePipeline(p) : PipelineHandle{};
    device.DestroyShader(vs);
    device.DestroyShader(ps);
    if (!pipe)
        return false;
    auto* s = new State{device};
    s->pipeline = pipe;
    s->cb = s->Buffer(BufferType::Constant, ResourceUsage::ConstantBuffer, 1, 16);
    if (!s->cb)
    {
        device.DestroyPipeline(pipe);
        delete s;
        return false;
    }
    SamplerDesc sampler;
    sampler.addressU = sampler.addressV = sampler.addressW = WrapMode::Clamp;
    s->linear = device.CreateSampler(sampler);
    sampler.minFilter = sampler.magFilter = sampler.mipFilter = FilterMode::Nearest;
    s->nearest = device.CreateSampler(sampler);
    auto& io = ImGui::GetIO();
    io.BackendRendererUserData = s;
    io.BackendRendererName = "KROM";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    auto& platform = ImGui::GetPlatformIO();
    platform.DrawCallback_ResetRenderState = Reset;
    platform.DrawCallback_SetSamplerLinear = Linear;
    platform.DrawCallback_SetSamplerNearest = Nearest;
    return true;
}

void Shutdown()
{
    auto& io = ImGui::GetIO();
    auto* s = static_cast<State*>(io.BackendRendererUserData);
    if (!s)
        return;
    for (auto* tex : ImGui::GetPlatformIO().Textures)
        if (tex->RefCount == 1)
            s->Destroy(tex);
    for (auto h : {s->vb, s->ib, s->cb})
        s->device.DestroyBuffer(h);
    s->device.DestroyPipeline(s->pipeline);
    delete s;
    io.BackendRendererUserData = nullptr;
    io.BackendRendererName = nullptr;
    io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset);
    ImGui::GetPlatformIO().ClearRendererHandlers();
}

void Render(ICommandList& cmd)
{
    auto& s = *static_cast<State*>(ImGui::GetIO().BackendRendererUserData);
    auto& data = *ImGui::GetDrawData();
    if (data.Textures)
        for (auto* tex : *data.Textures)
            s.Update(tex);
    auto size = data.DisplaySize, origin = data.DisplayPos, scale = data.FramebufferScale;
    if (size.x <= 0 || size.y <= 0 || !data.TotalVtxCount || !data.TotalIdxCount)
        return;
    if (!s.vb || s.vertices < size_t(data.TotalVtxCount))
    {
        s.device.DestroyBuffer(s.vb);
        s.vertices = data.TotalVtxCount + 5000;
        s.vb = s.Buffer(BufferType::Vertex, ResourceUsage::VertexBuffer, s.vertices, sizeof(ImDrawVert));
    }
    if (!s.ib || s.indices < size_t(data.TotalIdxCount))
    {
        s.device.DestroyBuffer(s.ib);
        s.indices = data.TotalIdxCount + 10000;
        s.ib = s.Buffer(BufferType::Index, ResourceUsage::IndexBuffer, s.indices, sizeof(ImDrawIdx));
    }
    if (!s.vb || !s.ib)
        return;
    size_t vb = 0, ib = 0;
    for (auto* list : data.CmdLists)
    {
        auto vbytes = list->VtxBuffer.Size * sizeof(ImDrawVert), ibytes = list->IdxBuffer.Size * sizeof(ImDrawIdx);
        if ((vbytes && !s.device.UploadBufferData(s.vb, list->VtxBuffer.Data, vbytes, vb)) ||
            (ibytes && !s.device.UploadBufferData(s.ib, list->IdxBuffer.Data, ibytes, ib)))
            return;
        vb += vbytes;
        ib += ibytes;
    }
    float matrix[] = {2.f / size.x, -2.f / size.y, -1.f - 2.f * origin.x / size.x, 1.f + 2.f * origin.y / size.y};
    if (!s.device.UploadBufferData(s.cb, matrix, sizeof(matrix)))
        return;
    auto setup = [&] {
        cmd.SetViewport(0, 0, size.x * scale.x, size.y * scale.y, 0, 1);
        cmd.SetPipeline(s.pipeline);
        cmd.SetVertexBuffer(0, s.vb);
        cmd.SetIndexBuffer(s.ib, sizeof(ImDrawIdx) == 4);
        cmd.SetConstantBuffer(0, s.cb, ShaderStageMask::Vertex);
        cmd.SetSampler(0, s.linear, ShaderStageMask::Fragment);
    };
    setup();
    uint32_t vi = 0, ii = 0;
    for (auto* list : data.CmdLists)
    {
        for (auto& draw : list->CmdBuffer)
        {
            if (auto callback = draw.UserCallback)
            {
                if (callback == Reset || callback == ImDrawCallback_ResetRenderState)
                    setup();
                else if (callback == Linear || callback == Nearest)
                    cmd.SetSampler(0, callback == Linear ? s.linear : s.nearest, ShaderStageMask::Fragment);
                else
                    callback(list, &draw);
                continue;
            }
            auto rect = draw.ClipRect;
            int x = int((rect.x - origin.x) * scale.x), y = int((rect.y - origin.y) * scale.y);
            int w = int((rect.z - origin.x) * scale.x) - x, h = int((rect.w - origin.y) * scale.y) - y;
            if (w <= 0 || h <= 0)
                continue;
            cmd.SetScissor(x, y, w, h);
            cmd.SetShaderResource(0, TextureHandle{uint32_t(draw.GetTexID())}, ShaderStageMask::Fragment);
            cmd.DrawIndexed(draw.ElemCount, 1, ii + draw.IdxOffset, int(vi + draw.VtxOffset), 0);
        }
        vi += list->VtxBuffer.Size;
        ii += list->IdxBuffer.Size;
    }
}
} // namespace engine::renderer::addons::editor::ImGuiKromRenderer