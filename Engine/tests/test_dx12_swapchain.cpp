// Optional Windows GPU integration test. Create a hidden window and exercise
// KROM's actual device registration, native D3D12 rendering, presentation and resize.
#include "DX12Device.hpp"
#include "renderer/ShaderCompiler.hpp"
#include <cstdio>

int main()
{
    using namespace engine::renderer;
    constexpr auto type = DeviceFactory::BackendType::DirectX12;
    DeviceFactory::Registry registry;
    auto adapters = registry.EnumerateAdapters(type);
    auto device = registry.Create(type);
    if (!device || adapters.empty())
        return 1;
    IDevice::DeviceDesc setup{};
    setup.adapterIndex = DeviceFactory::FindBestAdapter(adapters);
    setup.enableDebugLayer = std::getenv("KROM_VALIDATION") != nullptr;
    if (!device->Initialize(setup))
        return 2;
    auto* encoder = dynamic_cast<dx12::DX12Device*>(device.get());
    if (!encoder || !encoder->native ||
        device->GetShaderTargetProfile() != engine::assets::ShaderTargetProfile::DirectX12_SM6)
        return 3;
    auto native = encoder->native;
    auto hwnd = CreateWindowExW(0, L"STATIC", L"KROM DX12 test", WS_OVERLAPPEDWINDOW, 0, 0, 320, 240, nullptr, nullptr,
                                GetModuleHandleW(nullptr), nullptr);
    if (!hwnd)
        return 4;
    IDevice::SwapchainDesc desc{};
    desc.windowHandle.backend = engine::platform::NativeWindowBackend::Win32;
    desc.windowHandle.native = hwnd;
    desc.width = 320;
    desc.height = 240;
    auto chain = device->CreateSwapchain(desc);
    auto cmd = device->CreateCommandList();
    if (!chain || !cmd)
        return 5;
    // A compute shader writes the current frame to a structured UAV. The pixel
    // shader consumes it as an SRV. Exercise nonzero CBV offsets, indirect
    // dispatch, a compute-to-pixel transition and a native graphics PSO.
    using namespace engine;
    // Exercise every stack depth in one group, including the boundary between
    // shared and private storage. A failure in any lane fails the frame readback.
    assets::ShaderAsset probe{};
    probe.debugName = "DX12 traversal stack";
    probe.stage = assets::ShaderStage::Compute;
    probe.sourceLanguage = assets::ShaderSourceLanguage::HLSL;
    probe.entryPoint = "main";
    probe.sourceCode = R"(
        #define SC_KERNEL_TRACE 1
        #define KROM_SCENE_BVH_NO_ALPHA_TEST 1
        #include "scene_bvh_trace.hlsl"
        cbuffer Params : register(b3) { uint frame; };
        RWStructuredBuffer<uint> outputValue : register(u0);
        groupshared uint errors;
        [numthreads(64,1,1)] void main(uint lane : SV_GroupIndex)
        {
            if (lane == 0) errors = 0;
            GroupMemoryBarrierWithGroupSync();
            scStackLane = lane;
            BVH4_DECLARE_STACK
            uint sp = 0;
            const uint depth = 1u + ((lane + frame) % 64u);
            [loop] for (uint i = 0; i < depth; ++i)
            {
                BVH4_WRITE(i + 64u * lane + frame);
            }
            uint bad = 0;
            [loop] while (sp > 0u)
            {
                --sp;
                BVH4_POP
                bad |= entry ^ (sp + 64u * lane + frame);
            }
            InterlockedOr(errors, bad);
            GroupMemoryBarrierWithGroupSync();
            if (lane == 0) outputValue[0] = errors ? ~frame : frame;
        }
    )";
    ShaderCompiler::SetEngineAssetDirectory(std::filesystem::path(__FILE__).parent_path().parent_path() / "shaders");
    assets::CompiledShaderArtifact code{};
    std::string error;
    if (!ShaderCompiler::CompileForTarget(probe, device->GetShaderTargetProfile(), code, &error))
    {
        std::fprintf(stderr, "Stack test compilation failed: %s\n", error.c_str());
        return 28;
    }
    auto cs = device->CreateShaderFromBytecode(code.bytecode.data(), code.bytecode.size(), ShaderStageMask::Compute);
    auto vs = device->CreateShaderFromSource(R"(
        float4 main(float2 p : POSITION) : SV_Position {
            return float4(p, 0, 1);
        }
    )",
                                             ShaderStageMask::Vertex);
    auto ps = device->CreateShaderFromSource(R"(
        StructuredBuffer<uint> inputValue : register(t2);
        float4 main() : SV_Target {
            uint v = inputValue[0] % 3;
            return float4(v == 0, v == 1, v == 2, 1);
        }
    )",
                                             ShaderStageMask::Fragment);
    if (!cs || !vs || !ps)
        return 12;
    PipelineDesc compute, graphics;
    compute.pipelineClass = PipelineClass::Compute;
    compute.shaderStages = {{cs, ShaderStageMask::Compute}};
    graphics.shaderStages = {{vs, ShaderStageMask::Vertex}, {ps, ShaderStageMask::Fragment}};
    graphics.vertexLayout.bindings.push_back({0, 2 * sizeof(float)});
    graphics.vertexLayout.attributes.push_back({VertexSemantic::Position, Format::RG32_FLOAT, 0, 0});
    graphics.rasterizer.cullMode = CullMode::None;
    graphics.depthStencil.depthEnable = false;
    auto cso = device->CreatePipeline(compute);
    auto pso = device->CreatePipeline(graphics);
    if (!cso || !pso)
        return 13;
    // Three different textures, same pipeline, selection changes between
    // draws. A reused table must never overwrite a descriptor still in flight.
    TextureHandle images[3]{};
    PipelineHandle imagePipeline{};
    if (device->SupportsFeature("indexed-images"))
    {
        auto imagePs = device->CreateShaderFromSource(R"(
            Texture2D images[16384] : register(t0, space1);
            cbuffer KromImageSelector : register(b0, space1) { uint imageIndex; };
            float4 main() : SV_Target { return images[imageIndex].Load(int3(0,0,0)); }
        )", ShaderStageMask::Fragment);
        graphics.shaderStages[1].handle = imagePs;
        graphics.rasterizer.scissorTest = true;
        imagePipeline = device->CreatePipeline(graphics);
        device->DestroyShader(imagePs);
        if (!imagePipeline)
            return 25;
        for (unsigned i = 0; i < 3; ++i)
        {
            images[i] = device->CreateTexture(TextureDesc{});
            const unsigned pixel = (255u << (8 * i)) | 0xff000000u;
            device->UploadTextureData(images[i], &pixel, sizeof(pixel));
        }
    }
    for (auto h : {cs, vs, ps})
        device->DestroyShader(h);
    // Stream two chunks per buffer and reuse the storage after frame rotation.
    const float positions[] = {-1, -1, 3, -1, -1, 3};
    const uint16_t indices[] = {0, 1, 2};
    BufferDesc stream{};
    stream.type = BufferType::Vertex;
    stream.usage = ResourceUsage::VertexBuffer;
    stream.byteSize = sizeof(positions);
    stream.stride = 2 * sizeof(float);
    stream.access = MemoryAccess::CpuWrite;
    stream.lifetime = ResourceLifetimeClass::PerFrameTransient;
    auto vb = device->CreateBuffer(stream);
    stream.type = BufferType::Index;
    stream.usage = ResourceUsage::IndexBuffer;
    stream.byteSize = sizeof(indices);
    stream.stride = sizeof(uint16_t);
    auto ib = device->CreateBuffer(stream);
    if (!vb || !ib)
        return 22;
    BufferDesc params;
    params.byteSize = 512;
    params.type = BufferType::Constant;
    params.access = MemoryAccess::CpuWrite;
    params.usage = ResourceUsage::ConstantBuffer | ResourceUsage::CopySource | ResourceUsage::CopyDest;
    auto cb = device->CreateBuffer(params);
    BufferDesc storage;
    storage.type = BufferType::Structured;
    storage.byteSize = storage.stride = 4;
    storage.usage = ResourceUsage::ShaderResource | ResourceUsage::UnorderedAccess;
    auto data = device->CreateBuffer(storage);
    BufferDesc readDesc{};
    readDesc.byteSize = sizeof(uint32_t);
    readDesc.access = MemoryAccess::CpuRead;
    readDesc.usage = ResourceUsage::CopyDest;
    auto readback = device->CreateBuffer(readDesc);
    if (!readback)
        return 16;
    auto checkReadback = [&](uint32_t expected) {
        const auto* mapped = static_cast<const uint32_t*>(device->MapBuffer(readback));
        if (!mapped)
            return false;
        const bool ok = *mapped == expected;
        device->UnmapBuffer(readback);
        return ok;
    };
    BufferDesc indirect;
    indirect.byteSize = 12;
    indirect.type = BufferType::Raw;
    indirect.usage = ResourceUsage::IndirectArgs;
    auto args = device->CreateBuffer(indirect);
    const uint32_t groups[] = {1, 1, 1};
    if (!cb || !data || !device->UploadBufferData(args, groups, sizeof(groups)))
        return 14;
    for (unsigned frame = 0; frame < 12; ++frame)
    {
        if (frame == 6)
        {
            chain->Resize(512, 288);
            if (chain->GetWidth() != 512 || chain->GetHeight() != 288)
                return 6;
        }
        if (!chain->AcquireForFrame() || !chain->CanRenderFrame())
            return 7;
        ICommandList::RenderPassBeginInfo pass{};
        pass.renderTarget = chain->GetBackbufferRenderTarget(chain->GetCurrentBackbufferIndex());
        pass.clearDepth = false;
        pass.colorClear.color[(frame + 1) % 3] = 1.f;
        if (!pass.renderTarget.IsValid())
            return 8;
        device->BeginFrame();
        cmd->Begin();
        if (!device->UploadBufferData(cb, &frame, sizeof(frame), 256))
            return 15;
        cmd->SetPipeline(cso);
        cmd->SetConstantBufferRange(3, {cb, 256, 16}, ShaderStageMask::Compute);
        cmd->SetUnorderedAccess(0, data, ShaderStageMask::Compute);
        if (frame % 2)
            cmd->DispatchIndirect(args, 0);
        else
            cmd->Dispatch(1, 1, 1);
        // Updating the same CB range must not change the dispatch already recorded.
        const unsigned next = frame + 1;
        if (!device->UploadBufferData(cb, &next, sizeof(next), 256))
            return 20;
        cmd->BeginRenderPass(pass);
        cmd->SetViewport(0, 0, float(chain->GetWidth()), float(chain->GetHeight()));
        cmd->SetPipeline(pso);
        cmd->SetShaderResource(2, data, ShaderStageMask::Fragment);
        if (!device->UploadBufferData(vb, positions, 8) ||
            !device->UploadBufferData(vb, positions + 2, sizeof(positions) - 8, 8) ||
            !device->UploadBufferData(ib, indices, 2) ||
            !device->UploadBufferData(ib, indices + 1, sizeof(indices) - 2, 2))
            return 23;
        cmd->SetVertexBuffer(0, vb);
        cmd->SetIndexBuffer(ib, false);
        if (frame % 2)
            cmd->DrawIndexed(3);
        else
            cmd->Draw(3);
        const auto first = device->GetBackendFrameDiagnostics();
        cmd->Draw(3);
        const auto again = device->GetBackendFrameDiagnostics();
        if (encoder->cacheTables && (first.descriptorSetUpdates != again.descriptorSetUpdates ||
                                     first.descriptorSetBinds != again.descriptorSetBinds))
            return 26;
        if (imagePipeline)
        {
            cmd->SetPipeline(imagePipeline);
            for (unsigned i = 0; i < 2; ++i)
            {
                const auto x = chain->GetWidth() / 2 + i * 32;
                cmd->SetScissor(x, 0, 32, chain->GetHeight());
                cmd->SetShaderResource(0, images[(frame + i + 1) % 3], ShaderStageMask::Fragment);
                cmd->Draw(3);
            }
        }
        const uint16_t degenerate[] = {0, 0, 0};
        if (!device->UploadBufferData(ib, degenerate, sizeof(degenerate)))
            return 24;
        cmd->EndRenderPass();
        cmd->CopyBuffer(readback, 0, data, 0, sizeof(frame));
        cmd->End();
        // Alternate between mapping an in-flight copy and one still being recorded.
        if (frame % 2)
            cmd->Submit();
        const auto beforeMap = encoder->serial;
        if (!checkReadback(frame) || encoder->serial != beforeMap + (frame % 2 == 0 ? 1u : 0u))
            return 17;
        // A completed copy must not submit or wait for unrelated pending work.
        if (!device->UploadBufferData(cb, &frame, sizeof(frame), 0))
            return 18;
        const auto ready = encoder->serial;
        if (!checkReadback(frame) || encoder->serial != ready)
            return 19;
        std::vector<uint8_t> pixels;
        uint32_t width = 0, height = 0;
        if (!device->ReadTexturePixels(chain->GetBackbufferTexture(chain->GetCurrentBackbufferIndex()), pixels, width,
                                       height) ||
            width != chain->GetWidth() || height != chain->GetHeight() || pixels[frame % 3] != 255 ||
            pixels[(frame + 1) % 3] != 0)
            return 11;
        if (imagePipeline)
            for (unsigned i = 0; i < 2; ++i)
                if (pixels[4 * (width / 2 + 5 + i * 32) + (frame + i + 1) % 3] != 255)
                    return 27;
        if (frame == 10)
        {
            cmd->Begin();
            cmd->CopyBuffer(cb, 0, data, 0, sizeof(frame));
            cmd->CopyBuffer(readback, 0, cb, 256, sizeof(frame));
            cmd->End();
            if (!checkReadback(next))
                return 21;
        }
        device->EndFrame();
        chain->Present(false);
        if (chain->NeedsRecreate())
            return 9;
    }
    if (imagePipeline)
    {
        device->DestroyPipeline(imagePipeline);
        for (auto image : images)
            device->DestroyTexture(image);
    }
    device->DestroyPipeline(cso);
    device->DestroyPipeline(pso);
    for (auto b : {cb, data, args, readback, vb, ib})
        device->DestroyBuffer(b);
    device->WaitIdle();
    if (encoder->errors || FAILED(native->GetDeviceRemovedReason()))
        return 10;
    std::printf("ID3D12Device DXIL compute + draw + fenced readback OK, %s, 12 frames, resize 320x240 -> 512x288\n",
                device->GetAdapterInfo().name.c_str());
    cmd.reset();
    chain.reset();
    DestroyWindow(hwnd);
    native.Reset();

    device->Shutdown();
    return 0;
}