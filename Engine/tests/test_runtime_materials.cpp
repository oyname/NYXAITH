// Opt-in integration test of the nyx.h material functions (default material,
// materials made in code, .mat files, the per-mesh cache) against the real
// runtime. Start from the repository directory; the DX11 window stays hidden.
#include "nyx.h"
#include "addons/mesh_renderer/MeshRendererComponents.hpp"
#include <cstdio>

namespace {
LPMATERIAL MaterialOf(LPENTITY entity)
{
    const auto* component = Nyx::GetComponent<engine::MaterialComponent>(entity);
    return component ? component->material : NULL_MATERIAL;
}
}

int main()
{
    const auto sourceRoot = std::filesystem::path(__FILE__).parent_path().parent_path();
    Nyx::SetAssetRoot(sourceRoot / "../Examples/projects/DemoProject/Assets");
    Nyx::GraphicsConfig config{};
    config.backend = Nyx::Renderer::DX11;
    config.visible = false;
    config.audioDevice = false;
    config.width = 64;
    config.height = 64;
    if (!Nyx::Graphics(config))
        return 2;

    int failures = 0;
    const auto check = [&](bool ok, const char* message) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
        if (!ok) ++failures;
    };

    Nyx::CreateCamera("Camera", {0.0f, 0.0f, 5.0f});
    Nyx::CreateDirectionalLight();

    const Nyx::MeshVertex vertices[3] = {
        {{-1.f, -1.f, 0.f}, {0.f, 0.f, 0.f}, {0.f, 0.f}},
        {{1.f, -1.f, 0.f}, {0.f, 0.f, 0.f}, {1.f, 0.f}},
        {{0.f, 1.f, 0.f}, {0.f, 0.f, 0.f}, {0.5f, 1.f}},
    };
    Nyx::MeshData meshData{};
    meshData.vertices = vertices;
    meshData.vertexCount = 3u;
    const LPMESH mesh = Nyx::CreateMeshAsset(meshData);
    check(mesh.IsValid(), "procedural mesh asset");

    // Default material: assigned by SetMesh, one per mesh.
    const LPENTITY first = Nyx::CreateEntity("First");
    const LPENTITY second = Nyx::CreateEntity("Second");
    check(Nyx::SetMesh(first, mesh) && Nyx::SetMesh(second, mesh), "two entities share the mesh");
    const LPMATERIAL defaultMaterial = MaterialOf(first);
    check(defaultMaterial.IsValid(), "SetMesh assigns the default material");
    check(MaterialOf(second) == defaultMaterial, "the default material is cached per mesh");

    // Lit material made in code: realized once per material and mesh.
    const LPMATERIAL lit = Nyx::CreateLitMaterial(nullptr, {1.f, 0.f, 0.f, 1.f});
    check(lit.IsValid(), "CreateLitMaterial");
    check(Nyx::SetMaterial(first, lit) && Nyx::SetMaterial(second, lit), "SetMaterial with a code material");
    const LPMATERIAL litRuntime = MaterialOf(first);
    check(litRuntime.IsValid() && litRuntime != defaultMaterial, "the code material replaces the default");
    check(MaterialOf(second) == litRuntime, "the runtime material is cached per material and mesh");
    check(!Nyx::SetMaterial(first, NULL_MATERIAL), "SetMaterial rejects a null material");

    // PBR made in code.
    Nyx::PBR pbr{};
    pbr.color = Nyx::Color(0.2f, 0.4f, 0.8f);
    pbr.roughness = 0.3f;
    check(Nyx::SetPBR(first, pbr, false), "SetPBR");
    const LPMATERIAL pbrRuntime = MaterialOf(first);
    check(pbrRuntime.IsValid() && pbrRuntime != litRuntime, "SetPBR assigns a new runtime material");

    // .mat files: pbr-lit and custom shader.
    const LPMATERIAL blockAsset = Nyx::LoadMaterial("Materials/Block.mat");
    check(blockAsset.IsValid(), "LoadMaterial pbr-lit");
    check(Nyx::SetMaterial(first, blockAsset) && MaterialOf(first).IsValid() && MaterialOf(first) != pbrRuntime,
          "SetMaterial with a pbr-lit .mat");
    const LPMATERIAL customAsset = Nyx::LoadMaterial("Materials/animated_color.mat");
    check(customAsset.IsValid(), "LoadMaterial custom");
    check(Nyx::SetMaterial(second, customAsset) && MaterialOf(second).IsValid() && MaterialOf(second) != litRuntime,
          "SetMaterial with a custom-shader .mat");

    // Textures.
    const LPTEXTURE texture = Nyx::LoadTexture("Textures/albedo.png");
    check(texture.IsValid(), "LoadTexture");
    check(Nyx::CreateTextureMaterial(texture).IsValid(), "CreateTextureMaterial from a loaded texture");
    check(!Nyx::CreateTextureMaterial(NULL_TEXTURE).IsValid(), "CreateTextureMaterial rejects an unknown texture");
    const LPENTITY third = Nyx::CreateMeshEntity(meshData);
    check(third.IsValid() && MaterialOf(third).IsValid(), "CreateMeshEntity brings a material");
    const LPMATERIAL beforeTexture = MaterialOf(third);
    check(Nyx::SetTexture(third, "Textures/albedo.png") && MaterialOf(third).IsValid() &&
          MaterialOf(third) != beforeTexture, "SetTexture assigns a textured material");

    // The materials have to survive real frames.
    int frame = 0;
    const int runResult = Nyx::Run([&](float) {
        if (++frame == 3)
            Nyx::Quit();
    });
    check(runResult == 0 && frame == 3, "three frames render with these materials");

    Nyx::Shutdown();
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
