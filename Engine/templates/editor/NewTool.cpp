// An editor tool of this project. Save the file and the editor compiles and
// reloads it. All functions: Engine/include/nyx_editor.h
#include "nyx_editor.h"
#include "addons/lighting/LightingComponents.hpp"

using namespace Nyx::Editor;

// A window, opened in the menu bar under "My Tools".
class MyTool final : public Window
{
public:
    void OnGui(IEditor& editor, IGui& gui) override
    {
        gui.Hint("Hold Ctrl and click in the scene to create objects.");
        gui.TextField("Name", m_name);
        gui.Drag("Height", m_height, 0.1f);
        if (gui.Button("Create at the origin", -1.f))
            editor.Create(m_name, {0.f, m_height, 0.f});

        gui.Header("Selection");
        for (const Entity entity : editor.Selection())
            gui.Text(editor.Name(entity));
    }

    void OnScene(IEditor& editor, IScene& scene) override
    {
        Hit hit;
        if (!scene.Ctrl() || !scene.MouseInside() || !editor.Raycast(scene.MouseRay(), hit))
            return;
        scene.UseMouse();   // no selection while this tool works
        scene.Circle(hit.position, hit.normal, 0.5f, {1.f, 0.7f, 0.1f, 1.f});
        if (scene.Pressed())
            editor.Create(m_name, hit.position + Vec3{0.f, m_height, 0.f});
    }

private:
    std::string m_name = "Object";
    float m_height = 0.f;
};
NYX_EDITOR_WINDOW(MyTool, "My Tools/MyTool")

// A single command: puts the selected objects on the ground (y = 0).
static void MyToolToGround(IEditor& editor)
{
    editor.BeginUndo("To ground");
    for (const Entity entity : editor.Selection())
    {
        const Vec3 position = editor.Position(entity);
        editor.SetPosition(entity, {position.x, 0.f, position.z});
    }
    editor.EndUndo();
}
NYX_EDITOR_COMMAND(MyToolToGround, "My Tools/MyTool: To Ground")

// A section in the inspector, here for objects with a light.
class MyToolLight final : public Inspector
{
public:
    bool Shows(IEditor& editor, Entity entity) override
    {
        return editor.World().Has<engine::LightComponent>(entity);
    }
    void OnGui(IEditor& editor, IGui& gui, Entity entity) override
    {
        if (gui.Button("Twice as bright", -1.f))
            editor.Edit<engine::LightComponent>(entity, "Twice as bright", [](auto& light) { light.intensity *= 2.f; });
    }
};
NYX_EDITOR_INSPECTOR(MyToolLight, "MyTool Light")
