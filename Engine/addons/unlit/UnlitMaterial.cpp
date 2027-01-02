#include "UnlitMaterial.hpp"
#include "renderer/MaterialDomain.hpp"
#include "renderer/MaterialGraphBinding.hpp"
#include "renderer/MaterialSystem.hpp"
#include "renderer/runtime/MaterialRuntimeBridge.hpp"
#include "renderer/ShaderBindingModel.hpp"
#include <algorithm>
#include <stdexcept>

namespace engine::renderer::unlit {
namespace {

MaterialParam MakeFloatParam(const char* name, float value)
{
    MaterialParam p{};
    p.name = name;
    p.type = MaterialParam::Type::Float;
    p.value.f[0] = value;
    return p;
}

MaterialParam MakeVec4Param(const char* name, const math::Vec4& value)
{
    MaterialParam p{};
    p.name = name;
    p.type = MaterialParam::Type::Vec4;
    p.value.f[0] = value.x;
    p.value.f[1] = value.y;
    p.value.f[2] = value.z;
    p.value.f[3] = value.w;
    return p;
}

MaterialParam MakeIntParam(const char* name, int32_t value)
{
    MaterialParam p{};
    p.name = name;
    p.type = MaterialParam::Type::Int;
    p.value.i = value;
    return p;
}

MaterialParam MakeTextureParam(const char* name)
{
    MaterialParam p{};
    p.name = name;
    p.type = MaterialParam::Type::Texture;
    return p;
}

MaterialParam MakeSamplerParam(const char* name, uint32_t samplerIdx)
{
    MaterialParam p{};
    p.name = name;
    p.type = MaterialParam::Type::Sampler;
    p.samplerIdx = samplerIdx;
    return p;
}

} // namespace

UnlitMaterial::UnlitMaterial(MaterialSystem& materials, MaterialHandle handle) noexcept
    : m_materials(&materials),
      m_handle(handle)
{
}

UnlitShaderAssetSet UnlitMaterial::DefaultShaderAssetSet() noexcept
{
    return {"quad_unlit.vs.hlsl", "quad_unlit.ps.hlsl", StandardRenderPasses::Opaque()};
}

MaterialDesc UnlitMaterial::BuildDesc(const UnlitMaterialCreateInfo& info)
{
    MaterialDesc desc{};
    desc.name           = info.name;
    desc.materialGraph  = "template://krom/unlit";
    desc.domain         = MaterialDomain::Mesh;
    desc.surface        = MaterialSurfaceType::Unlit;
    desc.renderPolicy.cull.mode      = info.cullMode;
    desc.renderPolicy.castShadows    = info.castShadows;
    desc.renderPolicy.receiveShadows = false;
    desc.renderPolicy.alphaTest      = info.alphaTest;
    desc.renderPolicy.alphaCutoff    = info.alphaCutoff;
    desc.renderPolicy.cull.doubleSided = info.doubleSided;

    MaterialFeatureFlags flags = MaterialFeatureFlags::Unlit;
    if (info.enableBaseColorMap) flags = flags | MaterialFeatureFlags::BaseColorMap;
    if (info.enableEmissiveMap)  flags = flags | MaterialFeatureFlags::EmissiveMap;
    if (info.alphaTest)          flags = flags | MaterialFeatureFlags::AlphaTest;
    if (info.doubleSided)        flags = flags | MaterialFeatureFlags::DoubleSided;
    if (info.instanced)          flags = flags | MaterialFeatureFlags::Instanced;
    desc.features = flags;

    int32_t materialFeatureMask = 0;
    if (info.enableBaseColorMap) materialFeatureMask |= 2;
    if (info.enableEmissiveMap)  materialFeatureMask |= (1 << 11);

    desc.parameters = {
        MakeVec4Param("baseColorFactor",    info.baseColorFactor),
        MakeVec4Param("emissiveFactor",     info.emissiveFactor),
        MakeFloatParam("metallicFactor",    info.metallicFactor),
        MakeFloatParam("roughnessFactor",   info.roughnessFactor),
        MakeFloatParam("occlusionStrength", info.occlusionStrength),
        MakeFloatParam("opacityFactor",     info.opacityFactor),
        MakeFloatParam("alphaCutoff",       info.alphaCutoff),
        MakeIntParam("materialFeatureMask", materialFeatureMask),
        MakeFloatParam("materialModel",     0.0f),
        MakeTextureParam("albedo"),
        MakeTextureParam("emissive"),
        MakeSamplerParam("sLinearWrap", SamplerSlots::LinearWrap),
    };

    for (const MaterialParam& extra : info.extraParameters)
    {
        const auto existing = std::find_if(desc.parameters.begin(), desc.parameters.end(),
            [&](const MaterialParam& p) { return p.name == extra.name; });
        if (existing == desc.parameters.end())
            desc.parameters.push_back(extra);
    }

    desc.textureSlots = {
        { "albedo",   MaterialTextureSemantic::BaseColor },
        { "emissive", MaterialTextureSemantic::Emissive },
    };

    desc.textureBindingOverrides = info.textureBindingOverrides;
    desc.perMaterialReflection = info.perMaterialReflection;

    if (info.materialGraph)
        AddMaterialGraphParameters(desc);

    return desc;
}

namespace {
MaterialRuntimeDesc BuildUnlitRuntimeDesc(const UnlitMaterialCreateInfo& info) noexcept
{
    MaterialRuntimeDesc runtime{};
    runtime.renderPass = info.renderPass;
    runtime.vertexShader = info.vertexShader;
    runtime.fragmentShader = info.fragmentShader;
    runtime.shadowFragmentShader = info.shadowFragmentShader;
    runtime.vertexLayout = info.vertexLayout;
    runtime.colorFormat = info.colorFormat;
    runtime.depthFormat = info.depthFormat;
    runtime.rasterizer.frontFace = info.frontFace;
    return runtime;
}
}

MaterialHandle UnlitMaterial::Register(MaterialSystem& materials,
                                        const UnlitMaterialCreateInfo& info)
{
    return MaterialRuntimeBridge::RegisterMaterial(materials, BuildDesc(info), BuildUnlitRuntimeDesc(info));
}

UnlitMaterial UnlitMaterial::Create(MaterialSystem& materials,
                                     const UnlitMaterialCreateInfo& info) noexcept
{
    return UnlitMaterial(materials, Register(materials, info));
}

bool UnlitMaterial::IsValid() const noexcept
{
    return Instance() != nullptr;
}

MaterialInstance* UnlitMaterial::Instance() const noexcept
{
    return m_materials ? m_materials->GetInstance(m_handle) : nullptr;
}

bool UnlitMaterial::SetBaseColorFactor(const math::Vec4& value) noexcept
{
    if (!IsValid()) return false;
    m_materials->SetVec4(m_handle, "baseColorFactor", value);
    return true;
}

bool UnlitMaterial::SetEmissiveFactor(const math::Vec4& value) noexcept
{
    if (!IsValid()) return false;
    m_materials->SetVec4(m_handle, "emissiveFactor", value);
    return true;
}

bool UnlitMaterial::SetOpacityFactor(float value) noexcept
{
    if (!IsValid()) return false;
    m_materials->SetFloat(m_handle, "opacityFactor", value);
    return true;
}

bool UnlitMaterial::SetAlphaCutoff(float value) noexcept
{
    if (!IsValid()) return false;
    m_materials->SetFloat(m_handle, "alphaCutoff", value);
    return true;
}

bool UnlitMaterial::SetAlbedo(TextureHandle texture) noexcept
{
    return SetTexture("albedo", texture);
}

bool UnlitMaterial::SetEmissive(TextureHandle texture) noexcept
{
    return SetTexture("emissive", texture);
}

MaterialInstance& UnlitMaterial::Raw()
{
    if (MaterialInstance* instance = Instance())
        return *instance;
    throw std::runtime_error("UnlitMaterial::Raw called on invalid material");
}

const MaterialInstance& UnlitMaterial::Raw() const
{
    if (MaterialInstance* instance = Instance())
        return *instance;
    throw std::runtime_error("UnlitMaterial::Raw called on invalid material");
}

bool UnlitMaterial::SetTexture(const char* name, TextureHandle texture) noexcept
{
    if (!IsValid())
        return false;
    // The parameter block follows with the next GetCBData, at the layout index of the name.
    m_materials->SetTexture(m_handle, name, texture);
    return true;
}

} // namespace engine::renderer::unlit
