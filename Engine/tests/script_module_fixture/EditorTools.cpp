#include "nyx_editor.h"

#include <stdexcept>

using namespace Nyx::Editor;

namespace {
Mesh Triangle(float height)
{
    Mesh mesh;
    mesh.positions = {{0.f, height, 0.f}, {0.f, height, 1.f}, {1.f, height, 0.f}};
    mesh.uvs = {{0.f, 0.f}, {0.f, 1.f}, {1.f, 0.f}};   // along x and z, like a terrain
    mesh.indices = {0u, 1u, 2u};
    return mesh;
}

// Writes down what the host calls; the test reads the settings.
class FixtureWindow final : public Window
{
public:
    void OnOpen(IEditor& editor) override { editor.SetSetting("opened", "yes"); }
    void OnClose(IEditor& editor) override { editor.SetSetting("closed", "yes"); }
    void OnUndoRedo(IEditor& editor) override { editor.SetSetting("undone", "yes"); }
    void OnGui(IEditor& editor, IGui& gui) override
    {
        gui.Header("Fixture");
        gui.Checkbox("Check", m_check);
        gui.TextField("Text", m_text);
        gui.BeginDisabled();
        gui.BeginList("list", 50.f);   // left open on purpose
        editor.SetSetting("drawn", "yes");
        if (editor.Setting("throw") == "yes")
            throw std::runtime_error("fixture failure");
    }

private:
    bool m_check = false;
    std::string m_text = "text";
};

void Build(IEditor& editor)
{
    editor.BeginUndo("Fixture build");
    const Entity first = editor.Create("First", {1.f, 2.f, 3.f});
    editor.Create("Second", {});
    editor.Edit<engine::TransformComponent>(first, "Lift", [](auto& transform) { transform.localPosition.y = 9.f; });
    // No EndUndo: the host closes the step after a command.
}

void Fail(IEditor& editor)
{
    editor.BeginUndo("Fixture failure");
    editor.Create("Left over", {});
    throw std::runtime_error("fixture failure");
}

void SaveMesh(IEditor& editor)
{
    const bool first = editor.SaveMesh("Made/shape.kmesh", Triangle(1.f));
    const bool shown = editor.ShowMesh("Made/shape.kmesh", Triangle(5.f));
    const bool second = editor.SaveMesh("Made/shape.kmesh", Triangle(2.f), "Shape");
    Mesh broken = Triangle(0.f);
    broken.indices[2] = 7u;
    const bool refused = !editor.SaveMesh("Made/shape.kmesh", broken) && !editor.SaveMesh("../shape.kmesh", Triangle(0.f));
    editor.SetSetting("mesh", first && shown && second && refused ? "ok" : "failed");
}

void SaveText(IEditor& editor)
{
    const bool saved = editor.SaveText("Made/level.txt", "one") && editor.SaveText("Made/level.txt", "two", "Level");
    editor.SetSetting("text", saved && !editor.SaveText("../outside.txt", "x") ? "ok" : "failed");
}
}

NYX_EDITOR_WINDOW(FixtureWindow, "Fixture/Window")
NYX_EDITOR_COMMAND(Build, "Fixture/Build")
NYX_EDITOR_COMMAND(Fail, "Fixture/Fail")
NYX_EDITOR_COMMAND(SaveMesh, "Fixture/Mesh")
NYX_EDITOR_COMMAND(SaveText, "Fixture/Text")
