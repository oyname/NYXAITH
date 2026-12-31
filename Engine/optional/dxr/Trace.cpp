#include "Trace.hpp"
#include "RayLibrary.hpp"
#include <array>
namespace engine::offline::gpu {
D3D12_RAYTRACING_TIER tier(ID3D12Device* device) {
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 caps{};
    return device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5,&caps,sizeof(caps)))
        ? caps.RaytracingTier : D3D12_RAYTRACING_TIER_NOT_SUPPORTED;
}

Image render(ID3D12Device* base, const std::vector<Vec3>& vertices, Camera camera, unsigned w, unsigned h) {
    if (tier(base) < D3D12_RAYTRACING_TIER_1_0) throw std::runtime_error("DXR nicht verfügbar");
    if (vertices.empty() || vertices.size()%3 || vertices.size()>3000000 || !w || !h || w>4096 || h>4096)
        throw std::invalid_argument("Geometrie oder Bildgröße ungültig");
    static_assert(sizeof(Vec3)==12);
    ComPtr<ID3D12Device5> device;
    check(base->QueryInterface(IID_PPV_ARGS(&device)), "ID3D12Device5");
    Job job(base);
    ComPtr<ID3D12GraphicsCommandList4> cmd;
    check(job.cmd.As(&cmd), "DXR commands");
    auto mesh = job.upload(vertices.data(),vertices.size()*sizeof(Vec3));
    D3D12_RAYTRACING_GEOMETRY_DESC geo{};
    geo.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    geo.Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    geo.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    geo.Triangles.VertexCount = UINT(vertices.size());
    geo.Triangles.VertexBuffer = {mesh->GetGPUVirtualAddress(),sizeof(Vec3)};
    struct AS { Resource buffer, scratch; };
    auto build = [&](D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs) {
        inputs.NumDescs = 1;
        inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
        inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_BUILD;
        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes{};
        device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs,&sizes);
        if (!sizes.ResultDataMaxSizeInBytes || !sizes.ScratchDataSizeInBytes)
            throw std::runtime_error("Leere DXR-Struktur");
        AS data;
        data.buffer = job.buffer(sizes.ResultDataMaxSizeInBytes,D3D12_HEAP_TYPE_DEFAULT,
                                 D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
        data.scratch = job.buffer(sizes.ScratchDataSizeInBytes,D3D12_HEAP_TYPE_DEFAULT,
                                  D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc{};
        desc.Inputs = inputs;
        desc.ScratchAccelerationStructureData = data.scratch->GetGPUVirtualAddress();
        desc.DestAccelerationStructureData = data.buffer->GetGPUVirtualAddress();
        cmd->BuildRaytracingAccelerationStructure(&desc,0,nullptr);
        job.barrier(data.buffer.Get());
        return data;
    };
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS bottom{};
    bottom.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    bottom.pGeometryDescs = &geo;
    auto blas = build(bottom);
    D3D12_RAYTRACING_INSTANCE_DESC instance{};
    for (unsigned i=0; i<3; ++i) instance.Transform[i][i] = 1;
    instance.InstanceMask = 255;
    instance.AccelerationStructure = blas.buffer->GetGPUVirtualAddress();
    auto instances = job.upload(&instance,sizeof(instance));
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top{};
    top.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    top.InstanceDescs = instances->GetGPUVirtualAddress();
    auto tlas = build(top);

    D3D12_ROOT_PARAMETER params[4]{};
    params[0].ParameterType = params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    params[1].Descriptor.ShaderRegister = 1;
    params[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    params[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[3].Constants.Num32BitValues = 16;
    auto root = job.root(params,4);
    D3D12_GLOBAL_ROOT_SIGNATURE global{root.Get()};
    D3D12_DXIL_LIBRARY_DESC lib{};
    lib.DXILLibrary = {rayLibrary,sizeof(rayLibrary)};
    D3D12_HIT_GROUP_DESC hit{};
    hit.HitGroupExport = L"Triangle";
    hit.ClosestHitShaderImport = L"Closest";
    hit.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;
    D3D12_RAYTRACING_SHADER_CONFIG config{16,8};
    D3D12_RAYTRACING_PIPELINE_CONFIG depth{1};
    D3D12_STATE_SUBOBJECT parts[] = {
        {D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &global},
        {D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &lib},
        {D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &hit},
        {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &config},
        {D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &depth}};
    D3D12_STATE_OBJECT_DESC desc{D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE, UINT(std::size(parts)), parts};
    ComPtr<ID3D12StateObject> pipeline;
    check(device->CreateStateObject(&desc,IID_PPV_ARGS(&pipeline)), "DXR state");
    ComPtr<ID3D12StateObjectProperties> properties;
    check(pipeline.As(&properties), "DXR properties");
    std::array<unsigned char,192> table{};
    size_t offset{};
    for (auto name : {L"Primary",L"Miss",L"Triangle"}) {
        const auto id = properties->GetShaderIdentifier(name);
        if (!id) throw std::runtime_error("DXR-Shader fehlt");
        std::memcpy(table.data()+offset,id,D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
        offset += D3D12_RAYTRACING_SHADER_TABLE_BYTE_ALIGNMENT;
    }
    auto shaderTable = job.upload(table.data(),table.size());
    auto address = shaderTable->GetGPUVirtualAddress();
    Image image{w,h,std::vector<float>(size_t(w)*h*3)};
    size_t bytes = image.rgb.size()*sizeof(float);
    auto output = job.buffer(bytes,D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    struct View { Vec3 eye; float nearZ; Vec3 direction; float farZ; Vec3 right; float a; Vec3 up; float b; };
    const View view{camera.origin,camera.nearPlane,camera.forward,camera.farPlane,camera.right,0,camera.up,0};
    static_assert(sizeof(view)==64);
    cmd->SetComputeRootSignature(root.Get());
    cmd->SetPipelineState1(pipeline.Get());
    cmd->SetComputeRootShaderResourceView(0,tlas.buffer->GetGPUVirtualAddress());
    cmd->SetComputeRootShaderResourceView(1,mesh->GetGPUVirtualAddress());
    cmd->SetComputeRootUnorderedAccessView(2,output->GetGPUVirtualAddress());
    cmd->SetComputeRoot32BitConstants(3,16,&view,0);
    D3D12_DISPATCH_RAYS_DESC rays{};
    rays.RayGenerationShaderRecord = {address,32};
    rays.MissShaderTable = {address+64,32,32};
    rays.HitGroupTable = {address+128,32,32};
    rays.Width = w; rays.Height = h; rays.Depth = 1;
    cmd->DispatchRays(&rays);
    job.read(output.Get(),image.rgb.data(),bytes);
    if (!image.valid()) throw std::runtime_error("DXR-Ergebnis ungültig");
    return image;
}
}
