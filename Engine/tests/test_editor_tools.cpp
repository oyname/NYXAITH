// Editor tools of a project (include/nyx_editor.h): loading, calls, undo and
// errors. The fixture module also contains the templates, so they always compile.
#include "TestFramework.hpp"

#if defined(KROM_TESTS_HAVE_SCRIPT_MODULES) && defined(KROM_EDITOR_HAS_IMGUI)
#include "BuildTargetNames.hpp"
#include "addons/editor/EditorCommands.hpp"
#include "addons/editor/EditorExtension.hpp"
#include "addons/editor/EditorFeature.hpp"
#include "addons/editor/EditorLocalization.hpp"
#include "addons/editor/EditorTools.hpp"
#include "addons/lighting/LightingComponents.hpp"
#include "addons/mesh_renderer/MeshRendererComponents.hpp"
#include "app/editor/ScriptModuleHost.hpp"
#include "assets/KMeshSerializer.hpp"
#include "core/PathUtf8.hpp"
#include "imgui.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {
namespace fs = std::filesystem;
using namespace engine;
using namespace engine::renderer::addons::editor;

fs::path FixtureLibrary()
{
#ifdef _WIN32
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    const auto bin = fs::path(path).parent_path();
#else
    const auto bin = fs::read_symlink("/proc/self/exe").parent_path();
#endif
    return bin / PathFromUtf8(std::string("editor_tools_fixture") + app::build::ModuleSuffix);
}

std::string FileText(const fs::path& file)
{
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

float SavedHeight(const fs::path& file)
{
    std::vector<assets::SubMeshData> submeshes;
    return assets::KMeshTryLoad(file, submeshes) && !submeshes.empty() ? submeshes[0].positions[1] : -1.f;
}

size_t Count(ecs::World& world)
{
    size_t count = 0;
    world.ForEachAlive([&](EntityID) { ++count; });
    return count;
}

void TestEditorTools(test::TestContext& ctx)
{
    ClearEditorExtensions();
    ecs::ComponentMetaRegistry components;
    RegisterCoreComponents(components);
    RegisterEditorComponents(components);
    RegisterLightingComponents(components);
    RegisterMeshRendererComponents(components);
    ecs::World world(components);
    renderer::MaterialSystem materials;
    assets::AssetRegistry registry;
    EditorState state;
    EditorFrameContext editor{world, materials, registry, state};
    const auto root = fs::temp_directory_path() /
        ("nyx_editor_tools_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "Assets");
    editor.currentProjectRoot = PathToUtf8(root);

    auto* previous = ImGui::GetCurrentContext();
    auto* gui = ImGui::CreateContext();
    auto& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1280.f, 900.f};
    io.DeltaTime = 1.f / 60.f;
    unsigned char* pixels = nullptr;
    int width = 0, height = 0;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);

    RegisterEditorTools({});
    app::EditorToolModule module;
    std::string error;
    const auto source = PathFromUtf8(__FILE__).parent_path() / "script_module_fixture";
    const auto load = [&] {
        const auto* entries = module.Load(FixtureLibrary(), source, [&] { UnloadEditorTools(&editor); }, error);
        CHECK(ctx, entries != nullptr);
        if (entries)
            LoadEditorTools(editor, entries);
    };
    const auto frame = [&] {
        ImGui::NewFrame();
        for (const auto& extension : EditorExtensions())
            extension->DrawWindows(editor);
        ImGui::Render();
    };
    // The settings reach the file when nothing is being edited.
    const auto setting = [&](const std::string& text) {
        frame();
        return FileText(root / "editor/tools.json").find(text) != std::string::npos;
    };

    // Another project's module is refused.
    CHECK(ctx, module.Load(FixtureLibrary(), root, [] {}, error) == nullptr && !module.IsLoaded());
    load();
    const auto paths = EditorToolPaths();
    // Only the terrain editor is on at first.
    CHECK(ctx, !RunEditorTool(editor, "Fixture/Build") && !RunEditorTool(editor, "Tools/MyTool"));
    CHECK(ctx, RunEditorTool(editor, "Tools/Terrain Editor") && RunEditorTool(editor, "Tools/Terrain Editor"));
    CHECK_EQ(ctx, EditorToolFiles().size(), size_t(3));   // one per source file
    for (const auto& file : EditorToolFiles())
        SetEditorToolEnabled(editor, file, true);
    for (const char* path : {"Fixture/Window", "Fixture/Build", "Tools/Terrain Editor", "Tools/MyTool"})
        CHECK(ctx, std::find(paths.begin(), paths.end(), path) != paths.end());

    // A command is one undo step, also when it forgets EndUndo.
    CHECK(ctx, RunEditorTool(editor, "Fixture/Build"));
    CHECK_EQ(ctx, Count(world), size_t(2));
    bool lifted = false;
    world.View<NameComponent, TransformComponent>([&](EntityID, NameComponent& name, TransformComponent& transform) {
        lifted = lifted || (name.name == "First" && transform.localPosition.y == 9.f);
    });
    CHECK(ctx, lifted);
    CHECK(ctx, UndoEditorHistory(editor));
    CHECK_EQ(ctx, Count(world), size_t(0));

    // An exception stays inside and leaves a step that can be undone.
    CHECK(ctx, !RunEditorTool(editor, "Fixture/Fail"));
    CHECK_EQ(ctx, Count(world), size_t(1));
    CHECK(ctx, UndoEditorHistory(editor));
    CHECK_EQ(ctx, Count(world), size_t(0));
    CHECK(ctx, RunEditorTool(editor, "Fixture/Build"));
    CHECK(ctx, UndoEditorHistory(editor));

    // Window: open, draw with unbalanced calls, keep it open across a reload.
    CHECK(ctx, RunEditorTool(editor, "Fixture/Window") && IsEditorToolOpen("Fixture/Window"));
    frame();
    CHECK(ctx, setting("\"drawn\"") && setting("\"opened\""));

    CHECK(ctx, RunEditorTool(editor, "Fixture/Mesh") && (setting("\"mesh\":\"ok\"") || setting("\"mesh\": \"ok\"")));
    const auto mesh = root / "Assets/Made/shape.kmesh";
    CHECK_EQ(ctx, SavedHeight(mesh), 2.f);
    CHECK(ctx, UndoEditorHistory(editor));
    CHECK_EQ(ctx, SavedHeight(mesh), 1.f);
    const auto* asset = registry.meshes.Get(registry.FindMeshByPath("Made/shape.kmesh"));
    CHECK(ctx, asset && asset->submeshes[0].positions[1] == 1.f);
    // Normal maps need tangents, also after a change; these are not the renderer's default.
    CHECK(ctx, asset && asset->submeshes[0].tangents == std::vector<float>({1.f, 0.f, 0.f, -1.f, 1.f, 0.f, 0.f, -1.f, 1.f, 0.f, 0.f, -1.f}));
    CHECK(ctx, setting("\"undone\""));
    CHECK(ctx, RedoEditorHistory(editor));
    CHECK_EQ(ctx, SavedHeight(mesh), 2.f);

    CHECK(ctx, RunEditorTool(editor, "Fixture/Text"));
    CHECK_EQ(ctx, FileText(root / "Assets/Made/level.txt"), std::string("two"));
    CHECK(ctx, UndoEditorHistory(editor));
    CHECK_EQ(ctx, FileText(root / "Assets/Made/level.txt"), std::string("one"));
    CHECK(ctx, !fs::exists(root / "outside.txt") && !fs::exists(root / "shape.kmesh"));

    load();
    CHECK(ctx, IsEditorToolOpen("Fixture/Window"));
    CHECK(ctx, setting("\"closed\""));
    // The undo history survives the module that made the steps.
    CHECK(ctx, RedoEditorHistory(editor));
    CHECK_EQ(ctx, FileText(root / "Assets/Made/level.txt"), std::string("two"));

    // The tools of the project are in one submenu; a menu of their own stays.
    {
        std::vector<EditorMenuCommand> commands;
        for (const auto& extension : EditorExtensions())
            extension->AppendMenuCommands(commands);
        const auto shown = [&](const std::string& path) {
            return std::any_of(commands.begin(), commands.end(), [&](const auto& command) { return command.path == path; });
        };
        const std::string group = std::string("Tools/") + Translate("editor_tools.menu") + "/";
        CHECK(ctx, shown(group + "Terrain Editor") && shown(group + "MyTool"));
        CHECK(ctx, !shown("Tools/Terrain Editor") && shown("Fixture/Window"));
    }

    // All template windows draw.
    for (const char* path : {"Tools/Terrain Editor", "Tools/MyTool"})
        CHECK(ctx, RunEditorTool(editor, path));
    frame();
    frame();
    for (const char* path : {"Tools/Terrain Editor", "Tools/MyTool"})
        CHECK(ctx, IsEditorToolOpen(path));

    // Switched off: closed, out of the menu and not to be run, also after a reload.
    {
        const std::string terrain = "Tools/Terrain Editor";
        const auto inMenu = [&] {
            std::vector<EditorMenuCommand> commands;
            for (const auto& extension : EditorExtensions())
                extension->AppendMenuCommands(commands);
            return std::any_of(commands.begin(), commands.end(), [](const auto& command) { return command.path.ends_with("/Terrain Editor"); });
        };
        SetEditorToolEnabled(editor, "TerrainEditor.cpp", false);
        CHECK(ctx, !IsEditorToolOpen(terrain) && !inMenu() && !RunEditorTool(editor, terrain));
        CHECK(ctx, IsEditorToolOpen("Tools/MyTool"));
        CHECK(ctx, setting("\"enabled\""));
        load();
        CHECK(ctx, !IsEditorToolOpen(terrain) && !inMenu() && IsEditorToolOpen("Tools/MyTool"));
        SetEditorToolEnabled(editor, "TerrainEditor.cpp", true);
        CHECK(ctx, inMenu() && RunEditorTool(editor, terrain) && IsEditorToolOpen(terrain));
        frame();
    }

    UnloadEditorTools(&editor);
    module.Unload();
    CHECK(ctx, EditorToolPaths().empty());
    frame();

    // A window that throws is closed; the next frame is fine and it stays closed.
    {
        std::string text = FileText(root / "editor/tools.json");
        const auto at = text.find("\"values\"");
        const auto brace = text.find('{', at);
        CHECK(ctx, at != std::string::npos && brace != std::string::npos);
        text.insert(brace + 1u, "\"throw\":\"yes\",");
        std::ofstream(root / "editor/tools.json", std::ios::binary) << text;
    }
    UnloadEditorTools(nullptr);   // forget the project, read the file again
    load();
    CHECK(ctx, IsEditorToolOpen("Fixture/Window"));
    frame();
    CHECK(ctx, !IsEditorToolOpen("Fixture/Window") && IsEditorToolOpen("Tools/Terrain Editor"));
    frame();

    UnloadEditorTools(nullptr);
    module.Unload();
    ImGui::DestroyContext(gui);
    ImGui::SetCurrentContext(previous);
    ClearEditorExtensions();
    fs::remove_all(root);
}

void TestEditorToolSources(test::TestContext& ctx)
{
    const auto root = fs::temp_directory_path() /
        ("nyx_editor_sources_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "Assets/Editor/Sub");
    CHECK(ctx, app::EditorToolModule::FindSources(root).empty());
    std::ofstream(root / "Assets/Editor/Only.h") << "// header";
    CHECK(ctx, app::EditorToolModule::FindSources(root).empty());
    std::ofstream(root / "Assets/Editor/Sub/Tool.cpp") << "// tool";
    std::ofstream(root / "Assets/Editor/notes.txt") << "text";
    const auto sources = app::EditorToolModule::FindSources(root);
    CHECK_EQ(ctx, sources.size(), size_t(2));
    CHECK(ctx, app::EditorToolModule::NeedsBuild(root, root / "missing.so"));
    fs::remove(root / "Assets/Editor/Only.h");
    CHECK(ctx, app::EditorToolModule::FindSources(root) != sources);
    fs::remove_all(root);
}
}

void AddTerrainEditorTests(test::TestSuite& suite);   // test_terrain_editor.cpp

int RunEditorToolTests()
{
    test::TestSuite suite("Editor tools");
    suite.Add("sources", TestEditorToolSources);
    suite.Add("module, undo and errors", TestEditorTools);
    AddTerrainEditorTests(suite);
    return suite.Run();
}
#else
int RunEditorToolTests() { return 0; }
#endif
