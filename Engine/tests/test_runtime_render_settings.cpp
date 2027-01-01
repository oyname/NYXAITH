// Opt-in integration test of the nyx.h render options: first the module behind
// them (KromRenderSettings) without a device, then the nyx.h functions against
// the real runtime. Start from the repository directory; the DX11 window stays hidden.
#include "nyx.h"
#include "KromRenderSettings.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

int main()
{
    namespace fwd = engine::renderer::addons::forward;
    using engine::RenderQualityLevel;
    using Nyx::internal::RenderSettingsState;

    int failures = 0;
    const auto check = [&](bool ok, const char* message) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
        if (!ok) ++failures;
    };

    // The player's level goes to a scratch folder, not to %LOCALAPPDATA%.
    const std::filesystem::path settingsDir =
        std::filesystem::temp_directory_path() / "krom_render_settings_test";
    std::error_code ec;
    std::filesystem::remove_all(settingsDir, ec);
    std::filesystem::create_directories(settingsDir, ec);
    _putenv_s("KROM_USER_SETTINGS_DIR", settingsDir.string().c_str());
    const std::filesystem::path settingsFile = settingsDir / "user-settings.json";

    // --- Module without a device: the add-on resources stay null ----------------
    {
        RenderSettingsState render;
        check(Nyx::internal::GetMsaa(render) == 1u, "MSAA starts off");
        Nyx::internal::SetMsaa(render, 3u);
        check(Nyx::internal::GetMsaa(render) == 2u, "MSAA 3 is rounded down to 2");

        Nyx::internal::SetGtaoEnabled(render, true);
        Nyx::internal::SetSsrEnabled(render, true);
        Nyx::internal::SetContactShadowsEnabled(render, true);
        Nyx::internal::SetSpecularOcclusion(render, true);
        Nyx::internal::SetGlobalIlluminationEnabled(render, true);
        check(!Nyx::internal::GetGtaoEnabled(render) && !Nyx::internal::GetSsrEnabled(render) &&
              !Nyx::internal::GetContactShadowsEnabled(render) && !Nyx::internal::GetSpecularOcclusion(render) &&
              !Nyx::internal::GetGlobalIlluminationEnabled(render),
              "add-on switches stay off without their add-ons");

        uint32_t sun = 0u, local = 0u;
        uint8_t filter = 0u;
        Nyx::internal::SetShadowQuality(render, 3000u, 10u, 99u);
        Nyx::internal::GetShadowQuality(render, sun, local, filter);
        check(sun == 2048u && local == 256u && filter == engine::kMaxShadowQualityFilter,
              "shadow quality is clamped");

        Nyx::internal::SetTonemapping(render, fwd::TonemapOperator::AcesFitted, 100.0f);
        const fwd::TonemapSettings tonemap = Nyx::internal::GetTonemapping(render);
        check(tonemap.op == fwd::TonemapOperator::AcesFitted && tonemap.exposureEv == fwd::kMaxExposureEv,
              "tonemapping keeps the operator and clamps the exposure");

        Nyx::internal::SetPostAA(render, engine::RenderPostAA::Smaa);
        check(Nyx::internal::GetPostAA(render) == engine::RenderPostAA::Smaa, "post-AA round trip");

        // Script block: what Get returns can be set again without a change.
        engine::script::RenderSettings script = Nyx::internal::GetScriptRenderSettings(render);
        check(script.msaaSamples == 2u && script.sunShadowResolution == 2048u &&
              script.postAA == engine::script::PostAAMode::Smaa, "script block reads the same values");
        script.msaaSamples = 4u;
        script.exposureEv = -1.5f;
        Nyx::internal::SetScriptRenderSettings(render, script);
        check(Nyx::internal::GetMsaa(render) == 4u &&
              Nyx::internal::GetTonemapping(render).exposureEv == -1.5f, "script block writes the values");

        // Scene values.
        fwd::ColorGradingSettings grading{};
        Nyx::internal::ApplySceneRenderSettings(render, 2.0f, fwd::ExposureMode::Auto, fwd::AutoExposureSettings{},
                                                 grading, 2u);
        check(Nyx::internal::GetTonemapping(render).exposureEv == 2.0f &&
              Nyx::internal::GetTonemapping(render).exposureMode == fwd::ExposureMode::Auto,
              "scene load sets exposure and exposure mode");

        // Player's level: saved outside the editor, not from the editor.
        Nyx::internal::SetQualityLevel(render, RenderQualityLevel::Low, true, "Test");
        check(!render.userQualityLevel && !std::filesystem::exists(settingsFile),
              "a run started from the editor remembers no level");
        Nyx::internal::SetQualityLevel(render, RenderQualityLevel::Low, false, "Test");
        check(render.userQualityLevel == RenderQualityLevel::Low && std::filesystem::exists(settingsFile),
              "the player's level is saved");
        Nyx::internal::SetQualityLevel(render, RenderQualityLevel::Custom, false, "Test");
        check(render.userQualityLevel == RenderQualityLevel::Low, "Custom changes nothing");

        RenderSettingsState loaded;
        Nyx::internal::LoadUserGameSettings(loaded, "Test");
        check(loaded.userQualityLevel == RenderQualityLevel::Low, "the player's level is read back");

        // The player's level replaces the project's level options, except from the editor.
        engine::ProjectRenderSettings project{};
        project.msaaSamples = 4u;
        project.gtaoIntensity = 0.3f;
        const uint32_t lowMsaa = engine::RenderQualityPreset(RenderQualityLevel::Low).msaaSamples;
        Nyx::internal::ApplyProjectRenderSettings(loaded, project, false);
        check(Nyx::internal::GetMsaa(loaded) == lowMsaa && loaded.baseGtaoIntensity == 0.3f,
              "project options with the player's level on top");
        Nyx::internal::ApplyProjectRenderSettings(loaded, project, true);
        check(Nyx::internal::GetMsaa(loaded) == 4u, "project options alone when started from the editor");
    }

    // Reflections use the project mode even when diffuse GI is off.
    {
        namespace ssr = engine::renderer::addons::ssr;
        RenderSettingsState render;
        render.ssrResources = std::make_shared<ssr::SsrGpuResources>();
        engine::ProjectRenderSettings project{};
        project.ssrHiZTrace = true;
        project.ssrRayTraced = true;
        Nyx::internal::ApplyProjectRenderSettings(render, project, true);
        check(render.ssrResources->settings.traceMode == ssr::SsrTraceMode::RayTraced,
              "ray tracing takes precedence over the legacy Hi-Z switch");
        project.ssrRayTraced = false;
        Nyx::internal::ApplyProjectRenderSettings(render, project, true);
        check(render.ssrResources->settings.traceMode == ssr::SsrTraceMode::HiZ,
              "legacy Hi-Z projects keep their trace mode");
    }

    // --- GI values of the project reach the add-on settings (no device) ---------
    {
        namespace sc = engine::renderer::addons::surface_cache;
        namespace rc = engine::renderer::addons::radiance_cascades;
        RenderSettingsState render;
        render.surfaceCacheResources = std::make_shared<sc::SurfaceCacheGpuResources>();
        render.radianceCascades = std::make_shared<rc::RadianceCascadesResources>();
        engine::ProjectRenderSettings project{};
        project.giEnabled = true;
        project.giGather = "screen_probes";
        project.giCascadeSpacing = 0.5f;
        project.giGatherHistory = 23u;
        project.giStrength = 1.25f;
        project.giFarShadows = false;
        project.giFast = true;
        project.giAdaptiveHemisphere = true;
        project.giAdaptiveRayDivisor = 2u;
        project.giMovingReceiversOnly = true;
        project.giQuality = "very_high";
        project.giRayLength = 10.0f;
        project.giRayBudgetK = 64u;
        project.giCellSize = 0.75f;
        project.giCacheHistory = 512u;
        Nyx::internal::ApplyProjectRenderSettings(render, project, true);
        const sc::SurfaceCacheSettings& gi = render.surfaceCacheResources->settings;
        check(gi.enabled && gi.apply && gi.finalGather && gi.probeSpacing == 8u && gi.gatherMaxHistory == 23u &&
              gi.strength == 1.25f && gi.movingReceiversOnly && !gi.farShadows && gi.rayLength == 10.0f && gi.rayBudget == 64000u &&
              gi.fast && gi.FrameRays() == 32000u &&
              gi.cellSize == 0.75f && gi.maxSamples == 512u &&
              gi.debugView == sc::SurfaceCacheDebugView::None,
              "project GI values reach the surface cache");
        check(!render.radianceCascades->settings.enabled && render.radianceCascades->settings.spacing == 0.5f,
              "screen probes: radiance cascades off, spacing kept");
        check(render.radianceCascades->settings.adaptiveHemisphere && render.radianceCascades->settings.rayDivisor == 2u, "project adaptive hemisphere reaches the cascades");
        project.giGather = "cascades";
        project.giMovingReceiversOnly = false;
        Nyx::internal::ApplyProjectRenderSettings(render, project, true);
        check(render.radianceCascades->settings.enabled, "cascades gather");
        check(!gi.movingReceiversOnly, "restore full GI for moving objects");
        check(Nyx::internal::GetGlobalIlluminationEnabled(render), "GI switch reads the add-on");
        Nyx::internal::SetQualityLevel(render, RenderQualityLevel::Medium, true, "Test");
        check(!Nyx::internal::GetGlobalIlluminationEnabled(render), "Medium switches the GI off");
        Nyx::internal::SetQualityLevel(render, RenderQualityLevel::High, true, "Test");
        check(Nyx::internal::GetGlobalIlluminationEnabled(render), "High switches the GI on");
    }

    // --- nyx.h against the real runtime ---------------------------------------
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

    for (const RenderQualityLevel level :
         {RenderQualityLevel::Low, RenderQualityLevel::Medium, RenderQualityLevel::High})
    {
        Nyx::SetQualityLevel(level);
        const engine::RenderQualityOptions preset = engine::RenderQualityPreset(level);
        uint32_t sun = 0u, local = 0u;
        uint8_t filter = 0u;
        Nyx::GetShadowQuality(sun, local, filter);
        const bool matches = Nyx::GetQualityLevel() == level && Nyx::GetMsaa() == preset.msaaSamples &&
            Nyx::GetPostAA() == preset.postAA && Nyx::GetGtaoEnabled() == preset.gtaoEnabled &&
            Nyx::GetSsrEnabled() == preset.ssrEnabled &&
            Nyx::GetContactShadowsEnabled() == preset.contactShadowsEnabled &&
            sun == preset.sunShadowResolution && local == preset.localShadowResolution &&
            filter == preset.shadowFilter && Nyx::GetGlobalIlluminationEnabled() == preset.giEnabled;
        check(matches, engine::RenderQualityLevelName(level));
    }

    Nyx::SetGtaoEnabled(false);
    Nyx::SetSsrEnabled(false);
    Nyx::SetContactShadowsEnabled(false);
    check(!Nyx::GetGtaoEnabled() && !Nyx::GetSsrEnabled() && !Nyx::GetContactShadowsEnabled(),
          "add-on switches off");
    Nyx::SetGtaoEnabled(true);
    Nyx::SetSsrEnabled(true);
    Nyx::SetContactShadowsEnabled(true);
    check(Nyx::GetGtaoEnabled() && Nyx::GetSsrEnabled() && Nyx::GetContactShadowsEnabled(),
          "add-on switches on");
    check(Nyx::GetQualityLevel() != RenderQualityLevel::Low, "level follows the switches");

    Nyx::SetGlobalIlluminationEnabled(false);
    check(!Nyx::GetGlobalIlluminationEnabled(), "GI off");
    Nyx::SetGlobalIlluminationEnabled(true);
    check(Nyx::GetGlobalIlluminationEnabled(), "GI on");

    Nyx::SetSpecularOcclusion(true);
    check(Nyx::GetSpecularOcclusion(), "specular occlusion on");
    Nyx::SetSpecularOcclusion(false);
    check(!Nyx::GetSpecularOcclusion(), "specular occlusion off");

    fwd::ShadingSettings shading = Nyx::GetShading();
    shading.burleyDiffuse = !shading.burleyDiffuse;
    Nyx::SetShading(shading);
    check(Nyx::GetShading().burleyDiffuse == shading.burleyDiffuse, "shading round trip");

    fwd::ColorGradingSettings grading = Nyx::GetColorGrading();
    grading.saturation = 1.25f;
    Nyx::SetColorGrading(grading);
    check(Nyx::GetColorGrading().saturation == 1.25f, "colour grading round trip");

    Nyx::Shutdown();
    std::filesystem::remove_all(settingsDir, ec);
    std::printf("%d failure(s)\n", failures);
    return failures == 0 ? 0 : 1;
}
