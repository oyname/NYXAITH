#include "DX12Device.hpp"
#include "DxilReflection.hpp"
#include <bit>

namespace engine::renderer::dx12
{
static UINT Stage(ShaderStageMask mask)
{
    return std::countr_zero(UINT(mask));
}

ShaderHandle DX12Device::CreateShaderFromSource(const std::string& src, ShaderStageMask stage, const std::string& entry,
                                                const std::string& name)
{
    static constexpr LPCWSTR profiles[] = {L"vs_6_0", L"ps_6_0", L"cs_6_0", L"gs_6_0", L"hs_6_0", L"ds_6_0"};
    if (Stage(stage) >= std::size(profiles))
        return {};
    auto compiler = dxil::Create<IDxcCompiler3>(CLSID_DxcCompiler);
    if (!compiler)
    {
        Debug::LogError("DX12 needs dxcompiler.dll beside dxc.exe");
        return {};
    }
    DxcBuffer source{src.data(), src.size(), DXC_CP_UTF8};
    std::wstring function(entry.begin(), entry.end());
    LPCWSTR args[] = {
        L"-T", profiles[Stage(stage)], L"-E", function.empty() ? L"main" : function.c_str(), L"-HV", L"2021", L"-O3"};
    ComPtr<IDxcResult> result;
    if (!Check(compiler->Compile(&source, args, UINT(std::size(args)), nullptr, IID_PPV_ARGS(&result)), "DXC"))
        return {};
    HRESULT hr = E_FAIL;
    result->GetStatus(&hr);
    if (FAILED(hr))
    {
        ComPtr<IDxcBlobUtf8> log;
        result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&log), nullptr);
        Debug::LogError("DX12 shader %s: %s", name.c_str(), log ? log->GetStringPointer() : "compile failed");
        return {};
    }
    ComPtr<IDxcBlob> blob;
    if (FAILED(result->GetResult(&blob)))
        return {};
    return CreateShaderFromBytecode(blob->GetBufferPointer(), blob->GetBufferSize(), stage, name);
}

ShaderHandle DX12Device::CreateShaderFromBytecode(const void* bytes, size_t size, ShaderStageMask stage,
                                                  const std::string& name)
{
    auto reflection = dxil::Reflect(bytes, size);
    D3D12_SHADER_DESC d{};
    if (!reflection || FAILED(reflection->GetDesc(&d)) || Stage(stage) >= 6)
    {
        Debug::LogError("DX12 cannot reflect DXIL %s", name.c_str());
        return {};
    }
    auto shader = std::make_shared<Shader>();
    shader->stage = stage;
    shader->code.assign(static_cast<const BYTE*>(bytes), static_cast<const BYTE*>(bytes) + size);
    bool imageArray = false, imageSelector = false;
    for (UINT i = 0; i < d.BoundResources; ++i)
    {
        D3D12_SHADER_INPUT_BIND_DESC b{};
        if (FAILED(reflection->GetResourceBindingDesc(i, &b)))
            return {};
        D3D12_DESCRIPTOR_RANGE_TYPE kind;
        switch (b.Type)
        {
        case D3D_SIT_CBUFFER:
            kind = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
            break;
        case D3D_SIT_TEXTURE:
        case D3D_SIT_TBUFFER:
        case D3D_SIT_STRUCTURED:
        case D3D_SIT_BYTEADDRESS:
            kind = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            break;
        case D3D_SIT_SAMPLER:
            kind = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
            break;
        default:
            kind = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
            break;
        }
        // Space 1 is reserved for the indexed texture table and a one-word selector.
        if (indexedImages && stage == ShaderStageMask::Fragment && b.Space == 1 && b.BindPoint == 0)
        {
            if (b.Type == D3D_SIT_TEXTURE && b.Dimension == D3D_SRV_DIMENSION_TEXTURE2D &&
                b.BindCount == indexedTextureCount)
            {
                imageArray = true;
                continue;
            }
            if (b.Type == D3D_SIT_CBUFFER && std::string_view(b.Name) == "KromImageSelector")
            {
                imageSelector = true;
                continue;
            }
        }
        if (b.Space || !b.BindCount || b.BindPoint >= 128 || b.BindCount > 128 - b.BindPoint)
        {
            Debug::LogError("DX12 unsupported register range %s, %s", name.c_str(), b.Name);
            return {};
        }
        for (UINT j = 0; j < b.BindCount; ++j)
            shader->bindings.push_back({kind, b.BindPoint + j, b.Dimension, b.Type});
    }
    std::lock_guard lock(shaderLock);
    if (imageArray != imageSelector)
        return {};
    shader->indexedImages = imageArray;
    return shaders.Add(std::move(shader));
}
void DX12Device::DestroyShader(ShaderHandle h)
{
    std::lock_guard lock(shaderLock);
    shaders.Remove(h);
}

bool Pipeline::Init(ID3D12Device* device)
{
    const D3D12_SHADER_VISIBILITY visibility[] = {D3D12_SHADER_VISIBILITY_VERTEX, D3D12_SHADER_VISIBILITY_PIXEL,
                                                  D3D12_SHADER_VISIBILITY_ALL,    D3D12_SHADER_VISIBILITY_GEOMETRY,
                                                  D3D12_SHADER_VISIBILITY_HULL,   D3D12_SHADER_VISIBILITY_DOMAIN};
    // Pack only used registers. Separate stage tables allow e.g. VS t0 and PS t0
    // to refer to different resources. Samplers live in an immutable shared heap.
    for (UINT i = 0; i < shaders.size(); ++i)
    {
        if (!shaders[i])
            continue;
        Table resources{i, {}}, constants{i, {}};
        for (auto& b : shaders[i]->bindings)
        {
            if (b.type == D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER)
                tables.push_back({i, {b}});
            else if (b.type == D3D12_DESCRIPTOR_RANGE_TYPE_CBV)
                constants.bindings.push_back(b);
            else
                resources.bindings.push_back(b);
        }
        // Per-object constants change more often than texture sets.
        if (!constants.bindings.empty())
            tables.push_back(std::move(constants));
        if (!resources.bindings.empty())
            tables.push_back(std::move(resources));
    }
    std::vector<std::vector<D3D12_DESCRIPTOR_RANGE>> ranges(tables.size());
    std::vector<D3D12_ROOT_PARAMETER> params(tables.size());
    for (size_t i = 0; i < tables.size(); ++i)
    {
        tables[i].keys.resize(tables[i].bindings.size());
        for (auto& b : tables[i].bindings)
        {
            auto& rs = ranges[i];
            if (!rs.empty() && rs.back().RangeType == b.type &&
                rs.back().BaseShaderRegister + rs.back().NumDescriptors == b.slot)
                ++rs.back().NumDescriptors;
            else
                rs.push_back({b.type, 1, b.slot, 0, D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND});
        }
        params[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[i].ShaderVisibility = visibility[tables[i].stage];
        params[i].DescriptorTable = {UINT(ranges[i].size()), ranges[i].data()};
    }
    D3D12_DESCRIPTOR_RANGE images{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, indexedTextureCount, 0, 1, 0};
    if (shaders[1] && shaders[1]->indexedImages)
    {
        D3D12_ROOT_PARAMETER table{};
        table.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        table.DescriptorTable = {1, &images};
        table.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params.push_back(table);
        D3D12_ROOT_PARAMETER index{};
        index.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        index.Constants = {0, 1, 1};
        index.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        params.push_back(index);
    }
    D3D12_ROOT_SIGNATURE_DESC rd{UINT(params.size()), params.data(), 0, nullptr,
                                 D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
    ComPtr<ID3DBlob> blob, error;
    if (!Check(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "root signature"))
    {
        if (error)
            Debug::LogError("%s", static_cast<const char*>(error->GetBufferPointer()));
        return false;
    }
    return Check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)),
                 "root signature");
}

PipelineHandle DX12Device::CreatePipeline(const PipelineDesc& desc)
{
    Pipeline p;
    p.desc = desc;
    std::lock_guard lock(shaderLock);
    for (auto& s : desc.shaderStages)
    {
        auto* shader = shaders.Get(s.handle);
        if (!shader || (*shader)->stage != s.stage)
            return {};
        p.shaders[Stage(s.stage)] = *shader;
    }
    if ((!p.shaders[0] && !p.shaders[2]) || !p.Init(native.Get()))
        return {};
    if (p.shaders[2] && !p.Resolve(native.Get(), {}))
        return {};
    return pipelines.Add(std::move(p));
}
void DX12Device::DestroyPipeline(PipelineHandle h)
{
    std::lock_guard lock(shaderLock);
    if (auto* p = pipelines.Get(h))
    {
        Current().retired.push_back(p->root);
        for (auto& [key, state] : p->states)
            Current().retired.push_back(state);
        pipelines.Remove(h);
    }
}

static D3D12_BLEND Blend(BlendFactor f)
{
    constexpr D3D12_BLEND values[] = {D3D12_BLEND_ZERO,          D3D12_BLEND_ONE,           D3D12_BLEND_SRC_COLOR,
                                      D3D12_BLEND_INV_SRC_COLOR, D3D12_BLEND_DEST_COLOR,    D3D12_BLEND_INV_DEST_COLOR,
                                      D3D12_BLEND_SRC_ALPHA,     D3D12_BLEND_INV_SRC_ALPHA, D3D12_BLEND_DEST_ALPHA,
                                      D3D12_BLEND_INV_DEST_ALPHA};
    return values[UINT(f)];
}

ID3D12PipelineState* Pipeline::Resolve(ID3D12Device* dev, const Layout& key)
{
    auto [it, fresh] = states.try_emplace(key);
    auto& pso = it->second;
    if (!fresh)
        return pso.Get();
    auto bytecode = [&](UINT i) {
        return shaders[i] ? D3D12_SHADER_BYTECODE{shaders[i]->code.data(), shaders[i]->code.size()}
                          : D3D12_SHADER_BYTECODE{};
    };
    if (shaders[2])
    {
        D3D12_COMPUTE_PIPELINE_STATE_DESC cs{};
        cs.pRootSignature = root.Get();
        cs.CS = bytecode(2);
        Check(dev->CreateComputePipelineState(&cs, IID_PPV_ARGS(&pso)), desc.debugName.c_str());
        return pso.Get();
    }
    D3D12_GRAPHICS_PIPELINE_STATE_DESC g{};
    g.pRootSignature = root.Get();
    g.VS = bytecode(0);
    g.PS = bytecode(1);
    g.GS = bytecode(3);
    g.HS = bytecode(4);
    g.DS = bytecode(5);
    constexpr const char* names[] = {"POSITION", "NORMAL", "TANGENT",     "BITANGENT",   "TEXCOORD",
                                     "TEXCOORD", "COLOR",  "BLENDWEIGHT", "BLENDINDICES"};
    std::vector<D3D12_INPUT_ELEMENT_DESC> inputs;
    for (const auto& a : desc.vertexLayout.attributes)
    {
        bool instanced = false;
        for (auto& b : desc.vertexLayout.bindings)
            if (b.binding == a.binding)
                instanced = b.inputRate == VertexInputRate::PerInstance;
        inputs.push_back(
            {names[UINT(a.semantic)], a.semantic == VertexSemantic::TexCoord1 ? 1u : 0u, FormatOf(a.format), a.binding,
             a.offset,
             instanced ? D3D12_INPUT_CLASSIFICATION_PER_INSTANCE_DATA : D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
             instanced ? 1u : 0u});
    }
    g.InputLayout = {inputs.data(), UINT(inputs.size())};
    g.PrimitiveTopologyType =
        desc.topology == PrimitiveTopology::PointList ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT
        : desc.topology == PrimitiveTopology::LineList || desc.topology == PrimitiveTopology::LineStrip
            ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE
            : D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    g.SampleMask = UINT_MAX;
    g.SampleDesc.Count = std::max(1u, key[5]);
    const auto& r = desc.rasterizer;
    auto& rs = g.RasterizerState;
    rs.FillMode = r.fillMode == FillMode::Wireframe ? D3D12_FILL_MODE_WIREFRAME : D3D12_FILL_MODE_SOLID;
    rs.CullMode = D3D12_CULL_MODE(UINT(r.cullMode) + 1);
    rs.FrontCounterClockwise = r.frontFace == WindingOrder::CCW;
    rs.DepthBias = INT(r.depthBias);
    rs.SlopeScaledDepthBias = r.slopeScaledBias;
    rs.DepthBiasClamp = r.depthBiasClamp;
    rs.DepthClipEnable = r.depthClip;
    rs.MultisampleEnable = g.SampleDesc.Count > 1;
    g.DSVFormat = DXGI_FORMAT(key[4]);
    const auto& ds = desc.depthStencil;
    auto& depth = g.DepthStencilState;
    depth.DepthEnable = key[4] && ds.depthEnable;
    depth.DepthWriteMask = ds.depthWrite && !key[6] ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc = D3D12_COMPARISON_FUNC(UINT(EffectiveDepthFunc(ds)) + 1);
    depth.StencilEnable = ds.stencilEnable && key[4];
    depth.StencilReadMask = depth.StencilWriteMask = 255;
    depth.FrontFace = depth.BackFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
                                        D3D12_COMPARISON_FUNC_ALWAYS};
    g.BlendState.IndependentBlendEnable = TRUE;
    for (UINT i = 0; i < 4 && key[i]; ++i)
    {
        g.RTVFormats[g.NumRenderTargets++] = DXGI_FORMAT(key[i]);
        auto& dst = g.BlendState.RenderTarget[i];
        const auto& b = desc.blendStates[i];
        dst.BlendEnable = i == 0 && b.blendEnable;
        dst.SrcBlend = Blend(b.srcBlend);
        dst.DestBlend = Blend(b.dstBlend);
        dst.SrcBlendAlpha = Blend(b.srcBlendAlpha);
        dst.DestBlendAlpha = Blend(b.dstBlendAlpha);
        dst.BlendOp = D3D12_BLEND_OP(UINT(b.blendOp) + 1);
        dst.BlendOpAlpha = D3D12_BLEND_OP(UINT(b.blendOpAlpha) + 1);
        dst.LogicOp = D3D12_LOGIC_OP_NOOP;
        dst.RenderTargetWriteMask = i ? desc.extraColorWriteMask : b.writeMask;
    }
    Check(dev->CreateGraphicsPipelineState(&g, IID_PPV_ARGS(&pso)), desc.debugName.c_str());
    return pso.Get();
}
} // namespace engine::renderer::dx12