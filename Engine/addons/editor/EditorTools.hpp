#pragma once
// =============================================================================
// KROM Engine - addons/editor/EditorTools.hpp
// Host of the project's editor extensions (include/nyx_editor.h): windows, menu
// commands and inspector sections from the module built out of Assets/Editor.
// The editor app loads the module (app/editor/ScriptModuleHost.hpp) and hands its
// registrations over here; this part only knows the interfaces.
// =============================================================================
#include <functional>
#include <set>
#include <string>
#include <vector>

namespace Nyx::Editor { struct Registration; }

namespace engine::renderer::addons::editor {

struct EditorFrameContext;

struct EditorToolActions
{
    std::function<void()> rebuild;                                  // compile Assets/Editor again
    std::function<void(const std::string& templateName)> create;    // copy a template into Assets/Editor
};

// Registers the extension that shows the tools. Call once, before the editor starts.
void RegisterEditorTools(EditorToolActions actions);

// Takes the entries of a freshly loaded module. Windows that were open before
// (also in the last session) open again. Call UnloadEditorTools before the
// module goes away: every object of it is destroyed there.
void LoadEditorTools(EditorFrameContext& ctx, const Nyx::Editor::Registration* first);
void UnloadEditorTools(EditorFrameContext* ctx);

// For tests and remote control: runs a command or toggles a window by its menu path.
bool RunEditorTool(EditorFrameContext& ctx, const std::string& path);
// A tool is one source file in Assets/Editor ("TerrainEditor.cpp"). Switched off, it is not in
// the menus and does nothing; the file stays. New tools are off. Saved in editor/tools.json of the project.
void SetEditorToolEnabled(EditorFrameContext& ctx, const std::string& file, bool enabled);
[[nodiscard]] std::set<std::string> EditorToolFiles();
[[nodiscard]] std::vector<std::string> EditorToolPaths();
[[nodiscard]] bool IsEditorToolOpen(const std::string& path);

} // namespace engine::renderer::addons::editor
