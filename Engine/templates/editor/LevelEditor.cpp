// Level editor of this project: places prefabs and models on a grid with the
// mouse. Change it as you like; saving the file reloads the tool.
#include "nyx_editor.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

using namespace Nyx::Editor;

class LevelEditor final : public Window
{
public:
    void OnOpen(IEditor& editor) override
    {
        m_asset = editor.Setting("level.asset");
        m_grid = std::max(std::strtof(editor.Setting("level.grid", "1").c_str(), nullptr), 0.1f);
    }

    void OnGui(IEditor& editor, IGui& gui) override
    {
        if (editor.Playing())
        {
            gui.Hint("Stop Play to edit the level.");
            return;
        }
        gui.Choice("Mouse", m_mode, {"Select", "Place", "Erase"});
        gui.Tooltip("Place: left mouse button, drag for a row. Shift places on top of other objects.");
        if (gui.Drag("Grid in metres", m_grid, 0.05f, 0.1f, 100.f))
            editor.SetSetting("level.grid", std::to_string(m_grid));
        gui.Drag("Height", m_height, 0.1f);
        if (gui.Button("One step down"))
            m_height -= m_grid;
        gui.SameLine();
        if (gui.Button("One step up"))
            m_height += m_grid;
        gui.Choice("Rotation", m_rotation, {"0", "90", "180", "270"});

        gui.Header("Objects");
        gui.TextField("Search", m_search);
        gui.BeginList("objects", 260.f);
        bool any = false;
        for (const std::string& asset : editor.Assets(".prefab,.glb,.gltf"))
        {
            if (asset.find(m_search) == std::string::npos)
                continue;
            any = true;
            if (gui.Selectable(asset, asset == m_asset))
            {
                m_asset = asset;
                m_mode = Place;
                editor.SetSetting("level.asset", asset);
            }
        }
        if (!any)
            gui.Hint("No prefab or model found in Assets.");
        gui.EndList();
    }

    void OnScene(IEditor& editor, IScene& scene) override
    {
        if (m_stroke && !scene.Down())
        {
            editor.EndUndo();
            m_stroke = false;
        }
        if (m_mode == Select || editor.Playing() || !scene.MouseInside() || scene.Alt())
            return;
        scene.UseMouse();
        if (m_mode == Place)
            PlaceObjects(editor, scene);
        else
            EraseObjects(editor, scene);
    }

    void OnClose(IEditor& editor) override
    {
        if (m_stroke)
            editor.EndUndo();
    }

private:
    enum Mode { Select, Place, Erase };

    void Begin(IEditor& editor, IScene& scene, const char* label)
    {
        if (scene.Pressed())
            m_stroke = editor.BeginUndo(label);
    }

    void PlaceObjects(IEditor& editor, IScene& scene)
    {
        const Ray ray = scene.MouseRay();
        Vec3 point;
        Hit hit;
        if (scene.Shift() && editor.Raycast(ray, hit))
            point = hit.position;
        else
        {
            if (std::abs(ray.direction.y) < 1.0e-4f)
                return;
            const float distance = (m_height - ray.origin.y) / ray.direction.y;
            if (distance <= 0.f || distance > 2000.f)
                return;
            point = ray.origin + ray.direction * distance;
            point.y = m_height;
        }
        point.x = std::round(point.x / m_grid) * m_grid;
        point.z = std::round(point.z / m_grid) * m_grid;

        const float half = m_grid * 0.5f;
        for (int i = -5; i <= 6; ++i)
        {
            const float line = static_cast<float>(i) * m_grid - half, end = 5.5f * m_grid;
            scene.Line(point + Vec3{line, 0.f, -end}, point + Vec3{line, 0.f, end}, {0.5f, 0.5f, 0.5f, 1.f});
            scene.Line(point + Vec3{-end, 0.f, line}, point + Vec3{end, 0.f, line}, {0.5f, 0.5f, 0.5f, 1.f});
        }
        scene.Box(point - Vec3{half, 0.f, half}, point + Vec3{half, m_grid, half}, {1.f, 0.7f, 0.1f, 1.f});

        if (m_asset.empty())
            return;
        Begin(editor, scene, "Place objects");
        if (!m_stroke || (!scene.Pressed() && scene.Shift()) || Occupied(editor, point))
            return;
        const Entity placed = editor.Place(m_asset, point);
        if (editor.Alive(placed) && m_rotation != 0)
            editor.Edit<engine::TransformComponent>(placed, "Rotate", [&](auto& transform) {
                transform.RotateWorldEulerDeg(0.f, 90.f * static_cast<float>(m_rotation), 0.f);
            });
    }

    // An object that stands exactly here, so dragging does not stack copies.
    static bool Occupied(IEditor& editor, const Vec3& point)
    {
        bool found = false;
        editor.World().View<engine::TransformComponent>([&](Entity entity, engine::TransformComponent& transform) {
            const auto* parent = editor.World().Get<engine::ParentComponent>(entity);
            const Vec3 offset = transform.localPosition - point;
            if ((!parent || !parent->parent.IsValid()) && offset.Length() < 0.01f)
                found = true;
        });
        return found;
    }

    void EraseObjects(IEditor& editor, IScene& scene)
    {
        Hit hit;
        if (!editor.Raycast(scene.MouseRay(), hit))
            return;
        Entity root = hit.entity;
        while (const auto* parent = editor.World().Get<engine::ParentComponent>(root))
        {
            // The whole object, but not the folder it was sorted into.
            if (!editor.Alive(parent->parent) || editor.World().Has<engine::FolderComponent>(parent->parent))
                break;
            root = parent->parent;
        }
        scene.Circle(hit.position, hit.normal, 0.3f * m_grid, {1.f, 0.2f, 0.1f, 1.f});
        // One object per click: dragging would also take the ground behind it.
        if (scene.Pressed())
            editor.Delete(root);
    }

    std::string m_asset;
    std::string m_search;
    int m_mode = Select;
    int m_rotation = 0;
    float m_grid = 1.f;
    float m_height = 0.f;
    bool m_stroke = false;
};
NYX_EDITOR_WINDOW(LevelEditor, "Tools/Level Editor")
