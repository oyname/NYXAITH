// Opt-in integration test of the engine setup inside Nyx::Graphics(): the
// component registration, the render features chosen by GraphicsConfig
// (GTAO, contact shadows, GI, Forward+) and the tonemap material. Two modes:
//   krom_engine_setup_tests            features off; Graphics() again after Shutdown()
//   krom_engine_setup_tests on         features on (Forward+)
//   krom_engine_setup_tests noassets   Graphics() without an asset root
// Append vulkan after the mode to run with Vulkan instead of DX11. The checks
// document the current behaviour of the wrapper, oddities included (marked
// "current behaviour").
#include "nyx.h"
#include "addons/animation/AnimationComponents.hpp"
#include "addons/camera/CameraComponents.hpp"
#include "addons/lighting/LightingComponents.hpp"
#include "addons/mesh_renderer/MeshRendererComponents.hpp"
#include "addons/postprocess/PostProcessVolumeComponent.hpp"
#include "addons/probes/ProbeComponents.hpp"
#include "addons/script/ScriptList.hpp"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace {

int g_failures = 0;
int g_backend = Nyx::Renderer::DX11;
void Check(bool ok, const char* message)
{
    std::printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
    if (!ok) ++g_failures;
}

Nyx::GraphicsConfig HiddenConfig()
{
    Nyx::GraphicsConfig config{};
    config.backend = g_backend;
    config.visible = false;
    config.audioDevice = false;
    config.width = 64;
    config.height = 64;
    return config;
}

// A lit triangle, a camera and a sun; renders the given number of frames.
bool RenderFrames(int frames)
{
    const LPENTITY mesh = Nyx::CreateMesh("Triangle");
    LPSURFACE surface = Nyx::CreateSurface(mesh);
    const int a = Nyx::AddVertex(surface, -1.0f, 0.0f, 0.0f);
    const int b = Nyx::AddVertex(surface, 1.0f, 0.0f, 0.0f);
    const int c = Nyx::AddVertex(surface, 0.0f, 1.5f, 0.0f);
    (void)Nyx::AddTriangle(surface, a, b, c);
    (void)Nyx::SetMaterial(mesh, Nyx::CreateLitMaterial(nullptr, {0.8f, 0.5f, 0.2f, 1.0f}, 0.5f, 0.0f));
    const LPENTITY camera = Nyx::CreateCamera("Camera", {0.0f, 1.0f, 5.0f});
    Nyx::LookAt(camera, engine::math::Vec3{0.0f, 0.5f, 0.0f});
    Nyx::CreateDirectionalLight();
    int frame = 0;
    const int result = Nyx::Run([&](float) {
        if (++frame >= frames)
            Nyx::Quit();
    });
    return result == 0 && frame == frames;
}

void CheckComponents(const char* label)
{
    const auto& registry = Nyx::GetComponentRegistry();
    std::printf("INFO: %s: %zu registered component types\n", label, registry.Count());
    Check(registry.Get<engine::NameComponent>() && registry.Get<engine::TransformComponent>() &&
          registry.Get<engine::MeshComponent>() && registry.Get<engine::CameraComponent>() &&
          registry.Get<engine::LightComponent>() && registry.Get<engine::AnimationPlayerComponent>() &&
          registry.Get<engine::script::ScriptList>() && registry.Get<engine::ReflectionProbeComponent>() &&
          registry.Get<engine::PostProcessVolumeComponent>(),
          "core, mesh, camera, light, animation, script, probe and post-process components are registered");
}

int RunFeatureMode(const std::filesystem::path& sourceRoot)
{
    Nyx::SetAssetRoot(sourceRoot / "../Examples/projects/DemoProject/Assets");
    Check(Nyx::GetComponentRegistry().Count() == 0u, "no components registered before Graphics");

    // --- Features off ---------------------------------------------------------------
    Nyx::GraphicsConfig off = HiddenConfig();
    off.enableGtao = false;
    off.enableContactShadows = false;
    off.enableGlobalIllumination = false;
    off.enableForwardPlus = false;
    Check(Nyx::Graphics(off), "Graphics with GTAO, contact shadows, GI and Forward+ off");
    CheckComponents("off");
    const size_t componentCount = Nyx::GetComponentRegistry().Count();
    Nyx::SetGtaoEnabled(true);
    Nyx::SetContactShadowsEnabled(true);
    Nyx::SetGlobalIlluminationEnabled(true);
    Check(!Nyx::GetGtaoEnabled() && !Nyx::GetContactShadowsEnabled() && !Nyx::GetGlobalIlluminationEnabled(),
          "without their features GTAO, contact shadows and GI cannot be switched on");
    Nyx::SetSsrEnabled(false);
    const bool ssrOff = !Nyx::GetSsrEnabled();
    Nyx::SetSsrEnabled(true);
#ifdef KROM_NO_SSR
    Check(ssrOff && !Nyx::GetSsrEnabled(), "SSR stays off when omitted from the build");
#else
    Check(ssrOff && Nyx::GetSsrEnabled(), "SSR is registered and can be switched");
#endif
    Nyx::SetReflectionProbesEnabled(true);
    Check(Nyx::GetMsaa() >= 1u, "MSAA readable");
    Check(RenderFrames(4), "four frames render with the features off (tonemap material present)");
    Nyx::Shutdown();

    // Graphics() after Shutdown(): the render system keeps its features, so the
    // second registration fails.
    Nyx::GraphicsConfig again = HiddenConfig();
    Check(!Nyx::Graphics(again),
          "Graphics again after Shutdown fails (features registered twice, current behaviour)");
    Check(Nyx::GetComponentRegistry().Count() == componentCount,
          "components are not registered twice after Shutdown");
    Nyx::Shutdown();
    return 0;
}

int RunFeaturesOnMode(const std::filesystem::path& sourceRoot)
{
    Nyx::SetAssetRoot(sourceRoot / "../Examples/projects/DemoProject/Assets");
    Nyx::GraphicsConfig on = HiddenConfig();
    on.enableGtao = true;
    on.enableContactShadows = true;
    on.enableGlobalIllumination = true;
    on.enableForwardPlus = true;
    Check(Nyx::Graphics(on), "Graphics with GTAO, contact shadows, GI and Forward+ on");
    CheckComponents("on");
    Nyx::SetGtaoEnabled(true);
    Nyx::SetContactShadowsEnabled(true);
    Nyx::SetGlobalIlluminationEnabled(true);
#ifdef KROM_NO_GTAO
    Check(!Nyx::GetGtaoEnabled(), "GTAO omitted");
#else
    Check(Nyx::GetGtaoEnabled(), "GTAO on");
#endif
#ifdef KROM_NO_CONTACT_SHADOWS
    Check(!Nyx::GetContactShadowsEnabled(), "contact shadows omitted");
#else
    Check(Nyx::GetContactShadowsEnabled(), "contact shadows on");
#endif
#ifdef KROM_NO_SURFACE_CACHE
    Check(!Nyx::GetGlobalIlluminationEnabled(), "GI omitted");
#else
    Check(Nyx::GetGlobalIlluminationEnabled(), "GI on");
#endif
    Nyx::SetGtaoEnabled(false);
    Nyx::SetContactShadowsEnabled(false);
    Nyx::SetGlobalIlluminationEnabled(false);
    Check(!Nyx::GetGtaoEnabled() && !Nyx::GetContactShadowsEnabled() && !Nyx::GetGlobalIlluminationEnabled(),
          "and off again");
    Nyx::SetGtaoEnabled(true);
    Nyx::SetContactShadowsEnabled(true);
    Nyx::SetGlobalIlluminationEnabled(true);
    Check(RenderFrames(4), "four frames render with all features on (Forward+)");
    Nyx::Shutdown();
    return 0;
}

int RunNoAssetsMode()
{
    Nyx::GraphicsConfig config = HiddenConfig();
    Check(Nyx::GetAssetRoot().empty(), "no asset root set");
    Check(Nyx::Graphics(config), "Graphics without an asset root succeeds (tonemap material skipped)");
    CheckComponents("noassets");
    Check(RenderFrames(3), "three frames render without an asset root");
    Nyx::Shutdown();
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    const auto sourceRoot = std::filesystem::path(__FILE__).parent_path().parent_path();
    if (argc > 2 && std::strcmp(argv[2], "vulkan") == 0)
        g_backend = Nyx::Renderer::Vulkan;
    const char* mode = argc > 1 ? argv[1] : "";
    const int result = std::strcmp(mode, "noassets") == 0 ? RunNoAssetsMode()
                     : std::strcmp(mode, "on") == 0       ? RunFeaturesOnMode(sourceRoot)
                                                          : RunFeatureMode(sourceRoot);
    std::printf("%d failure(s)\n", g_failures);
    return result != 0 ? result : (g_failures == 0 ? 0 : 1);
}
