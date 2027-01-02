// =============================================================================
// NYXAITH Engine - addons/editor/EditorSurfaceSnap.cpp
// Key G: the selection snaps to the nearest object along one axis, x, y or z. The axis is
// the gizmo arrow clicked last, without one it is y.
//
// Measured are the drawn triangles, not the boxes around the objects: both sides are
// rasterized onto the plane across the axis, and the smallest gap of all cells is the way
// the object can move until it touches.
// =============================================================================
#include "addons/editor/EditorUIInternal.hpp"
#include "addons/editor/EditorCommands.hpp"
#include "addons/mesh_renderer/MeshSceneQueries.hpp"
#include "ecs/HierarchyState.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <unordered_map>
#include <unordered_set>

namespace engine::renderer::addons::editor::detail {
namespace {

constexpr int   kCells = 128;            // per side of the object's outline
constexpr float kTouching = 1e-3f;       // m
constexpr float kMaxDistance = 200.f;    // m
constexpr float kFar = std::numeric_limits<float>::max();

using Triangle = std::array<math::Vec3, 3>;

// x and y lie across the axis, z along it.
struct AxisFrame
{
    math::Vec3 right, up, axis;
    explicit AxisFrame(const math::Vec3& direction) : axis(direction.Normalized())
    {
        const math::Vec3 other = std::abs(axis.y) < 0.9f ? math::Vec3{0.f, 1.f, 0.f} : math::Vec3{1.f, 0.f, 0.f};
        right = math::Vec3::Cross(other, axis).Normalized();
        up = math::Vec3::Cross(axis, right);
    }
    math::Vec3 To(const math::Vec3& p) const
    {
        return {math::Vec3::Dot(p, right), math::Vec3::Dot(p, up), math::Vec3::Dot(p, axis)};
    }
};

struct Box
{
    math::Vec3 min{kFar, kFar, kFar}, max{-kFar, -kFar, -kFar};
    void Add(const math::Vec3& p)
    {
        min = {std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
        max = {std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
    }
};

template<typename Visit>
void ForEachBoxTriangle(const AxisFrame& frame, const BoundsComponent& bounds, float minExtent, const Visit& visit)
{
    const math::Vec3 e{std::max(bounds.extentsWorld.x, minExtent), std::max(bounds.extentsWorld.y, minExtent),
                       std::max(bounds.extentsWorld.z, minExtent)};
    math::Vec3 p[8];
    for (int i = 0; i < 8; ++i)
        p[i] = frame.To(bounds.centerWorld + math::Vec3{i & 1 ? e.x : -e.x, i & 2 ? e.y : -e.y, i & 4 ? e.z : -e.z});
    constexpr int faces[6][4] = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
    for (const auto& f : faces)
    {
        visit(Triangle{p[f[0]], p[f[1]], p[f[2]]});
        visit(Triangle{p[f[0]], p[f[2]], p[f[3]]});
    }
}

// The triangles of one entity as they are drawn, in the frame of the axis. An entity with
// bounds but no loaded mesh counts as its box.
template<typename Visit>
void ForEachTriangle(const EditorFrameContext& ctx, const AxisFrame& frame, EntityID entity, const Visit& visit)
{
    const auto& world = std::as_const(ctx.world);
    const auto* bounds = world.Get<BoundsComponent>(entity);
    const auto* transform = world.Get<WorldTransformComponent>(entity);
    // Sprites are flat; in the 2D view their outline is what counts.
    if (ctx.state.viewport2D || !mesh_renderer::MeshSceneQueries::HasLoadedTriangleMeshForEntity(world, ctx.registry, entity))
    {
        if (bounds)
            ForEachBoxTriangle(frame, *bounds, 0.005f, visit);
        return;
    }
    if (!transform)
        return;
    const auto* asset = ctx.registry.meshes.Get(world.Get<MeshComponent>(entity)->mesh);
    const auto* skin = world.Get<SkinComponent>(entity);
    const auto* palette = skin && !skin->bonePalette.empty() ? &skin->bonePalette : nullptr;
    std::vector<math::Vec3> points;
    for (const auto& submesh : asset->submeshes)
    {
        const auto count = static_cast<uint32_t>(submesh.positions.size() / 3u);
        points.resize(count);
        for (uint32_t v = 0u; v < count; ++v)
            points[v] = frame.To(mesh_renderer::MeshSceneQueries::DrawnVertexWorld(
                submesh, v, transform->matrix, palette, skin ? skin->skeletonToMesh : math::Mat4::Identity()));
        const size_t corners = submesh.indices.empty() ? count : submesh.indices.size();
        for (size_t i = 0; i + 2u < corners; i += 3u)
        {
            uint32_t v[3];
            for (size_t k = 0; k < 3u; ++k)
                v[k] = submesh.indices.empty() ? static_cast<uint32_t>(i + k) : submesh.indices[i + k];
            if (v[0] < count && v[1] < count && v[2] < count)
                visit(Triangle{points[v[0]], points[v[1]], points[v[2]]});
        }
    }
}

// The cells over the object's outline.
struct Outline
{
    Box box;
    float cellX = 1.f, cellY = 1.f;

    explicit Outline(const Box& b) : box(b), cellX((b.max.x - b.min.x) / kCells), cellY((b.max.y - b.min.y) / kCells) {}

    // visit(cell, z) for each cell centre the triangle covers.
    template<typename Visit>
    void Rasterize(const Triangle& t, const Visit& visit) const
    {
        const auto& [a, b, c] = t;
        const float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        if (std::abs(area) < 1e-12f)
            return;   // parallel to the axis
        const auto range = [](float lo, float hi, float origin, float cell, int& first, int& last) {
            first = static_cast<int>(std::clamp(std::ceil((lo - origin) / cell - 0.5f), 0.f, static_cast<float>(kCells)));
            last = static_cast<int>(std::clamp(std::floor((hi - origin) / cell - 0.5f), -1.f, static_cast<float>(kCells - 1)));
        };
        int x0, x1, y0, y1;
        range(std::min({a.x, b.x, c.x}), std::max({a.x, b.x, c.x}), box.min.x, cellX, x0, x1);
        range(std::min({a.y, b.y, c.y}), std::max({a.y, b.y, c.y}), box.min.y, cellY, y0, y1);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
            {
                const float px = box.min.x + (static_cast<float>(x) + 0.5f) * cellX;
                const float py = box.min.y + (static_cast<float>(y) + 0.5f) * cellY;
                const float u = ((px - a.x) * (c.y - a.y) - (py - a.y) * (c.x - a.x)) / area;
                const float v = ((b.x - a.x) * (py - a.y) - (b.y - a.y) * (px - a.x)) / area;
                if (u >= -1e-5f && v >= -1e-5f && u + v <= 1.00001f)
                    visit(static_cast<size_t>(y * kCells + x), a.z + (b.z - a.z) * u + (c.z - a.z) * v);
            }
    }
};

// How far the object moves along the axis until it touches the nearest other object.
// 0: nothing there, or it touches already and the other side is free.
float DistanceToNearest(const EditorFrameContext& ctx, const AxisFrame& frame, std::span<const EntityID> parts,
                        const math::Vec3& position, std::span<const EntityID> others)
{
    Box box;
    std::vector<Triangle> triangles;
    for (const EntityID part : parts)
        ForEachTriangle(ctx, frame, part, [&](const Triangle& t) {
            triangles.push_back(t);
            for (const auto& p : t)
                box.Add(p);
        });
    // Lights and empty objects have no surface: their position lands on the other one.
    // A flat object seen from its edge counts as its thin box.
    constexpr float thin = 0.005f;
    const bool point = triangles.empty();
    if (point)
        box.Add(frame.To(position));
    const bool flat = !point && (box.max.x - box.min.x < thin || box.max.y - box.min.y < thin);
    if (point || flat)
    {
        const auto widen = [](float& lo, float& hi) { if (hi - lo < thin) { const float m = (lo + hi) * 0.5f; lo = m - thin * 0.5f; hi = m + thin * 0.5f; } };
        widen(box.min.x, box.max.x);
        widen(box.min.y, box.max.y);
    }

    const Outline outline(box);
    constexpr size_t cells = static_cast<size_t>(kCells) * kCells;
    const bool solid = point || flat;
    std::vector<float> low(cells, solid ? box.min.z : kFar), high(cells, solid ? box.max.z : -kFar);
    for (const auto& t : triangles)
        outline.Rasterize(t, [&](size_t cell, float z) {
            low[cell] = std::min(low[cell], z);
            high[cell] = std::max(high[cell], z);
        });

    // The ground inside the lower half of the object: it is stuck and has to come up. Only
    // downwards, and only the lower half, so that a chair stays under its table.
    const bool upright = std::abs(frame.axis.y) > 0.7f;
    const float downward = frame.axis.y > 0.f ? -1.f : 1.f;
    const float middle = (box.min.z + box.max.z) * 0.5f;
    float ahead = kFar, behind = kFar, stuck = 0.f;
    for (const EntityID other : others)
    {
        if (const auto* bounds = std::as_const(ctx.world).Get<BoundsComponent>(other); bounds && !ctx.state.viewport2D)
        {
            const math::Vec3 c = frame.To(bounds->centerWorld);
            const float r = std::max(bounds->boundingSphere, bounds->extentsWorld.Length());
            if (c.x + r < box.min.x || c.x - r > box.max.x || c.y + r < box.min.y || c.y - r > box.max.y)
                continue;   // beside the object
        }
        ForEachTriangle(ctx, frame, other, [&](const Triangle& t) {
            outline.Rasterize(t, [&](size_t cell, float z) {
                if (low[cell] > high[cell])
                    return;
                const float forward = z - high[cell], back = low[cell] - z;
                if (forward > -kTouching)
                    ahead = std::min(ahead, std::max(forward, 0.f));
                if (back > -kTouching)
                    behind = std::min(behind, std::max(back, 0.f));
                if (!upright || point)
                    return;
                const float bottomGap = downward > 0.f ? forward : back;
                if (bottomGap < -kTouching && (z - middle) * downward > 0.f)
                    stuck = std::min(stuck, bottomGap);
            });
        });
    }
    if (stuck < 0.f)
        return stuck * downward;

    // What it touches already is not the nearest other object: G again goes to the far side.
    const bool canAhead = ahead > kTouching && ahead < kMaxDistance;
    const bool canBehind = behind > kTouching && behind < kMaxDistance;
    if (canAhead && (!canBehind || ahead < behind))
        return ahead;
    return canBehind ? -behind : 0.f;
}

} // namespace

// A new selection starts without a clicked arrow.
void UpdateSnapAxis(EditorFrameContext& ctx)
{
    EditorState& st = ctx.state;
    if (st.snapAxisEntity == st.selectedEntity)
        return;
    st.snapAxisEntity = st.selectedEntity;
    st.snapAxis = -1;
}

void SnapEntityToSurface(EditorFrameContext& ctx)
{
    EditorState& st = ctx.state;
    const auto& world = std::as_const(ctx.world);
    const auto selection = GetSelectedEntities(ctx);
    const std::unordered_set<EntityID> selected(selection.begin(), selection.end());
    const auto rootOf = [&](EntityID entity) {
        EntityID root = NULL_ENTITY;
        for (uint32_t depth = 0u; world.IsAlive(entity) && depth < 1024u; ++depth)
        {
            if (selected.contains(entity))
                root = entity;
            const auto* parent = world.Get<ParentComponent>(entity);
            if (!parent)
                break;
            entity = parent->parent;
        }
        return root;
    };

    // Moved are the topmost selected objects with everything below them; the rest is in the way.
    std::unordered_map<EntityID, std::vector<EntityID>> moved;
    std::vector<EntityID> others;
    ctx.world.ForEachAlive([&](EntityID entity) {
        if ((!world.Has<BoundsComponent>(entity) && !world.Has<MeshComponent>(entity)) || IsEditorRuntimeEntity(ctx, entity) ||
            !IsEntityActiveInHierarchy(world, entity) || !IsEntityVisibleInHierarchy(world, entity))
            return;
        if (const EntityID root = rootOf(entity); root.IsValid())
            moved[root].push_back(entity);
        else if (IsScenePickEntity(world, entity))
            others.push_back(entity);
    });

    const int axis = st.snapAxis >= 0 && st.snapAxis < 3 ? st.snapAxis : 1;
    std::vector<std::pair<EntityID, math::Vec3>> targets;
    math::Vec3 shift{};
    std::vector<EditorComponentTarget> edits;
    for (const EntityID entity : selection)
    {
        const auto* transform = world.Get<WorldTransformComponent>(entity);
        if (rootOf(entity) != entity || !transform || !world.Has<TransformComponent>(entity))
            continue;
        math::Vec3 direction{axis == 0 ? 1.f : 0.f, axis == 1 ? 1.f : 0.f, axis == 2 ? 1.f : 0.f};
        // As the arrows are drawn. Without a clicked arrow it is straight down.
        if (st.snapAxis >= 0 && selection.size() == 1u && st.transformSpace == EditorTransformSpace::Local)
            direction = transform->rotation.Rotate(direction);
        const AxisFrame frame(direction);
        const float distance = DistanceToNearest(ctx, frame, moved[entity], transform->position, others);
        if (distance == 0.f)
            continue;
        targets.emplace_back(entity, transform->position + frame.axis * distance);
        shift = shift + frame.axis * distance;
        edits.push_back({entity, ComponentTypeID<TransformComponent>::Get()});
    }
    if (targets.empty())
        return;

    EditComponents(ctx, "history.position", edits, [&] {
        for (const auto& [entity, position] : targets)
            SetWorldPosition(ctx, entity, *ctx.world.Get<TransformComponent>(entity), position);
    });
    if (st.multiSelection.size() >= 2u)
        st.multiSelectionPivot = st.multiSelectionPivot + shift * (1.f / static_cast<float>(selection.size()));
}

} // namespace engine::renderer::addons::editor::detail
