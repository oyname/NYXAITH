#include "app/KromEditorApp.hpp"
#include "addons/editor/EditorExtension.hpp"
#include "KromExtensions.hpp"
#include "addons/manager/AddonCatalog.hpp"

#include <cstdio>
#include <charconv>
#include "addons/editor/EditorPreferences.hpp"

namespace engine::renderer::addons::editor {
void ConfigureSessionMcp(int port, bool edits);
}
#include "addons/editor/EditorScriptAssets.hpp"
#include "app/editor/EditorScene.hpp"
#include "app/editor/EnginePaths.hpp"
#include "app/editor/ScriptModuleHost.hpp"
#include "core/Debug.hpp"
#include "core/LogFile.hpp"

#include <cstdlib>
#include <string_view>

namespace engine::renderer::addons::editor { const char* KromAddonCatalog(); }

int main(int argc, char** argv)
{
    using namespace engine;
    if (argc == 2 && std::string_view(argv[1]) == "--check-script-libraries")
    {
        const auto& paths = app::GetEnginePaths();
        std::string error = paths.error;
        if (!paths.BuildsAvailable() ||
            (!paths.sdk && !app::ScriptModuleHost::CheckEngineLibraries(
                paths.engineBuildDir, app::CurrentExecutablePath(), error)))
        {
            std::fprintf(stderr, "%s\n", error.c_str());
            return 5;
        }
        std::puts("Script library check passed");
        return 0;
    }
    if (argc >= 2 && std::string_view(argv[1]) == "--check-addons") {
        using namespace engine::renderer::addons::editor;
        RegisterKromExtensions();
        catalog::Catalog inventory;
        inventory.loadBinary(KromAddonCatalog());
        if (!inventory.error.empty() || !inventory.compiled.contains("manager")) return 6;
        for (const auto& [id, entry] : inventory.compiled) {
            std::printf("%s %s %s\n", id.c_str(), entry.version.c_str(), entry.built ? "built" : "off");
            if (!entry.built || entry.registration == "-") continue;
            bool registered = false;
            for (const auto& extension : EditorExtensions())
                if (entry.registration == extension->Name()) registered = true;
            if (!registered) {
                std::fprintf(stderr, "Missing editor registration: %s\n", entry.registration.c_str());
                return 7;
            }
        }
        std::vector<EditorWindowEntry> windows;
        for (const auto& addon : EditorExtensions()) {
            std::printf("%s\n", addon->Name());
            addon->AppendWindowEntries(windows);
        }
        for (int i = 2; i < argc; ++i) {
            bool found = false;
            for (const auto& addon : EditorExtensions())
                if (std::string_view(argv[i]) == addon->Name()) found = true;
            if (!found) return 3;
        }
        for (const auto& window : windows)
            if (window.labelKey == "window.addons" && window.open) return 0;
        return 4;
    }

    if (argc == 3 && std::string_view(argv[1]) == "--generate-bindings")
    {
        const auto project = std::filesystem::absolute(argv[2]);
        if (!std::filesystem::is_regular_file(project / "krom-project.json"))
            return 2;
        return renderer::addons::editor::GenerateCppScriptBindings(project).ok ? 0 : 1;
    }

    Debug::ResetMinLevelForBuild();
    // No console window: the log goes to logs/<exe name>.log next to the EXE.
    InstallLogFileNextToExecutable();

    app::KromEditorAppConfig config{};
    config.backend     = app::SelectAppBackend();
    config.windowTitle += std::string(" (") + app::BackendDisplayName(config.backend) + ")";
    config.width       = 1060u;
    config.height      = 620u;
    config.windowMode  = engine::platform::WindowMode::Windowed;

    // Use the normal renderer and MCP preferences without opening a desktop window.
    if (argc == 2 && std::string_view(argv[1]) == "--hidden")
    {
        config.visible = false;
        config.width = 1920u;
        config.height = 1040u;
    }

    // A session endpoint never changes the saved MCP preferences.
    if (argc >= 2 && (std::string_view(argv[1])=="--mcp" || std::string_view(argv[1])=="--mcp-edit")) {
        if (argc!=3) return 2;
        std::string_view raw=argv[2];
        int port=0;
        const auto result=std::from_chars(raw.data(),raw.data()+raw.size(),port);
        if (result.ec!=std::errc{} || result.ptr!=raw.data()+raw.size() || port<1024 || port>65535) return 2;
        renderer::addons::editor::ConfigureSessionMcp(port,std::string_view(argv[1])=="--mcp-edit");
    }

    // KROM_VALIDATION=1: Validierungsschicht des Backends (z. B. Vulkan) einschalten.
    config.enableDebugLayer  = std::getenv("KROM_VALIDATION") != nullptr;
    config.clearColor        = { 0.f, 0.f, 0.f, 1.f };
    config.enableForwardPlus = true;
    config.enableGtao        = true;
    config.enableContactShadows = true;
    config.enableSurfaceCache   = true;   // off until switched on in the viewport settings

    config.ambientColor     = { 0.02f, 0.02f, 0.03f };
    config.ambientIntensity = 1.0f;

    app::KromEditorApp editorApp;
    if (!editorApp.Initialize(config))
        return 1;

    app::EditorScene scene;
    return editorApp.Run(scene);
}

