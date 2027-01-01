// Terrain editor of this project: creates a terrain mesh and shapes it with a
// brush in the scene. Change it as you like; saving the file reloads the tool.
// The terrain may be moved, but not rotated or scaled. It has no collision of its
// own: the physics knows boxes, spheres and capsules only.
#include "nyx_editor.h"
#include "addons/mesh_renderer/MeshRendererComponents.hpp"

#include <algorithm>
#include <cmath>

using namespace Nyx::Editor;

class TerrainEditor final : public Window
{
public:
    void OnGui(IEditor& editor, IGui& gui) override
    {
        if (editor.Playing())
        {
            gui.Hint("Stop Play to edit the terrain.");
            return;
        }
        gui.Header("New terrain");
        gui.TextField("Name", m_name);
        gui.Slider("Size in metres", m_size, 10.f, 500.f);
        gui.Slider("Cells per side", m_cells, 16, 200);
        gui.Tooltip("More cells show finer detail and cost more frame time.");
        if (gui.Button("Create", -1.f))
            CreateTerrain(editor);

        gui.Header("Brush");
        if (!Follow(editor))
        {
            gui.Hint("Select a terrain or create one.");
            return;
        }
        gui.Checkbox("Paint", m_paint);
        gui.Tooltip("Left mouse button in the scene. Ctrl lowers, Shift smooths.");
        gui.Choice("Tool", m_tool, {"Raise", "Lower", "Smooth", "Flatten"});
        gui.Slider("Radius", m_radius, 0.5f, 50.f);
        gui.Slider("Strength", m_strength, 0.1f, 20.f);

        gui.Header("Surface");
        if (gui.Asset("Material", m_material, ".mat") && !m_material.empty())
            editor.SetMaterial(m_entity, m_material);
        if (gui.Button("Make everything flat", -1.f))
        {
            for (Vec3& p : m_mesh.positions)
                p.y = 0.f;
            UpdateNormals(0, 0, m_side - 1, m_side - 1);
            editor.SaveMesh(m_path, m_mesh, "Flatten terrain");
        }
    }

    void OnScene(IEditor& editor, IScene& scene) override
    {
        if (!m_paint || editor.Playing() || !Follow(editor))
            return;
        Vec3 point;
        const bool hit = scene.MouseInside() && FindPoint(editor, scene.MouseRay(), point);
        if (hit)
        {
            scene.UseMouse();
            DrawBrush(editor, scene, point);
            if (scene.Pressed())
            {
                m_stroke = true;
                m_flatHeight = point.y;
            }
        }
        if (m_stroke && hit && scene.Down())
        {
            const int tool = scene.Shift() ? Smooth : scene.Ctrl() ? (m_tool == Lower ? Raise : Lower) : m_tool;
            Paint(point, tool, std::min(editor.DeltaSeconds(), 0.05f));
            editor.ShowMesh(m_path, m_mesh);
        }
        if (m_stroke && !scene.Down())
            EndStroke(editor);
    }

    void OnUndoRedo(IEditor&) override { m_path.clear(); }   // read the mesh again
    void OnClose(IEditor& editor) override { EndStroke(editor); }

private:
    enum Tool { Raise, Lower, Smooth, Flatten };

    void CreateTerrain(IEditor& editor)
    {
        EndStroke(editor);
        // A file name that is still free.
        const auto existing = editor.Assets(".kmesh");
        std::string path;
        for (int i = 1; path.empty() || std::find(existing.begin(), existing.end(), path) != existing.end(); ++i)
            path = "Terrain/" + m_name + (i > 1 ? " " + std::to_string(i) : "") + ".kmesh";

        const int side = m_cells + 1;
        const float cell = m_size / static_cast<float>(m_cells);
        Mesh mesh;
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x)
            {
                mesh.positions.push_back({x * cell - m_size * 0.5f, 0.f, z * cell - m_size * 0.5f});
                mesh.normals.push_back({0.f, 1.f, 0.f});
                mesh.uvs.push_back({x * cell * 0.25f, z * cell * 0.25f});   // the texture repeats every 4 metres
            }
        for (int z = 0; z < m_cells; ++z)
            for (int x = 0; x < m_cells; ++x)
            {
                const uint32_t a = static_cast<uint32_t>(z * side + x), b = a + static_cast<uint32_t>(side);
                mesh.indices.insert(mesh.indices.end(), {a, b, a + 1u, a + 1u, b, b + 1u});
            }
        if (editor.SaveMesh(path, mesh))
            editor.CreateMesh(m_name, path, {});
    }

    // Takes over the selected terrain. False: nothing to edit.
    bool Follow(IEditor& editor)
    {
        if (!m_stroke)
            for (const Entity entity : editor.Selection())
                if (const auto* mesh = editor.World().Get<engine::MeshComponent>(entity);
                    mesh && mesh->meshAssetPath.starts_with("Terrain/"))
                {
                    if (entity != m_entity || mesh->meshAssetPath != m_path)
                    {
                        m_entity = entity;
                        m_path = mesh->meshAssetPath;
                        m_side = 0;
                    }
                    break;
                }
        const auto* mesh = editor.Alive(m_entity) ? editor.World().Get<engine::MeshComponent>(m_entity) : nullptr;
        if (!mesh)
        {
            m_stroke = false;
            return false;
        }
        if (m_path != mesh->meshAssetPath || m_side == 0)
        {
            m_path = mesh->meshAssetPath;
            m_side = -1;   // not a grid, until proven otherwise
            if (editor.ReadMesh(m_path, m_mesh))
            {
                const int side = static_cast<int>(std::lround(std::sqrt(static_cast<double>(m_mesh.positions.size()))));
                if (side > 1 && static_cast<size_t>(side) * static_cast<size_t>(side) == m_mesh.positions.size())
                {
                    m_side = side;
                    m_cell = m_mesh.positions[1].x - m_mesh.positions[0].x;
                }
            }
        }
        return m_side > 1 && m_cell > 0.f;
    }

    Vec3& At(int x, int z) { return m_mesh.positions[static_cast<size_t>(z) * static_cast<size_t>(m_side) + static_cast<size_t>(x)]; }

    // Height between the grid points; x and z are relative to the terrain.
    bool Height(float x, float z, float& height)
    {
        const float gx = (x - m_mesh.positions[0].x) / m_cell, gz = (z - m_mesh.positions[0].z) / m_cell;
        const float last = static_cast<float>(m_side - 1);
        if (gx < 0.f || gz < 0.f || gx > last || gz > last)
            return false;
        const int ix = std::min(static_cast<int>(gx), m_side - 2), iz = std::min(static_cast<int>(gz), m_side - 2);
        const float fx = gx - static_cast<float>(ix), fz = gz - static_cast<float>(iz);
        const float front = At(ix, iz).y * (1.f - fx) + At(ix + 1, iz).y * fx;
        const float back = At(ix, iz + 1).y * (1.f - fx) + At(ix + 1, iz + 1).y * fx;
        height = front * (1.f - fz) + back * fz;
        return true;
    }

    // Walks along the ray until it is below the ground. The result is relative to the terrain.
    bool FindPoint(IEditor& editor, const Ray& ray, Vec3& point)
    {
        const Vec3 origin = ray.origin - editor.Position(m_entity);
        const float step = m_cell * 0.5f;
        bool above = false;
        for (float t = 0.f; t < 3000.f; t += step)
        {
            const Vec3 p = origin + ray.direction * t;
            float ground;
            if (!Height(p.x, p.z, ground))
            {
                above = false;
                continue;
            }
            if (p.y > ground)
            {
                above = true;
                continue;
            }
            if (!above)
                return false;   // from below or through the side
            float low = t - step, high = t;
            for (int i = 0; i < 12; ++i)
            {
                const float middle = (low + high) * 0.5f;
                const Vec3 q = origin + ray.direction * middle;
                (Height(q.x, q.z, ground) && q.y > ground ? low : high) = middle;
            }
            point = origin + ray.direction * high;
            return Height(point.x, point.z, point.y);
        }
        return false;
    }

    void DrawBrush(IEditor& editor, IScene& scene, const Vec3& point)
    {
        const Vec3 base = editor.Position(m_entity) + Vec3{0.f, 0.15f, 0.f};
        Vec3 last;
        bool connected = false;
        for (int i = 0; i <= 64; ++i)
        {
            const float angle = static_cast<float>(i) * 6.2831853f / 64.f;
            Vec3 p{point.x + std::cos(angle) * m_radius, 0.f, point.z + std::sin(angle) * m_radius};
            const bool inside = Height(p.x, p.z, p.y);
            if (inside && connected)
                scene.Line(base + last, base + p, {1.f, 0.25f, 0.f, 1.f});
            last = p;
            connected = inside;
        }
    }

    void Paint(const Vec3& point, int tool, float seconds)
    {
        const auto cell = [&](float value, float start) {
            return std::clamp(static_cast<int>(std::floor((value - start) / m_cell)), 0, m_side - 1);
        };
        const Vec3 start = m_mesh.positions[0];
        const int x0 = cell(point.x - m_radius, start.x), x1 = cell(point.x + m_radius + m_cell, start.x);
        const int z0 = cell(point.z - m_radius, start.z), z1 = cell(point.z + m_radius + m_cell, start.z);
        const std::vector<Vec3> before = tool == Smooth ? m_mesh.positions : std::vector<Vec3>{};
        for (int z = z0; z <= z1; ++z)
            for (int x = x0; x <= x1; ++x)
            {
                Vec3& p = At(x, z);
                const float distance = std::hypot(p.x - point.x, p.z - point.z) / m_radius;
                if (distance >= 1.f)
                    continue;
                const float soft = (1.f - distance * distance) * (1.f - distance * distance);
                const float amount = soft * m_strength * seconds;
                if (tool == Raise)
                    p.y += amount;
                else if (tool == Lower)
                    p.y -= amount;
                else
                {
                    float target = m_flatHeight;
                    if (tool == Smooth)
                    {
                        float sum = 0.f;
                        int count = 0;
                        for (int nz = std::max(z - 1, 0); nz <= std::min(z + 1, m_side - 1); ++nz)
                            for (int nx = std::max(x - 1, 0); nx <= std::min(x + 1, m_side - 1); ++nx, ++count)
                                sum += before[static_cast<size_t>(nz) * static_cast<size_t>(m_side) + static_cast<size_t>(nx)].y;
                        target = sum / static_cast<float>(count);
                    }
                    p.y += (target - p.y) * std::min(amount * 2.f, 1.f);
                }
            }
        UpdateNormals(x0 - 1, z0 - 1, x1 + 1, z1 + 1);
    }

    void UpdateNormals(int x0, int z0, int x1, int z1)
    {
        for (int z = std::max(z0, 0); z <= std::min(z1, m_side - 1); ++z)
            for (int x = std::max(x0, 0); x <= std::min(x1, m_side - 1); ++x)
            {
                const int left = std::max(x - 1, 0), right = std::min(x + 1, m_side - 1);
                const int front = std::max(z - 1, 0), back = std::min(z + 1, m_side - 1);
                const float slopeX = (At(right, z).y - At(left, z).y) / (static_cast<float>(right - left) * m_cell);
                const float slopeZ = (At(x, back).y - At(x, front).y) / (static_cast<float>(back - front) * m_cell);
                m_mesh.normals[static_cast<size_t>(z) * static_cast<size_t>(m_side) + static_cast<size_t>(x)] =
                    Vec3{-slopeX, 1.f, -slopeZ}.Normalized();
            }
    }

    void EndStroke(IEditor& editor)
    {
        if (m_stroke)
            editor.SaveMesh(m_path, m_mesh, "Paint terrain");
        m_stroke = false;
    }

    std::string m_name = "Terrain";
    std::string m_material;
    float m_size = 100.f;
    int m_cells = 100;
    bool m_paint = true;
    int m_tool = Raise;
    float m_radius = 6.f;
    float m_strength = 4.f;

    Entity m_entity{};
    std::string m_path;
    Mesh m_mesh;
    int m_side = 0;        // points per side; 0: not read yet
    float m_cell = 1.f;
    bool m_stroke = false;
    float m_flatHeight = 0.f;
};
NYX_EDITOR_WINDOW(TerrainEditor, "Tools/Terrain Editor")
