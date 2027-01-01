// Terrain editor of this project: creates a terrain mesh and shapes it with a
// brush in the scene. Change it as you like; saving the file reloads the tool.
// The terrain may be moved, but not rotated or scaled. It gets a Mesh Collider, so
// figures walk and cars drive on it; the collision follows the brush.
#include "nyx_editor.h"
#include "addons/mesh_renderer/MeshRendererComponents.hpp"
#include "addons/physics/PhysicsComponents.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

using namespace Nyx::Editor;

namespace {

uint32_t Hash(uint32_t x, uint32_t z, uint32_t seed)
{
    uint32_t h = x * 0x8da6b343u ^ z * 0xd8163841u ^ seed * 0xcb1ab31fu;
    h = (h ^ (h >> 16)) * 0x7feb352du;
    h = (h ^ (h >> 15)) * 0x846ca68bu;
    return h ^ (h >> 16);
}

// Gradient noise (Perlin), about -1 to 1. The blend has no kink in slope or curvature at
// the grid lines; a linear blend would show them in the light of a low sun.
float GradientNoise(float x, float z, uint32_t seed)
{
    const float cellX = std::floor(x), cellZ = std::floor(z);
    const float fx = x - cellX, fz = z - cellZ;
    const auto corner = [&](int dx, int dz) {
        const float angle = static_cast<float>(Hash(static_cast<uint32_t>(static_cast<int>(cellX) + dx),
            static_cast<uint32_t>(static_cast<int>(cellZ) + dz), seed) & 0xffffu) * (6.2831853f / 65536.f);
        return std::cos(angle) * (fx - static_cast<float>(dx)) + std::sin(angle) * (fz - static_cast<float>(dz));
    };
    const auto fade = [](float t) { return t * t * t * (t * (t * 6.f - 15.f) + 10.f); };
    const float u = fade(fx), v = fade(fz);
    const float front = corner(0, 0) + (corner(1, 0) - corner(0, 0)) * u;
    const float back = corner(0, 1) + (corner(1, 1) - corner(0, 1)) * u;
    return (front + (back - front) * v) * 1.414f;
}

// Hills of `size` metres with ever smaller ones on top, each turned against the last so no
// direction stands out. Bumps too small for the cells are left out: they would be jagged.
float HillNoise(float x, float z, float size, int detail, uint32_t seed, float cell)
{
    float sum = 0.f, strength = 1.f, total = 0.f;
    x /= size;
    z /= size;
    for (int i = 0; i < detail && (i == 0 || size >= cell * 4.f); ++i)
    {
        sum += GradientNoise(x, z, seed + static_cast<uint32_t>(i)) * strength;
        total += strength;
        strength *= 0.45f;
        size *= 0.5f;
        const float turned = x * 1.6f - z * 1.2f + 17.3f;   // turned by 37 degrees, twice as fine
        z = x * 1.2f + z * 1.6f + 5.9f;
        x = turned;
    }
    return sum / total;
}

// Rain: drops run downhill, dig where they are fast and leave the soil where they slow
// down. Then slopes steeper than `scree` degrees slide. heights: side * side, in metres.
void Erode(std::vector<float>& heights, int side, float cell, float rain, float scree, uint32_t seed)
{
    const size_t row = static_cast<size_t>(side);
    if (side < 8 || heights.size() != row * row || cell <= 0.f)
        return;
    const auto index = [row](int x, int z) { return static_cast<size_t>(z) * row + static_cast<size_t>(x); };
    const std::vector<float> before = heights;

    // The drops are tuned for heights as a fraction of the terrain size.
    const float scale = cell * static_cast<float>(side - 1);
    for (float& h : heights)
        h /= scale;

    struct Dab { int x, z; float share; };
    std::vector<Dab> dabs;   // digging is spread, a single point would become a hole
    constexpr int reach = 3;
    float all = 0.f;
    for (int z = -reach; z <= reach; ++z)
        for (int x = -reach; x <= reach; ++x)
            if (const float share = static_cast<float>(reach) - std::hypot(static_cast<float>(x), static_cast<float>(z)); share > 0.f)
            {
                dabs.push_back({x, z, share});
                all += share;
            }

    const uint32_t drops = static_cast<uint32_t>(static_cast<float>(row * row) * std::clamp(rain, 0.f, 4.f));
    const float last = static_cast<float>(side - 1);
    for (uint32_t drop = 0; drop < drops; ++drop)
    {
        float x = static_cast<float>(Hash(drop, 1u, seed) & 0xffffffu) / 16777216.f * last;
        float z = static_cast<float>(Hash(drop, 2u, seed) & 0xffffffu) / 16777216.f * last;
        float dirX = 0.f, dirZ = 0.f, speed = 1.f, water = 1.f, soil = 0.f;
        for (int step = 0; step < 48; ++step)
        {
            const int ix = static_cast<int>(x), iz = static_cast<int>(z);
            const float fx = x - static_cast<float>(ix), fz = z - static_cast<float>(iz);
            const float a = heights[index(ix, iz)], b = heights[index(ix + 1, iz)];
            const float c = heights[index(ix, iz + 1)], d = heights[index(ix + 1, iz + 1)];
            const float height = (a * (1.f - fx) + b * fx) * (1.f - fz) + (c * (1.f - fx) + d * fx) * fz;
            dirX = dirX * 0.05f - ((b - a) * (1.f - fz) + (d - c) * fz) * 0.95f;
            dirZ = dirZ * 0.05f - ((c - a) * (1.f - fx) + (d - b) * fx) * 0.95f;
            const float length = std::hypot(dirX, dirZ);
            if (length < 1e-7f)
                break;   // flat ground: nothing flows
            dirX /= length;
            dirZ /= length;
            x += dirX;
            z += dirZ;
            if (!(x >= 0.f && z >= 0.f && x < last && z < last))
                break;
            const int nx = static_cast<int>(x), nz = static_cast<int>(z);
            const float gx = x - static_cast<float>(nx), gz = z - static_cast<float>(nz);
            const float next = (heights[index(nx, nz)] * (1.f - gx) + heights[index(nx + 1, nz)] * gx) * (1.f - gz) +
                               (heights[index(nx, nz + 1)] * (1.f - gx) + heights[index(nx + 1, nz + 1)] * gx) * gz;
            const float fall = height - next;   // above 0: downhill
            const float carry = std::max(fall, 0.f) * speed * water * 4.f;
            if (soil > carry || fall < 0.f)
            {
                // A hollow is filled at most up to the drop. Spread like the digging, or
                // the valleys become bumpy.
                const float leave = fall < 0.f ? std::min(-fall, soil) : (soil - carry) * 0.3f;
                for (const Dab& dab : dabs)
                    if (const int px = ix + dab.x, pz = iz + dab.z; px >= 0 && pz >= 0 && px < side && pz < side)
                        heights[index(px, pz)] += leave * dab.share / all;
                soil -= leave;
            }
            else
            {
                const float dig = std::min((carry - soil) * 0.3f, fall);
                for (const Dab& dab : dabs)
                    if (const int px = ix + dab.x, pz = iz + dab.z; px >= 0 && pz >= 0 && px < side && pz < side)
                    {
                        // Never below the water: that would leave a hole.
                        float& ground = heights[index(px, pz)];
                        const float part = std::min(dig * dab.share / all, std::max(ground - next, 0.f));
                        ground -= part;
                        soil += part;
                    }
            }
            speed = std::sqrt(std::max(speed * speed + fall * 4.f, 0.f));
            water *= 0.98f;
        }
    }
    for (float& h : heights)
        h *= scale;

    // Single drops leave grains behind: what the rain changed is smoothed a little. Where
    // it laid down soil, the ground itself becomes as even as a real valley floor.
    std::vector<float> change(heights.size()), even(heights.size()), blurred(heights.size());
    const auto smooth = [&](std::vector<float>& values, int passes) {
        const auto blur = [&](const std::vector<float>& from, std::vector<float>& to, int dx, int dz) {
            for (int z = 0; z < side; ++z)
                for (int x = 0; x < side; ++x)
                    to[index(x, z)] = from[index(x, z)] * 0.5f +
                        (from[index(std::max(x - dx, 0), std::max(z - dz, 0))] +
                         from[index(std::min(x + dx, side - 1), std::min(z + dz, side - 1))]) * 0.25f;
        };
        for (int pass = 0; pass < passes; ++pass)
        {
            blur(values, blurred, 1, 0);
            blur(blurred, values, 0, 1);
        }
    };
    for (size_t i = 0; i < heights.size(); ++i)
        change[i] = heights[i] - before[i];
    smooth(change, 3);
    for (size_t i = 0; i < heights.size(); ++i)
        even[i] = heights[i] = before[i] + change[i];
    smooth(even, 24);
    smooth(change, 12);   // where soil lies, without the grains
    for (size_t i = 0; i < heights.size(); ++i)
    {
        const float soil = std::clamp(change[i] / (cell * 0.5f), 0.f, 1.f);
        heights[i] += (even[i] - heights[i]) * soil * soil * (3.f - 2.f * soil);
    }

    // Scree: soil slides to lower neighbours until the slope holds. What one point loses
    // another gets. The order changes with every pass, so no direction is preferred.
    const float steepest = std::tan(std::clamp(scree, 5.f, 85.f) * 0.01745329f) * cell;
    constexpr int neighbours[4][2] = {{1, 0}, {0, 1}, {1, 1}, {-1, 1}};
    for (int pass = 0; pass < 400; ++pass)
    {
        float worst = 0.f;
        for (int line = 0; line < side; ++line)
            for (int column = 0; column < side; ++column)
            {
                const int x = (pass & 1) != 0 ? side - 1 - column : column;
                const int z = (pass & 2) != 0 ? side - 1 - line : line;
                for (int n = 0; n < 4; ++n)
                {
                    const int nx = x + neighbours[n][0], nz = z + neighbours[n][1];
                    if (nx < 0 || nx >= side || nz >= side)
                        continue;
                    float& p = heights[index(x, z)];
                    float& q = heights[index(nx, nz)];
                    const float fall = p - q;
                    const float over = std::fabs(fall) - (n < 2 ? steepest : steepest * 1.4142f);
                    if (over <= 0.f)
                        continue;
                    const float part = std::copysign(over * 0.5f, fall);
                    p -= part;
                    q += part;
                    worst = std::max(worst, over);
                }
            }
        if (worst < steepest * 0.02f)
            break;
    }
}

} // namespace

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
        gui.Choice("Tool", m_tool, {"Raise", "Lower", "Smooth", "Flatten", "Noise"});
        if (m_tool == Noise)
        {
            gui.Slider("Bump size", m_bumpSize, 1.f, 30.f);
            gui.Tooltip("Metres from bump to bump. Bumps smaller than about four cells are left out.");
        }
        gui.Slider("Radius", m_radius, 0.5f, 50.f);
        gui.Slider("Strength", m_strength, 0.1f, 20.f);

        gui.Header("Generate");
        gui.Slider("Height", m_hillHeight, 0.5f, 100.f);
        gui.Tooltip("Metres between the lowest and the highest ground, roughly.");
        gui.Slider("Hill size", m_hillSize, 5.f, 300.f);
        gui.Slider("Detail", m_detail, 1, 8);
        gui.Tooltip("1: soft hills only. More adds smaller and smaller bumps.");
        gui.Slider("Seed", m_seed, 1, 9999);
        gui.Tooltip("Every number gives another landscape, the same number always the same.");
        gui.Checkbox("Keep the present shape", m_keepShape);
        gui.Tooltip("Adds the hills to the terrain instead of replacing it.");
        if (gui.Button("Generate terrain", -1.f))
        {
            Generate();
            editor.SaveMesh(m_path, m_mesh, "Generate terrain");
        }

        gui.Header("Erosion");
        gui.Slider("Rain", m_rain, 0.1f, 4.f);
        gui.Slider("Steepest slope", m_scree, 10.f, 80.f);
        gui.Tooltip("Degrees. Steeper ground slides down.");
        if (gui.Button("Erode", -1.f))
        {
            ErodeAll();
            editor.SaveMesh(m_path, m_mesh, "Erode terrain");
        }
        gui.Tooltip("Water digs gullies and fills the valleys. Press again for older mountains.");

        gui.Header("Surface");
        if (gui.Asset("Material", m_material, ".mat") && !m_material.empty())
            editor.SetMaterial(m_entity, m_material);
        if (!editor.World().Get<engine::MeshColliderComponent>(m_entity) && gui.Button("Add collision", -1.f))
            editor.AddComponent(m_entity, "MeshColliderComponent");
        if (gui.Button(m_side <= kMaxCells / 2 + 1 ? "Smooth and refine" : "Smooth everything", -1.f))
        {
            Refine();
            editor.SaveMesh(m_path, m_mesh, "Smooth terrain");
        }
        gui.Tooltip("Rounds the surface and halves the cells. Removes edges and stripes in the light of a low sun.");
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
    static constexpr int kMaxCells = 400;   // per side; Refine() adds no cells beyond

    enum Tool { Raise, Lower, Smooth, Flatten, Noise };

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
        mesh.indices = GridIndices(side);
        if (editor.SaveMesh(path, mesh))
            if (const Entity entity = editor.CreateMesh(m_name, path, {}); entity.IsValid())
                editor.AddComponent(entity, "MeshColliderComponent");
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
                else if (tool == Noise)
                    p.y += amount * HillNoise(p.x, p.z, m_bumpSize, 3, static_cast<uint32_t>(m_seed), m_cell);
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

    void Generate()
    {
        // Centred on the present shape, or from 0 up.
        const float base = m_keepShape ? 0.f : 0.5f;
        for (Vec3& p : m_mesh.positions)
        {
            const float noise = HillNoise(p.x, p.z, m_hillSize, m_detail, static_cast<uint32_t>(m_seed), m_cell);
            p.y = (m_keepShape ? p.y : 0.f) + m_hillHeight * (base + 0.7f * noise);   // the sum of several noises rarely gets near 1
        }
        UpdateNormals(0, 0, m_side - 1, m_side - 1);
    }

    void ErodeAll()
    {
        std::vector<float> heights(m_mesh.positions.size());
        for (size_t i = 0; i < heights.size(); ++i)
            heights[i] = m_mesh.positions[i].y;
        Erode(heights, m_side, m_cell, m_rain, m_scree, static_cast<uint32_t>(m_seed) + 7919u * m_erosions++);
        for (size_t i = 0; i < heights.size(); ++i)
            m_mesh.positions[i].y = heights[i];
        UpdateNormals(0, 0, m_side - 1, m_side - 1);
    }

    // One step of cubic subdivision: the old points move to the smooth surface, new ones
    // go between them. Cells of one metre are so coarse that a low sun shows every
    // triangle. Above kMaxCells the points only get smoother. The border line of the
    // terrain is smoothed along itself only.
    void Refine()
    {
        const int old = m_side;
        const int step = old <= kMaxCells / 2 + 1 ? 2 : 1;
        const int side = (old - 1) * step + 1;
        const auto count = [](int a, int b) { return static_cast<size_t>(a) * static_cast<size_t>(b); };
        // Value i of a smoothed row: read(k) gives its old values.
        const auto value = [&](int i, auto&& read) {
            const int k = i / step;
            if (i % step != 0)
                return (read(k) + read(k + 1)) * 0.5f;
            return k == 0 || k == old - 1 ? read(k) : (read(k - 1) + read(k) * 6.f + read(k + 1)) * 0.125f;
        };
        std::vector<float> rows(count(side, old));   // smoothed along x, then along z
        for (int z = 0; z < old; ++z)
            for (int x = 0; x < side; ++x)
                rows[count(z, side) + static_cast<size_t>(x)] = value(x, [&](int k) { return At(k, z).y; });

        const Vec3 corner = m_mesh.positions.front();
        const bool textured = m_mesh.uvs.size() == m_mesh.positions.size();
        const auto uv = textured ? m_mesh.uvs.front() : Vec2{};
        const auto uvEnd = textured ? m_mesh.uvs.back() : Vec2{};
        m_cell /= static_cast<float>(step);
        m_side = side;
        m_mesh.positions.resize(count(side, side));
        m_mesh.normals.resize(count(side, side));
        m_mesh.uvs.resize(textured ? count(side, side) : 0u);
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x)
            {
                At(x, z) = {corner.x + x * m_cell, value(z, [&](int k) { return rows[count(k, side) + static_cast<size_t>(x)]; }),
                            corner.z + z * m_cell};
                if (textured)
                    m_mesh.uvs[count(z, side) + static_cast<size_t>(x)] = {
                        uv.x + (uvEnd.x - uv.x) * x / static_cast<float>(side - 1),
                        uv.y + (uvEnd.y - uv.y) * z / static_cast<float>(side - 1)};
            }
        m_mesh.colors.clear();
        m_mesh.indices = GridIndices(side);
        UpdateNormals(0, 0, side - 1, side - 1);
    }

    static std::vector<uint32_t> GridIndices(int side)
    {
        std::vector<uint32_t> indices;
        for (int z = 0; z + 1 < side; ++z)
            for (int x = 0; x + 1 < side; ++x)
            {
                const uint32_t a = static_cast<uint32_t>(z * side + x), b = a + static_cast<uint32_t>(side);
                indices.insert(indices.end(), {a, b, a + 1u, a + 1u, b, b + 1u});
            }
        return indices;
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
        UpdateDiagonals(x0 - 1, z0 - 1, x1, z1);
    }

    // Splits every cell along the diagonal whose ends face more alike. With all of them in
    // one direction, hollows and ridges across it showed diamonds in the light of a low sun.
    void UpdateDiagonals(int x0, int z0, int x1, int z1)
    {
        const size_t side = static_cast<size_t>(m_side);
        if (m_mesh.indices.size() != (side - 1u) * (side - 1u) * 6u || m_mesh.normals.size() != side * side)
            return;   // not the order of GridIndices
        const auto turn = [&](uint32_t p, uint32_t q) {
            const Vec3 d = m_mesh.normals[p] - m_mesh.normals[q];
            return d.x * d.x + d.y * d.y + d.z * d.z;
        };
        for (int z = std::max(z0, 0); z <= std::min(z1, m_side - 2); ++z)
            for (int x = std::max(x0, 0); x <= std::min(x1, m_side - 2); ++x)
            {
                const uint32_t a = static_cast<uint32_t>(z * m_side + x), b = a + static_cast<uint32_t>(m_side);
                const std::array<uint32_t, 6> cell = turn(a, b + 1u) < turn(a + 1u, b)
                    ? std::array<uint32_t, 6>{a, b, b + 1u, a, b + 1u, a + 1u}
                    : std::array<uint32_t, 6>{a, b, a + 1u, a + 1u, b, b + 1u};
                std::copy(cell.begin(), cell.end(),
                          m_mesh.indices.begin() + static_cast<std::ptrdiff_t>((static_cast<size_t>(z) * (side - 1u) + static_cast<size_t>(x)) * 6u));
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
    int m_cells = 200;
    bool m_paint = true;
    int m_tool = Raise;
    float m_radius = 6.f;
    float m_strength = 4.f;
    float m_bumpSize = 6.f;
    float m_hillHeight = 15.f;
    float m_hillSize = 50.f;
    int m_detail = 5;
    int m_seed = 1;
    bool m_keepShape = false;
    float m_rain = 1.f;
    float m_scree = 40.f;
    uint32_t m_erosions = 0;   // so that every press rains elsewhere

    Entity m_entity{};
    std::string m_path;
    Mesh m_mesh;
    int m_side = 0;        // points per side; 0: not read yet
    float m_cell = 1.f;
    bool m_stroke = false;
    float m_flatHeight = 0.f;
};
NYX_EDITOR_WINDOW(TerrainEditor, "Tools/Terrain Editor")
