#pragma once
// =============================================================================
// NYXAITH - include/nyx_editor.h
// Extends the editor from inside a project, without rebuilding the editor.
//
// Put .cpp files into Assets/Editor of the project. The editor compiles them into
// their own module, loads it and reloads it whenever a file changes. They are not
// part of the exported game. Three things can be registered, each with a name for
// the menu ("Tools/..." goes into the Tools menu, any other first part becomes a
// menu of its own):
//
//     class MyWindow final : public Nyx::Editor::Window { ... };
//     NYX_EDITOR_WINDOW(MyWindow, "Level/My Window")
//
//     void Align(Nyx::Editor::IEditor& editor) { ... }
//     NYX_EDITOR_COMMAND(Align, "Level/Align to Ground")
//
//     class MyInspector final : public Nyx::Editor::Inspector { ... };
//     NYX_EDITOR_INSPECTOR(MyInspector, "My Component")
//
// Everything runs on the editor's main thread. Entities can disappear between two
// frames (undo, scene change): check IEditor::Alive before using a stored one.
// Components of add-ons have headers of their own, for example
// addons/mesh_renderer/MeshRendererComponents.hpp and addons/lighting/LightingComponents.hpp.
// =============================================================================
#include "core/Math.hpp"
#include "core/Types.hpp"
#include "ecs/Components.hpp"
#include "ecs/World.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace Nyx::Editor {

using Vec2 = engine::math::Vec2;
using Vec3 = engine::math::Vec3;
using Vec4 = engine::math::Vec4;
using Entity = engine::EntityID;

// Grows with every change of the interfaces below; the editor loads only modules
// that were built with its own version.
inline constexpr uint32_t ApiVersion = 2u;

struct Ray
{
    Vec3 origin{};
    Vec3 direction{};
};

struct Hit
{
    Entity entity{};
    Vec3 position{};
    Vec3 normal{0.f, 1.f, 0.f};
    float distance = 0.f;
};

// One mesh with one material. Empty normals are calculated; uvs and colors are
// optional. Every used array has one element per position.
struct Mesh
{
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<Vec2> uvs;
    std::vector<Vec4> colors;
    std::vector<uint32_t> indices;   // three per triangle, counter-clockwise from outside
};

// Widgets of a window or inspector section. Functions that return bool report a
// click or a changed value. Labels must be unique within a window; text after
// "##" is not shown ("Delete##tree").
class IGui
{
public:
    virtual void Text(const std::string& text) = 0;
    virtual void Hint(const std::string& text) = 0;        // dimmed, wrapped
    virtual void Header(const std::string& text) = 0;
    virtual void Separator() = 0;
    virtual void Spacing() = 0;
    virtual void SameLine() = 0;
    virtual void Tooltip(const std::string& text) = 0;     // for the widget before it

    virtual bool Button(const std::string& label, float width = 0.f) = 0;   // -1: full width
    virtual bool Checkbox(const std::string& label, bool& value) = 0;
    virtual bool Slider(const std::string& label, float& value, float min, float max) = 0;
    virtual bool Slider(const std::string& label, int& value, int min, int max) = 0;
    virtual bool Drag(const std::string& label, float& value, float speed = 0.1f, float min = 0.f, float max = 0.f) = 0;
    virtual bool Drag(const std::string& label, Vec3& value, float speed = 0.1f) = 0;
    virtual bool TextField(const std::string& label, std::string& value) = 0;
    virtual bool Choice(const std::string& label, int& index, const std::vector<std::string>& items) = 0;
    virtual bool Color(const std::string& label, Vec4& value) = 0;
    // A file of the project; takes drops from the asset browser.
    // extensions: lower case, separated by commas (".prefab,.glb").
    virtual bool Asset(const std::string& label, std::string& path, const std::string& extensions) = 0;
    virtual bool Selectable(const std::string& label, bool selected) = 0;
    // A texture of the project as a button, e.g. for a palette.
    virtual bool ImageButton(const std::string& id, const std::string& texture, float size, bool selected = false) = 0;
    virtual void Progress(float fraction, const std::string& text = {}) = 0;

    virtual bool Fold(const std::string& label, bool open = true) = 0;      // true: show the content
    virtual void BeginList(const std::string& id, float height) = 0;        // scrolling area
    virtual void EndList() = 0;
    virtual void BeginDisabled(bool disabled = true) = 0;
    virtual void EndDisabled() = 0;
    [[nodiscard]] virtual float Width() const = 0;                          // space left in this line

protected:
    ~IGui() = default;
};

enum class MouseButton : int { Left = 0, Right = 1, Middle = 2 };

// The scene view: mouse and helper lines. The lines are shown for one frame, so
// draw them every time.
class IScene
{
public:
    [[nodiscard]] virtual bool MouseInside() const = 0;       // over the scene and not over a window
    [[nodiscard]] virtual Ray MouseRay() const = 0;
    [[nodiscard]] virtual bool Pressed(MouseButton button = MouseButton::Left) const = 0;    // this frame
    [[nodiscard]] virtual bool Down(MouseButton button = MouseButton::Left) const = 0;
    [[nodiscard]] virtual bool Released(MouseButton button = MouseButton::Left) const = 0;   // this frame
    [[nodiscard]] virtual bool Shift() const = 0;
    [[nodiscard]] virtual bool Ctrl() const = 0;
    [[nodiscard]] virtual bool Alt() const = 0;
    // The left mouse button belongs to this window in this frame: no selection, no gizmos,
    // and MouseInside is false for the other windows. The window used last is asked first.
    virtual void UseMouse() = 0;

    virtual void Line(const Vec3& from, const Vec3& to, const Vec4& color) = 0;
    virtual void Circle(const Vec3& center, const Vec3& normal, float radius, const Vec4& color) = 0;
    virtual void Box(const Vec3& min, const Vec3& max, const Vec4& color) = 0;

protected:
    ~IScene() = default;
};

// The open scene and project. Changes of the scene can be undone; paths are
// relative to the Assets folder and use "/".
class IEditor
{
public:
    // --- Scene ---------------------------------------------------------------
    // Direct access to all components. Reading needs nothing else; change
    // components inside Edit, so the change can be undone.
    [[nodiscard]] virtual engine::ecs::World& World() = 0;
    [[nodiscard]] virtual bool Alive(Entity entity) const = 0;
    [[nodiscard]] virtual std::vector<Entity> Selection() const = 0;
    virtual void Select(std::span<const Entity> entities) = 0;
    [[nodiscard]] virtual std::string Name(Entity entity) const = 0;
    [[nodiscard]] virtual Vec3 Position(Entity entity) const = 0;           // in the world
    virtual bool SetPosition(Entity entity, const Vec3& position) = 0;
    virtual bool SetTransform(Entity entity, const Vec3& position, const Vec3& eulerDegrees, const Vec3& scale) = 0;
    // Nearest visible mesh; with `only` just that entity.
    virtual bool Raycast(const Ray& ray, Hit& hit, Entity only = Entity{}) = 0;

    // New objects become the selection. An invalid Entity means it failed.
    virtual Entity Create(const std::string& name, const Vec3& position, Entity parent = Entity{}) = 0;
    virtual Entity Place(const std::string& asset, const Vec3& position) = 0;     // .prefab, .glb, .gltf
    virtual Entity CreateMesh(const std::string& name, const std::string& mesh, const Vec3& position) = 0;
    virtual bool Delete(Entity entity) = 0;
    virtual bool SetMaterial(Entity entity, const std::string& material) = 0;
    virtual bool AddComponent(Entity entity, const std::string& component) = 0;   // "ColliderComponent"
    // Changes fields as they are written in the scene file: SetFields(e, "LightComponent", "{\"intensity\": 3}")
    virtual bool SetFields(Entity entity, const std::string& component, const std::string& json) = 0;
    virtual bool AddScript(Entity entity, const std::string& scriptClass) = 0;

    // Everything between both calls becomes one undo step. They may be in
    // different frames, e.g. when a brush stroke starts and ends.
    virtual bool BeginUndo(const std::string& label) = 0;
    virtual void EndUndo() = 0;

    // Changes components of one entity as one undo step:
    //     editor.Edit<engine::TransformComponent>(entity, "Lift", [](auto& t) { t.localPosition.y += 1.f; });
    template<typename T, typename Change>
    bool Edit(Entity entity, const std::string& label, Change&& change)
    {
        return EditComponent(entity, engine::ComponentTypeID<T>::Get(), label, [&] {
            if (T* component = World().template Get<T>(entity))
            {
                change(*component);
                if constexpr (requires { component->dirty = true; })
                    component->dirty = true;   // transforms: recalculate the world position
            }
        });
    }

    // --- Files of the project ------------------------------------------------
    [[nodiscard]] virtual std::vector<std::string> Assets(const std::string& extensions) = 0;   // sorted
    virtual bool ReadText(const std::string& path, std::string& text) = 0;
    // With a label the change can be undone; OnUndoRedo then tells the windows.
    virtual bool SaveText(const std::string& path, const std::string& text, const std::string& undoLabel = {}) = 0;

    // --- Meshes made by a tool (.kmesh) ----------------------------------------
    virtual bool ReadMesh(const std::string& path, Mesh& mesh) = 0;
    // Shows the mesh at once on every object that uses it, without writing the file.
    virtual bool ShowMesh(const std::string& path, const Mesh& mesh) = 0;
    // Shows and writes it. With a label, undo returns to the state saved before.
    virtual bool SaveMesh(const std::string& path, const Mesh& mesh, const std::string& undoLabel = {}) = 0;

    // --- Editor ----------------------------------------------------------------
    // Values kept per project, also after the module was reloaded.
    [[nodiscard]] virtual std::string Setting(const std::string& key, const std::string& fallback = {}) const = 0;
    virtual void SetSetting(const std::string& key, const std::string& value) = 0;
    [[nodiscard]] virtual bool Playing() const = 0;      // changes are lost when Play ends
    [[nodiscard]] virtual float DeltaSeconds() const = 0;
    virtual void Log(const std::string& text) = 0;
    virtual void LogError(const std::string& text) = 0;

protected:
    ~IEditor() = default;
    virtual bool EditComponent(Entity entity, uint32_t type, const std::string& label,
                               const std::function<void()>& change) = 0;
};

// A dockable window. The object exists while the window is open.
class Window
{
public:
    virtual ~Window() = default;
    virtual void OnOpen(IEditor&) {}
    virtual void OnClose(IEditor&) {}
    virtual void OnGui(IEditor& editor, IGui& gui) = 0;
    // Once per frame for the scene view, before the editor's own mouse handling.
    virtual void OnScene(IEditor&, IScene&) {}
    // Something this window may have cached (mesh, text file, objects) has changed.
    virtual void OnUndoRedo(IEditor&) {}
};

// A section below the components in the inspector.
class Inspector
{
public:
    virtual ~Inspector() = default;
    [[nodiscard]] virtual bool Shows(IEditor& editor, Entity entity) = 0;
    virtual void OnGui(IEditor& editor, IGui& gui, Entity entity) = 0;
};

// --- Registration -----------------------------------------------------------------

struct Registration
{
    const char* path = "";
    Window* (*window)() = nullptr;
    Inspector* (*inspector)() = nullptr;
    void (*command)(IEditor&) = nullptr;
    const Registration* next = nullptr;
    const char* file = "";   // the source file: Manage Tools switches a file on and off
};

inline const Registration*& Registrations()
{
    static const Registration* first = nullptr;
    return first;
}

struct Registrar
{
    Registration entry;
    explicit Registrar(Registration value) : entry(value)
    {
        entry.next = Registrations();
        Registrations() = &entry;
    }
    Registrar(const Registrar&) = delete;
    Registrar& operator=(const Registrar&) = delete;
};

} // namespace Nyx::Editor

#define NYX_EDITOR_JOIN2(a, b) a##b
#define NYX_EDITOR_JOIN(a, b) NYX_EDITOR_JOIN2(a, b)
#define NYX_EDITOR_WINDOW(Class, menuPath) \
    static ::Nyx::Editor::Registrar NYX_EDITOR_JOIN(nyxEditorEntry, __LINE__){::Nyx::Editor::Registration{ \
        menuPath, []() -> ::Nyx::Editor::Window* { return new Class(); }, nullptr, nullptr, nullptr, __FILE__}};
#define NYX_EDITOR_INSPECTOR(Class, title) \
    static ::Nyx::Editor::Registrar NYX_EDITOR_JOIN(nyxEditorEntry, __LINE__){::Nyx::Editor::Registration{ \
        title, nullptr, []() -> ::Nyx::Editor::Inspector* { return new Class(); }, nullptr, nullptr, __FILE__}};
#define NYX_EDITOR_COMMAND(function, menuPath) \
    static ::Nyx::Editor::Registrar NYX_EDITOR_JOIN(nyxEditorEntry, __LINE__){::Nyx::Editor::Registration{ \
        menuPath, nullptr, nullptr, &function, nullptr, __FILE__}};
