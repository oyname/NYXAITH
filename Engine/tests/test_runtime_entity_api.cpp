// Opt-in integration test of the nyx.h entity API against the real runtime:
// lifetime, names, hierarchy, transform, visibility/activity, layers, tags,
// cameras and lights. Start from the repository directory; the DX11 window
// stays hidden. The checks document the current behaviour of the wrapper.
#include "nyx.h"
#include "addons/camera/CameraComponents.hpp"
#include "addons/lighting/LightingComponents.hpp"
#include "addons/mesh_renderer/MeshRendererComponents.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

using engine::math::Quat;
using engine::math::Vec3;

bool Near(float a, float b, float tolerance = 1.0e-3f)
{
    return std::fabs(a - b) <= tolerance;
}

bool NearVec(const Vec3& a, const Vec3& b, float tolerance = 1.0e-3f)
{
    return Near(a.x, b.x, tolerance) && Near(a.y, b.y, tolerance) && Near(a.z, b.z, tolerance);
}

// Same rotation (q and -q are equal).
bool SameRotation(const Quat& a, const Quat& b)
{
    const float dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    return std::fabs(std::fabs(dot) - 1.0f) <= 1.0e-3f;
}

Vec3 WorldPosition(LPENTITY entity)
{
    const auto* wt = Nyx::GetComponent<engine::WorldTransformComponent>(entity);
    return wt ? wt->position : Vec3{-9999.f, -9999.f, -9999.f};
}

Vec3 LocalPosition(LPENTITY entity)
{
    const auto* tr = Nyx::GetComponent<engine::TransformComponent>(entity);
    return tr ? tr->localPosition : Vec3{-9999.f, -9999.f, -9999.f};
}

// Engine convention: local -Z is forward.
Vec3 Forward(LPENTITY entity)
{
    const auto* tr = Nyx::GetComponent<engine::TransformComponent>(entity);
    return tr ? tr->localRotation.Rotate(Vec3{0.f, 0.f, -1.f}) : Vec3{};
}

// Forward / right from the stored world rotation (valid after a transform update).
Vec3 WorldForward(LPENTITY entity)
{
    const auto* wt = Nyx::GetComponent<engine::WorldTransformComponent>(entity);
    return wt ? wt->rotation.Rotate(Vec3{0.f, 0.f, -1.f}) : Vec3{};
}

Vec3 WorldRight(LPENTITY entity)
{
    const auto* wt = Nyx::GetComponent<engine::WorldTransformComponent>(entity);
    return wt ? wt->rotation.Rotate(Vec3{1.f, 0.f, 0.f}) : Vec3{};
}

Quat EulerToQuat(const Vec3& eulerDeg)
{
    return Quat::FromEulerDeg(eulerDeg.x, eulerDeg.y, eulerDeg.z);
}

LPENTITY CreateTriangleEntity(const char* name)
{
    // Bounds [-1, 1] on every axis.
    static const Nyx::MeshVertex vertices[3] = {
        {{-1.f, -1.f, -1.f}, {}, {0.f, 0.f}, {1.f, 1.f, 1.f, 1.f}},
        {{ 1.f, -1.f,  1.f}, {}, {1.f, 0.f}, {1.f, 1.f, 1.f, 1.f}},
        {{ 0.f,  1.f,  0.f}, {}, {0.5f, 1.f}, {1.f, 1.f, 1.f, 1.f}},
    };
    Nyx::MeshData data{};
    data.name = name;
    data.vertices = vertices;
    data.vertexCount = 3u;
    return Nyx::CreateMeshEntity(data);
}

} // namespace

int main()
{
    int failures = 0;
    const auto check = [&](bool ok, const char* message) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
        if (!ok) ++failures;
    };

    // --- Before Graphics(): no world -------------------------------------------
    check(!Nyx::CreateEntity("Early").IsValid(), "CreateEntity before Graphics returns null");
    check(!Nyx::IsAlive(NULL_LPENTITY), "IsAlive before Graphics is false");
    check(!Nyx::FindEntity("Early").IsValid() && !Nyx::FindEntityByTag("x").IsValid(),
          "FindEntity / FindEntityByTag before Graphics return null");
    check(!Nyx::GetMainCamera().IsValid(), "GetMainCamera before Graphics returns null");
    check(!Nyx::CreateCamera("EarlyCam").IsValid() && !Nyx::CreatePointLight("EarlyLight").IsValid(),
          "camera / light creators before Graphics return null");
    check(std::strcmp(Nyx::GetName(NULL_LPENTITY), "") == 0 && std::strcmp(Nyx::GetTag(NULL_LPENTITY), "") == 0,
          "GetName / GetTag before Graphics return empty");
    check(Nyx::GetLayer(NULL_LPENTITY) == engine::renderer::LAYER_DEFAULT &&
          Nyx::GetCameraLayers(NULL_LPENTITY) == engine::renderer::LAYER_ALL,
          "GetLayer / GetCameraLayers before Graphics return defaults");

    const auto sourceRoot = std::filesystem::path(__FILE__).parent_path().parent_path();
    Nyx::SetAssetRoot(sourceRoot / "../Examples/projects/DemoProject/Assets");
    Nyx::GraphicsConfig config{};
    config.backend = Nyx::Renderer::DX11;
    config.visible = false;
    config.audioDevice = false;
    config.enableForwardPlus = false;
    config.enableGtao = false;
    config.width = 64;
    config.height = 64;
    if (!Nyx::Graphics(config))
        return 2;

    // --- Create / IsAlive / components of a new entity -------------------------
    const LPENTITY plain = Nyx::CreateEntity("Plain");
    check(plain.IsValid() && Nyx::IsAlive(plain), "CreateEntity returns a live entity");
    check(Nyx::HasComponent<engine::TransformComponent>(plain) &&
          Nyx::HasComponent<engine::WorldTransformComponent>(plain) &&
          Nyx::HasComponent<engine::ActiveComponent>(plain) &&
          Nyx::HasComponent<engine::NameComponent>(plain),
          "new entity has transform, world transform, active and name components");
    check(!Nyx::HasComponent<engine::VisibilityComponent>(plain), "new entity has no VisibilityComponent");
    const LPENTITY unnamed = Nyx::CreateEntity(nullptr);
    check(unnamed.IsValid() && !Nyx::HasComponent<engine::NameComponent>(unnamed) &&
          std::strcmp(Nyx::GetName(unnamed), "") == 0,
          "CreateEntity(nullptr) has no NameComponent and an empty name");
    const LPENTITY emptyName = Nyx::CreateEntity("");
    check(emptyName.IsValid() && !Nyx::HasComponent<engine::NameComponent>(emptyName),
          "CreateEntity(\"\") has no NameComponent");
    check(!Nyx::IsAlive(NULL_LPENTITY), "IsAlive(null) is false");

    // --- Names and FindEntity ---------------------------------------------------
    check(std::strcmp(Nyx::GetName(plain), "Plain") == 0, "GetName returns the creation name");
    check(Nyx::SetName(plain, "Renamed") && std::strcmp(Nyx::GetName(plain), "Renamed") == 0, "SetName renames");
    check(Nyx::SetName(unnamed, "LateName") && Nyx::HasComponent<engine::NameComponent>(unnamed) &&
          std::strcmp(Nyx::GetName(unnamed), "LateName") == 0,
          "SetName adds a NameComponent when missing");
    check(Nyx::SetName(emptyName, nullptr) && Nyx::HasComponent<engine::NameComponent>(emptyName) &&
          std::strcmp(Nyx::GetName(emptyName), "") == 0,
          "SetName(nullptr) stores an empty name");
    check(Nyx::FindEntity("Renamed") == plain, "FindEntity finds by name");
    check(!Nyx::FindEntity("Plain").IsValid(), "FindEntity does not find the old name");
    check(!Nyx::FindEntity(nullptr).IsValid() && !Nyx::FindEntity("NoSuchEntity").IsValid(),
          "FindEntity(null / unknown) returns null");
    check(!Nyx::SetName(NULL_LPENTITY, "x"), "SetName on null entity fails");

    // --- Hierarchy: SetParent, FindChild, CountChildren, GetChild --------------
    const LPENTITY root = Nyx::CreateEntity("Root");
    const LPENTITY childA = Nyx::CreateEntity("ChildA");
    const LPENTITY childB = Nyx::CreateEntity("ChildB");
    const LPENTITY grandChild = Nyx::CreateEntity("GrandChild");
    check(Nyx::CountChildren(root) == 0 && !Nyx::GetChild(root, 0).IsValid(), "root starts without children");
    check(Nyx::SetParent(childA, root, false) && Nyx::SetParent(childB, root, false) &&
          Nyx::SetParent(grandChild, childA, false),
          "SetParent builds a three-level hierarchy");
    check(Nyx::CountChildren(root) == 2 && Nyx::CountChildren(childA) == 1 && Nyx::CountChildren(childB) == 0,
          "CountChildren counts direct children only");
    check(Nyx::GetChild(root, 0) == childA && Nyx::GetChild(root, 1) == childB, "GetChild in insertion order");
    check(!Nyx::GetChild(root, 2).IsValid() && !Nyx::GetChild(root, -1).IsValid(),
          "GetChild out of range / negative returns null");
    check(Nyx::FindChild(root, "GrandChild") == grandChild, "FindChild searches recursively");
    check(Nyx::FindChild(root, "Root") == root, "FindChild also matches the root itself");
    check(!Nyx::FindChild(root, "Missing").IsValid() && !Nyx::FindChild(root, nullptr).IsValid(),
          "FindChild(missing / null name) returns null");
    check(!Nyx::FindChild(childB, "GrandChild").IsValid(), "FindChild does not search siblings");
    check(!Nyx::SetParent(root, grandChild, true), "SetParent rejects a cycle (parent under own descendant)");
    check(!Nyx::SetParent(root, root, true), "SetParent rejects self-parenting");
    check(!Nyx::SetParent(childA, NULL_LPENTITY, true) && !Nyx::SetParent(NULL_LPENTITY, root, true),
          "SetParent rejects null entities");
    check(Nyx::CountChildren(root) == 2 && Nyx::CountChildren(grandChild) == 0,
          "rejected SetParent leaves the hierarchy unchanged");

    // Re-parenting moves the child between parents.
    check(Nyx::SetParent(grandChild, childB, false), "re-parent grand child to ChildB");
    check(Nyx::CountChildren(childA) == 0 && Nyx::CountChildren(childB) == 1 && Nyx::GetChild(childB, 0) == grandChild,
          "re-parenting removes the child from the old parent");
    check(Nyx::Detach(grandChild, false) && Nyx::CountChildren(childB) == 0 &&
          !Nyx::HasComponent<engine::ParentComponent>(grandChild),
          "Detach removes the parent link");
    check(Nyx::Detach(grandChild, true), "Detach of an entity without parent succeeds");
    check(!Nyx::Detach(NULL_LPENTITY, true), "Detach of null entity fails");

    // --- SetParent / Detach with and without keepWorldTransform -----------------
    const LPENTITY tParent = Nyx::CreateEntity("TParent");
    const LPENTITY tChild = Nyx::CreateEntity("TChild");
    Nyx::SetPosition(tParent, 10.f, 0.f, 0.f);
    Nyx::SetScale(tParent, 2.f);
    Nyx::SetPosition(tChild, 1.f, 0.f, 0.f);
    check(Nyx::SetParent(tChild, tParent, false), "SetParent without keepWorldTransform");
    check(NearVec(LocalPosition(tChild), {1.f, 0.f, 0.f}), "without keepWorldTransform the local position stays");
    check(NearVec(WorldPosition(tChild), {12.f, 0.f, 0.f}), "without keepWorldTransform the world position follows the parent");
    check(Nyx::Detach(tChild, true), "Detach with keepWorldTransform");
    check(NearVec(WorldPosition(tChild), {12.f, 0.f, 0.f}) && NearVec(LocalPosition(tChild), {12.f, 0.f, 0.f}),
          "Detach with keepWorldTransform keeps the world position");
    {
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(tChild);
        check(tr && NearVec(tr->localScale, {2.f, 2.f, 2.f}), "Detach with keepWorldTransform keeps the inherited world scale");
    }

    Nyx::SetRotationEulerDeg(tParent, 0.f, 90.f, 0.f);
    Nyx::SetPosition(tChild, 13.f, 2.f, -3.f);
    check(Nyx::SetParent(tChild, tParent, true), "SetParent with keepWorldTransform (rotated, scaled parent)");
    check(NearVec(WorldPosition(tChild), {13.f, 2.f, -3.f}), "keepWorldTransform keeps the world position");
    {
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(tChild);
        // World scale 2 (kept from the Detach above) divided by the parent scale 2.
        check(tr && NearVec(tr->localScale, {1.f, 1.f, 1.f}), "keepWorldTransform divides the scale by the parent scale");
    }
    check(Nyx::Detach(tChild, false), "Detach without keepWorldTransform");
    check(NearVec(WorldPosition(tChild), LocalPosition(tChild)),
          "after Detach without keepWorldTransform the world position equals the local one");

    // --- Destroy ------------------------------------------------------------------
    check(Nyx::DestroyEntity(root), "DestroyEntity of a parent");
    check(!Nyx::IsAlive(root) && !Nyx::IsAlive(childA) && !Nyx::IsAlive(childB),
          "destroying a parent destroys its children");
    check(Nyx::IsAlive(grandChild), "detached former grand child survives");
    check(!Nyx::DestroyEntity(root), "DestroyEntity of a dead entity fails");
    check(!Nyx::DestroyEntity(NULL_LPENTITY), "DestroyEntity of null fails");
    check(!Nyx::SetPosition(childA, 1.f, 2.f, 3.f) && !Nyx::SetName(childA, "x") &&
          !Nyx::SetTag(childA, "x") && !Nyx::SetVisible(childA, false, true) &&
          !Nyx::SetActive(childA, false, true) && !Nyx::SetScale(childA, 2.f) &&
          !Nyx::SetRotationEulerDeg(childA, 1.f, 2.f, 3.f) && !Nyx::MoveEntity(childA, 1.f, 0.f, 0.f) &&
          !Nyx::TurnEntity(childA, 1.f, 0.f, 0.f) && !Nyx::LookAt(childA, Vec3{0.f, 0.f, -1.f}) &&
          !Nyx::SetParent(childA, grandChild, true) && !Nyx::SetParent(grandChild, childA, true) &&
          !Nyx::Detach(childA, true) && !Nyx::SetLayer(childA, 2u) && !Nyx::SetCameraLayers(childA, 2u),
          "setters reject a destroyed entity");
    check(std::strcmp(Nyx::GetName(childA), "") == 0 && Nyx::CountChildren(root) == 0 &&
          !Nyx::GetChild(root, 0).IsValid() && !Nyx::FindChild(root, "ChildA").IsValid() &&
          !Nyx::FindEntity("ChildA").IsValid(),
          "getters return empty values for a destroyed entity");
    {
        Vec3 c{}, e{};
        float s = 0.f;
        check(!Nyx::GetWorldBounds(childA, c, e, s), "GetWorldBounds rejects a destroyed entity");
    }

    // --- Transform setters ----------------------------------------------------------
    const LPENTITY mover = Nyx::CreateEntity("Mover");
    check(Nyx::SetPosition(mover, Vec3{1.f, 2.f, 3.f}) && NearVec(LocalPosition(mover), {1.f, 2.f, 3.f}),
          "SetPosition(Vec3)");
    check(Nyx::SetPosition(mover, 4.f, 5.f, 6.f) && NearVec(LocalPosition(mover), {4.f, 5.f, 6.f}),
          "SetPosition(x, y, z)");
    check(Nyx::SetRotationEulerDeg(mover, 0.f, 90.f, 0.f), "SetRotationEulerDeg yaw 90");
    {
        const Vec3 expectedOffset = Quat::FromEulerDeg(0.f, 90.f, 0.f).Rotate(Vec3{0.f, 0.f, -2.f});
        check(Nyx::MoveEntity(mover, 0.f, 0.f, -2.f) &&
              NearVec(LocalPosition(mover), Vec3{4.f, 5.f, 6.f} + expectedOffset),
              "MoveEntity moves along the local rotation");
        check(!NearVec(expectedOffset, {0.f, 0.f, -2.f}), "MoveEntity offset differs from the unrotated one");
    }
    check(Nyx::TurnEntity(mover, 10.f, 0.f, 0.f), "TurnEntity");
    {
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(mover);
        const Quat expected = (Quat::FromEulerDeg(0.f, 90.f, 0.f) * Quat::FromEulerDeg(10.f, 0.f, 0.f)).Normalized();
        check(tr && SameRotation(tr->localRotation, expected), "TurnEntity multiplies the local rotation on the right");
    }
    {
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(mover);
        check(Nyx::SetScale(mover, Vec3{1.f, 2.f, 3.f}) && tr && NearVec(tr->localScale, {1.f, 2.f, 3.f}), "SetScale(Vec3)");
        check(Nyx::SetScale(mover, 4.f, 5.f, 6.f) && tr && NearVec(tr->localScale, {4.f, 5.f, 6.f}), "SetScale(x, y, z)");
        check(Nyx::SetScale(mover, 7.f) && tr && NearVec(tr->localScale, {7.f, 7.f, 7.f}), "SetScale(uniform)");
    }

    // GetRotationEulerDeg returns the current world rotation, also right after a
    // setter and before the next transform update (frame).
    const LPENTITY rot = Nyx::CreateEntity("Rot");
    Nyx::SetRotationEulerDeg(rot, 20.f, 30.f, 0.f);
    check(SameRotation(EulerToQuat(Nyx::GetRotationEulerDeg(rot)), Quat::FromEulerDeg(20.f, 30.f, 0.f)),
          "GetRotationEulerDeg right after SetRotationEulerDeg returns the new rotation");
    Nyx::TurnEntity(rot, 0.f, 15.f, 0.f);
    check(SameRotation(EulerToQuat(Nyx::GetRotationEulerDeg(rot)),
                       (Quat::FromEulerDeg(20.f, 30.f, 0.f) * Quat::FromEulerDeg(0.f, 15.f, 0.f)).Normalized()),
          "GetRotationEulerDeg right after TurnEntity returns the turned rotation");
    check(NearVec(Nyx::GetRotationEulerDeg(NULL_LPENTITY), {0.f, 0.f, 0.f}), "GetRotationEulerDeg(null) is zero");

    // Round trip through the Euler angles, including gimbal lock (|pitch| = 90):
    // FromEulerDeg(GetRotationEulerDeg()) is the same rotation as the one set
    // (compared by rotating two axis vectors; the angles themselves are not
    // unique at gimbal lock).
    {
        const Vec3 cases[] = {
            {90.f, 30.f, 0.f}, {-90.f, -120.f, 0.f}, {90.f, 0.f, 40.f}, {-90.f, 60.f, -25.f},
            {89.9f, 45.f, 10.f}, {-89.9f, -170.f, 35.f}, {89.99f, 100.f, 170.f}, {-89.95f, 20.f, -150.f},
            {89.5f, -30.f, 120.f}, {-89.f, 10.f, 179.f},
            {0.f, 0.f, 0.f}, {20.f, 30.f, 0.f}, {-30.f, 0.f, 10.f}, {10.f, -60.f, 25.f}, {45.f, 170.f, -100.f},
        };
        const LPENTITY eulerProbe = Nyx::CreateEntity("EulerProbe");
        for (const Vec3& c : cases)
        {
            Nyx::SetRotationEulerDeg(eulerProbe, c.x, c.y, c.z);
            const Vec3 e = Nyx::GetRotationEulerDeg(eulerProbe);
            const Quat expected = EulerToQuat(c);
            const Quat actual = EulerToQuat(e);
            const bool same = NearVec(actual.Rotate(Vec3{1.f, 0.f, 0.f}), expected.Rotate(Vec3{1.f, 0.f, 0.f})) &&
                              NearVec(actual.Rotate(Vec3{0.f, 0.f, 1.f}), expected.Rotate(Vec3{0.f, 0.f, 1.f}));
            char message[192];
            std::snprintf(message, sizeof(message),
                          "GetRotationEulerDeg round trip is the same rotation (%g, %g, %g) -> (%g, %g, %g)",
                          c.x, c.y, c.z, e.x, e.y, e.z);
            check(same, message);
        }
    }

    // Child under a rotated parent: GetRotationEulerDeg is the world rotation,
    // current right after the child's own setter. Compared with the frame below.
    const LPENTITY rotParent = Nyx::CreateEntity("RotParent");
    const LPENTITY rotChild = Nyx::CreateEntity("RotChild");
    Nyx::SetRotationEulerDeg(rotParent, 0.f, 90.f, 0.f);
    check(Nyx::SetParent(rotChild, rotParent, false), "rotated parent for GetRotationEulerDeg");
    Nyx::SetRotationEulerDeg(rotChild, 0.f, 30.f, 0.f);
    const Quat rotChildExpected = (Quat::FromEulerDeg(0.f, 90.f, 0.f) * Quat::FromEulerDeg(0.f, 30.f, 0.f)).Normalized();
    const Vec3 rotChildEulerBeforeFrame = Nyx::GetRotationEulerDeg(rotChild);
    check(SameRotation(EulerToQuat(rotChildEulerBeforeFrame), rotChildExpected),
          "GetRotationEulerDeg of a child right after its setter returns parent * local (world)");

    // Round trip entities, checked after the first frame.
    const Vec3 eulerCases[] = {
        {0.f, 45.f, 0.f}, {20.f, 30.f, 0.f}, {-30.f, 0.f, 10.f}, {10.f, -60.f, 25.f}, {0.f, 0.f, 0.f},
    };
    LPENTITY eulerEntities[5]{};
    for (int i = 0; i < 5; ++i)
    {
        eulerEntities[i] = Nyx::CreateEntity("Euler");
        Nyx::SetRotationEulerDeg(eulerEntities[i], eulerCases[i].x, eulerCases[i].y, eulerCases[i].z);
    }

    // LookAt towards a point (entity at the origin, world transform current).
    const LPENTITY looker = Nyx::CreateEntity("Looker");
    check(Nyx::LookAt(looker, Vec3{3.f, 0.f, -4.f}), "LookAt(point)");
    check(NearVec(Forward(looker), Vec3{0.6f, 0.f, -0.8f}), "LookAt(point) points local -Z at the target");
    check(Nyx::LookAt(looker, Vec3{0.f, 5.f, -5.f}) && NearVec(Forward(looker), Vec3{0.f, 0.70710678f, -0.70710678f}),
          "LookAt(point) with pitch");
    check(Nyx::LookAt(looker, Vec3{0.f, 10.f, 0.f}) && NearVec(Forward(looker), Vec3{0.f, 1.f, 0.f}),
          "LookAt(point) straight up falls back to another right vector");
    check(!Nyx::LookAt(looker, Vec3{0.f, 0.f, 0.f}), "LookAt at its own position fails");

    // LookAt right after SetPosition in the same step uses the new position
    // (follow camera without one frame of lag).
    const LPENTITY movedLooker = Nyx::CreateEntity("MovedLooker");
    Nyx::SetPosition(movedLooker, 0.f, 0.f, 3.f);
    check(Nyx::LookAt(movedLooker, Vec3{3.f, 0.f, -1.f}) && NearVec(Forward(movedLooker), Vec3{0.6f, 0.f, -0.8f}),
          "LookAt(point) right after SetPosition uses the new position");
    Nyx::MoveEntity(movedLooker, 0.f, 0.f, -5.f);   // along the new forward: now at (3, 0, -1)
    check(Nyx::LookAt(movedLooker, Vec3{3.f, 0.f, -11.f}) && NearVec(Forward(movedLooker), Vec3{0.f, 0.f, -1.f}),
          "LookAt(point) right after MoveEntity uses the moved position");

    // LookAt for a child of a rotated parent: after a transform update the
    // child's WORLD forward points at the target. Checked after the first frame.
    const LPENTITY lookParentRot = Nyx::CreateEntity("LookParentRot");
    const LPENTITY lookChildRot = Nyx::CreateEntity("LookChildRot");
    Nyx::SetPosition(lookParentRot, 5.f, 0.f, 0.f);
    Nyx::SetRotationEulerDeg(lookParentRot, 0.f, 90.f, 0.f);
    check(Nyx::SetParent(lookChildRot, lookParentRot, false), "child of a rotated parent for LookAt");
    const Vec3 lookTargetRot{8.f, 0.f, -4.f};   // from (5, 0, 0): direction (0.6, 0, -0.8)
    check(Nyx::LookAt(lookChildRot, lookTargetRot), "LookAt(point) of a child of a rotated parent");

    // Same with a rotated (yaw and pitch) and non-uniformly scaled parent and a child offset.
    const LPENTITY lookParentScaled = Nyx::CreateEntity("LookParentScaled");
    const LPENTITY lookChildScaled = Nyx::CreateEntity("LookChildScaled");
    Nyx::SetPosition(lookParentScaled, -2.f, 1.f, 4.f);
    Nyx::SetRotationEulerDeg(lookParentScaled, 20.f, 45.f, 10.f);
    Nyx::SetScale(lookParentScaled, 2.f, 1.f, 0.5f);
    Nyx::SetPosition(lookChildScaled, 1.f, 0.5f, -2.f);
    check(Nyx::SetParent(lookChildScaled, lookParentScaled, false), "child of a rotated, scaled parent for LookAt");
    const Vec3 lookTargetScaled{6.f, -3.f, -7.f};
    check(Nyx::LookAt(lookChildScaled, lookTargetScaled), "LookAt(point) of a child of a rotated, scaled parent");
    const Vec3 lookChildScaledEulerBeforeFrame = Nyx::GetRotationEulerDeg(lookChildScaled);
    // Targets for LookAt(entity), checked after the first frame.
    const LPENTITY lookTarget = Nyx::CreateEntity("LookTarget");
    Nyx::SetPosition(lookTarget, -4.f, 0.f, 3.f);
    const LPENTITY entityLooker = Nyx::CreateEntity("EntityLooker");
    Nyx::SetPosition(entityLooker, 0.f, 0.f, 3.f);

    // --- Visibility and activity ---------------------------------------------------------
    const LPENTITY visRoot = CreateTriangleEntity("VisRoot");
    const LPENTITY visChild = CreateTriangleEntity("VisChild");
    check(visRoot.IsValid() && visChild.IsValid() && Nyx::SetParent(visChild, visRoot, false), "mesh hierarchy");
    const auto visibleOf = [](LPENTITY e) -> int {   // -1: no VisibilityComponent
        const auto* v = Nyx::GetComponent<engine::VisibilityComponent>(e);
        return v ? (v->visible ? 1 : 0) : -1;
    };
    const auto meshVisibleOf = [](LPENTITY e) {
        const auto* m = Nyx::GetComponent<engine::MeshComponent>(e);
        return m && m->visible;
    };
    check(Nyx::SetVisible(visRoot, false, false), "SetVisible non-recursive");
    check(visibleOf(visRoot) == 0 && !meshVisibleOf(visRoot), "SetVisible sets VisibilityComponent and MeshComponent::visible");
    check(visibleOf(visChild) == -1 && meshVisibleOf(visChild), "SetVisible non-recursive leaves the child alone");
    check(Nyx::SetVisible(visRoot, false, true), "SetVisible recursive");
    check(visibleOf(visChild) == 0 && !meshVisibleOf(visChild), "SetVisible recursive hides the child");
    check(Nyx::SetVisible(visRoot, true), "SetVisible default is recursive");
    check(visibleOf(visRoot) == 1 && visibleOf(visChild) == 1 && meshVisibleOf(visRoot) && meshVisibleOf(visChild),
          "SetVisible(true) shows root and child");

    const auto activeOf = [](LPENTITY e) -> int {
        const auto* a = Nyx::GetComponent<engine::ActiveComponent>(e);
        return a ? (a->active ? 1 : 0) : -1;
    };
    check(Nyx::SetActive(visRoot, false, false) && activeOf(visRoot) == 0 && activeOf(visChild) == 1,
          "SetActive non-recursive");
    check(Nyx::SetActive(visRoot, false, true) && activeOf(visRoot) == 0 && activeOf(visChild) == 0,
          "SetActive recursive");
    check(Nyx::SetActive(visRoot, true) && activeOf(visRoot) == 1 && activeOf(visChild) == 1,
          "SetActive default is recursive");
    Nyx::RemoveComponent<engine::ActiveComponent>(visChild);
    check(Nyx::SetActive(visChild, false, false) && activeOf(visChild) == 0,
          "SetActive adds a missing ActiveComponent");
    Nyx::SetActive(visChild, true, false);
    check(visibleOf(visRoot) == 1 && meshVisibleOf(visRoot), "SetActive does not touch visibility");

    // Bounds hierarchy, checked after the first frame.
    const LPENTITY boundsRoot = CreateTriangleEntity("BoundsRoot");
    const LPENTITY boundsChild = CreateTriangleEntity("BoundsChild");
    Nyx::SetPosition(boundsRoot, 0.f, 10.f, 0.f);
    Nyx::SetPosition(boundsChild, 4.f, 0.f, 0.f);
    check(Nyx::SetParent(boundsChild, boundsRoot, false), "bounds hierarchy");
    const LPENTITY noBounds = Nyx::CreateEntity("NoBounds");

    // --- Layers and tags ---------------------------------------------------------------------
    check(!Nyx::SetLayer(plain, Nyx::Layer::User0), "SetLayer without MeshComponent fails");
    check(Nyx::GetLayer(plain) == engine::renderer::LAYER_DEFAULT, "GetLayer without MeshComponent is LAYER_DEFAULT");
    check(Nyx::GetLayer(visRoot) == engine::renderer::LAYER_DEFAULT, "mesh entity starts on LAYER_DEFAULT");
    check(Nyx::SetLayer(visRoot, Nyx::Layer::User1 | Nyx::Layer::User2) &&
          Nyx::GetLayer(visRoot) == (Nyx::Layer::User1 | Nyx::Layer::User2),
          "SetLayer / GetLayer round trip");
    check(Nyx::GetLayer(visChild) == engine::renderer::LAYER_DEFAULT, "SetLayer is not recursive");

    // SetLayerRecursive: root without mesh -> child with mesh -> grandchild with mesh.
    {
        const LPENTITY layerRoot = Nyx::CreateEntity("LayerRoot");
        const LPENTITY layerChild = CreateTriangleEntity("LayerChild");
        const LPENTITY layerGrandchild = CreateTriangleEntity("LayerGrandchild");
        const LPENTITY layerOther = CreateTriangleEntity("LayerOther");
        check(layerRoot.IsValid() && layerChild.IsValid() && layerGrandchild.IsValid() && layerOther.IsValid() &&
              Nyx::SetParent(layerChild, layerRoot, false) && Nyx::SetParent(layerGrandchild, layerChild, false),
              "layer hierarchy");
        check(Nyx::SetLayer(layerOther, Nyx::Layer::User3), "unrelated mesh entity on User3");
        const uint32_t mask = Nyx::Layer::User0 | Nyx::Layer::User2;
        check(!Nyx::SetLayer(layerRoot, mask) && Nyx::GetLayer(layerChild) == engine::renderer::LAYER_DEFAULT &&
              Nyx::GetLayer(layerGrandchild) == engine::renderer::LAYER_DEFAULT,
              "SetLayer on the mesh-less root fails and changes nothing");
        check(Nyx::SetLayerRecursive(layerRoot, mask), "SetLayerRecursive returns true when meshes changed");
        check(Nyx::GetLayer(layerChild) == mask && Nyx::GetLayer(layerGrandchild) == mask,
              "SetLayerRecursive sets child and grandchild (GetLayer agrees)");
        const auto* childMesh = Nyx::GetComponent<engine::MeshComponent>(layerChild);
        const auto* grandchildMesh = Nyx::GetComponent<engine::MeshComponent>(layerGrandchild);
        check(childMesh && grandchildMesh && childMesh->layerMask == mask && grandchildMesh->layerMask == mask,
              "SetLayerRecursive writes MeshComponent::layerMask");
        check(!Nyx::HasComponent<engine::MeshComponent>(layerRoot), "SetLayerRecursive adds no mesh to the root");
        check(Nyx::GetLayer(layerOther) == Nyx::Layer::User3, "SetLayerRecursive leaves an unrelated mesh alone");
        check(Nyx::SetLayerRecursive(layerChild, Nyx::Layer::User1) &&
              Nyx::GetLayer(layerChild) == Nyx::Layer::User1 && Nyx::GetLayer(layerGrandchild) == Nyx::Layer::User1,
              "SetLayerRecursive includes a mesh root");
        check(Nyx::SetLayerRecursive(layerGrandchild, Nyx::Layer::User3) &&
              Nyx::GetLayer(layerGrandchild) == Nyx::Layer::User3 && Nyx::GetLayer(layerChild) == Nyx::Layer::User1,
              "SetLayerRecursive on a leaf changes only the leaf");

        const LPENTITY emptyRoot = Nyx::CreateEntity("LayerEmptyRoot");
        const LPENTITY emptyChild = Nyx::CreateEntity("LayerEmptyChild");
        check(Nyx::SetParent(emptyChild, emptyRoot, false) && !Nyx::SetLayerRecursive(emptyRoot, mask),
              "SetLayerRecursive returns false for a hierarchy without meshes");
        check(!Nyx::SetLayerRecursive(NULL_LPENTITY, mask), "SetLayerRecursive(null) returns false");
        const LPENTITY doomed = CreateTriangleEntity("LayerDoomed");
        check(Nyx::DestroyEntity(doomed) && !Nyx::SetLayerRecursive(doomed, mask),
              "SetLayerRecursive on a destroyed entity returns false");
    }

    check(!Nyx::SetCameraLayers(plain, 3u) && Nyx::GetCameraLayers(plain) == engine::renderer::LAYER_ALL,
          "camera layers on a non-camera: set fails, get returns LAYER_ALL");

    check(std::strcmp(Nyx::GetTag(plain), "") == 0, "GetTag without TagComponent is empty");
    check(Nyx::SetTag(plain, "Enemy") && std::strcmp(Nyx::GetTag(plain), "Enemy") == 0, "SetTag / GetTag");
    check(Nyx::SetTag(plain, "Boss") && std::strcmp(Nyx::GetTag(plain), "Boss") == 0, "SetTag replaces the tag");
    check(Nyx::SetTag(mover, nullptr) && Nyx::HasComponent<engine::TagComponent>(mover) &&
          std::strcmp(Nyx::GetTag(mover), "") == 0,
          "SetTag(nullptr) stores an empty tag");
    check(Nyx::FindEntityByTag("Boss") == plain, "FindEntityByTag finds the entity");
    check(!Nyx::FindEntityByTag("Enemy").IsValid(), "FindEntityByTag does not find the old tag");
    check(!Nyx::FindEntityByTag(nullptr).IsValid() && !Nyx::FindEntityByTag("Nobody").IsValid(),
          "FindEntityByTag(null / unknown) returns null");
    Nyx::SetTag(visRoot, "Boss");
    {
        const LPENTITY found = Nyx::FindEntityByTag("Boss");
        check(found == plain || found == visRoot, "FindEntityByTag with two matches returns one of them");
    }

    // --- Cameras -------------------------------------------------------------------------------
    check(!Nyx::GetMainCamera().IsValid(), "GetMainCamera without cameras returns null");
    const LPENTITY sideCam = Nyx::CreateCamera("SideCam", Vec3{1.f, 2.f, 3.f}, 75.f, false);
    check(sideCam.IsValid() && std::strcmp(Nyx::GetName(sideCam), "SideCam") == 0, "CreateCamera");
    check(Nyx::GetMainCamera() == sideCam, "GetMainCamera falls back to the only camera");
    {
        const auto* cam = Nyx::GetComponent<engine::CameraComponent>(sideCam);
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(sideCam);
        check(cam && cam->projection == engine::ProjectionType::Perspective && Near(cam->fovYDeg, 75.f) &&
              Near(cam->nearPlane, 0.05f) && Near(cam->farPlane, 1000.f) && !cam->isMainCamera,
              "CreateCamera sets projection, fov, near/far and the main flag");
        check(tr && NearVec(tr->localPosition, {1.f, 2.f, 3.f}) &&
              SameRotation(tr->localRotation, Quat::FromEulerDeg(-10.f, 0.f, 0.f)),
              "CreateCamera sets position and pitch -10");
    }
    const LPENTITY mainCam = Nyx::CreateCamera();
    check(mainCam.IsValid() && std::strcmp(Nyx::GetName(mainCam), "MainCamera") == 0, "CreateCamera with defaults");
    check(Nyx::GetMainCamera() == mainCam, "GetMainCamera prefers the main camera");
    {
        const auto* cam = Nyx::GetComponent<engine::CameraComponent>(mainCam);
        check(cam && cam->isMainCamera && Near(cam->fovYDeg, 60.f) && NearVec(LocalPosition(mainCam), {0.f, 2.f, 10.f}),
              "default camera: main, fov 60, position (0, 2, 10)");
        check(cam && Nyx::GetCameraLayers(mainCam) == cam->cullingMask, "GetCameraLayers returns the culling mask");
    }
    check(Nyx::SetCameraLayers(mainCam, Nyx::Layer::Default | Nyx::Layer::User3) &&
          Nyx::GetCameraLayers(mainCam) == (Nyx::Layer::Default | Nyx::Layer::User3),
          "SetCameraLayers / GetCameraLayers round trip");

    // --- Lights --------------------------------------------------------------------------------
    const LPENTITY sun = Nyx::CreateDirectionalLight("TestSun", Vec3{1.f, 2.f, 3.f}, Vec3{-40.f, 20.f, 0.f},
                                                      Vec3{1.f, 0.9f, 0.8f}, 3.f);
    {
        const auto* light = Nyx::GetComponent<engine::LightComponent>(sun);
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(sun);
        check(light && light->type == engine::LightType::Directional && NearVec(light->color, {1.f, 0.9f, 0.8f}) &&
              Near(light->intensity, 3.f) && light->castShadows,
              "CreateDirectionalLight: type, color, intensity, shadows");
        check(light && light->shadowSettings.enabled && light->shadowSettings.resolution == 2048u &&
              Near(light->shadowSettings.bias, 0.0015f, 1.0e-6f) && light->shadowSettings.cascadeCount == 4u &&
              Near(light->shadowSettings.cascadeLambda, 0.5f) && Near(light->shadowSettings.maxDistance, 50.f),
              "CreateDirectionalLight: shadow settings with directional defaults");
        check(tr && NearVec(tr->localPosition, {1.f, 2.f, 3.f}) &&
              SameRotation(tr->localRotation, Quat::FromEulerDeg(-40.f, 20.f, 0.f)),
              "CreateDirectionalLight: position and rotation");
    }
    const LPENTITY point = Nyx::CreatePointLight("TestPoint", Vec3{0.f, 1.f, 0.f}, Vec3{0.5f, 0.5f, 1.f}, 2.f, 7.f);
    {
        const auto* light = Nyx::GetComponent<engine::LightComponent>(point);
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(point);
        check(light && light->type == engine::LightType::Point && NearVec(light->color, {0.5f, 0.5f, 1.f}) &&
              Near(light->intensity, 2.f) && Near(light->range, 7.f) && light->castShadows,
              "CreatePointLight: type, color, intensity, range");
        check(light && light->shadowSettings.enabled && light->shadowSettings.resolution == 1024u &&
              Near(light->shadowSettings.bias, 0.0015f, 1.0e-6f) && Near(light->shadowSettings.maxDistance, 7.f) &&
              light->shadowSettings.cascadeCount == 1u,
              "CreatePointLight: shadow settings, max distance = range");
        check(tr && NearVec(tr->localPosition, {0.f, 1.f, 0.f}) && SameRotation(tr->localRotation, Quat::Identity()),
              "CreatePointLight: position, no rotation");
    }
    const LPENTITY spot = Nyx::CreateSpotLight("TestSpot", Vec3{0.f, 4.f, 0.f}, Vec3{-70.f, 10.f, 0.f},
                                                Vec3{1.f, 1.f, 0.5f}, 5.f, 12.f, 12.f, 25.f);
    {
        const auto* light = Nyx::GetComponent<engine::LightComponent>(spot);
        const auto* tr = Nyx::GetComponent<engine::TransformComponent>(spot);
        check(light && light->type == engine::LightType::Spot && NearVec(light->color, {1.f, 1.f, 0.5f}) &&
              Near(light->intensity, 5.f) && Near(light->range, 12.f) &&
              Near(light->spotInnerDeg, 12.f) && Near(light->spotOuterDeg, 25.f) && light->castShadows,
              "CreateSpotLight: type, color, intensity, range, cone");
        check(light && light->shadowSettings.enabled && light->shadowSettings.resolution == 1024u &&
              Near(light->shadowSettings.bias, 0.0015f, 1.0e-6f) && Near(light->shadowSettings.maxDistance, 12.f),
              "CreateSpotLight: shadow settings, max distance = range");
        check(tr && NearVec(tr->localPosition, {0.f, 4.f, 0.f}) &&
              SameRotation(tr->localRotation, Quat::FromEulerDeg(-70.f, 10.f, 0.f)),
              "CreateSpotLight: position and rotation");
    }
    const LPENTITY panel = Nyx::CreateAreaLight("Panel", {0.f, 3.f, 0.f}, {-90.f, 0.f, 0.f},
                                                  {1.f, 0.5f, 0.f}, 8.f, 5.f, 2.f, 0.25f);
    {
        const auto* light = Nyx::GetComponent<engine::LightComponent>(panel);
        check(light && light->type == engine::LightType::Area && light->castShadows &&
              Near(light->areaWidth, 2.f) && Near(light->areaHeight, 0.25f) && Near(light->range, 5.f),
              "CreateAreaLight: rectangle, range and shadow defaults");
    }
    check(Nyx::GetMainCamera() == mainCam, "lights do not change the main camera");

    // --- Frames ------------------------------------------------------------------------------
    int frame = 0;
    bool boundsFreshOk = false;
    Vec3 boundsFreshRootCenter{}, boundsFreshRootExtents{};
    Vec3 boundsFreshChildCenter{}, boundsFreshChildExtents{};
    const int runResult = Nyx::Run([&](float) {
        ++frame;
        if (frame == 2)
        {
            for (int i = 0; i < 5; ++i)
            {
                char message[128];
                const Vec3 e = Nyx::GetRotationEulerDeg(eulerEntities[i]);
                std::snprintf(message, sizeof(message), "GetRotationEulerDeg round trip (%g, %g, %g)",
                              eulerCases[i].x, eulerCases[i].y, eulerCases[i].z);
                check(NearVec(e, eulerCases[i], 0.05f), message);
            }

            check(NearVec(WorldPosition(lookTarget), {-4.f, 0.f, 3.f}), "world position updated by the frame");
            check(Nyx::LookAt(entityLooker, lookTarget), "LookAt(entity)");
            check(NearVec(Forward(entityLooker), {-1.f, 0.f, 0.f}), "LookAt(entity) points local -Z at the target");
            check(!Nyx::LookAt(entityLooker, entityLooker), "LookAt at itself fails");
            // Target moved in the same step: LookAt sees its new position.
            Nyx::SetPosition(lookTarget, 3.f, 0.f, -1.f);
            check(Nyx::LookAt(entityLooker, lookTarget) && NearVec(Forward(entityLooker), {0.6f, 0.f, -0.8f}),
                  "LookAt(entity) towards a target moved in the same step uses its new position");

            // The frame's regular transform update produced what the getters returned before it.
            {
                const auto* wt = Nyx::GetComponent<engine::WorldTransformComponent>(rotChild);
                check(wt && SameRotation(wt->rotation, rotChildExpected) &&
                      SameRotation(wt->rotation, EulerToQuat(rotChildEulerBeforeFrame)) &&
                      SameRotation(EulerToQuat(Nyx::GetRotationEulerDeg(rotChild)), rotChildExpected),
                      "frame update gives the world rotation GetRotationEulerDeg returned before the frame");
            }
            check(NearVec(WorldPosition(movedLooker), {3.f, 0.f, -1.f}) &&
                  NearVec(WorldForward(movedLooker), {0.f, 0.f, -1.f}),
                  "frame update keeps the moved looker's position and LookAt direction");

            // LookAt under rotated parents: world forward points at the target, no roll.
            check(NearVec(WorldPosition(lookChildRot), {5.f, 0.f, 0.f}) &&
                  NearVec(WorldForward(lookChildRot), {0.6f, 0.f, -0.8f}),
                  "LookAt of a child of a rotated parent: world forward points at the target");
            {
                const Vec3 expected = (lookTargetScaled - WorldPosition(lookChildScaled)).Normalized();
                check(NearVec(WorldForward(lookChildScaled), expected),
                      "LookAt of a child of a rotated, scaled parent: world forward points at the target");
                check(Near(WorldRight(lookChildScaled).y, 0.f) && Near(WorldRight(lookChildRot).y, 0.f),
                      "LookAt under rotated parents keeps the world up (no roll)");
                const auto* wt = Nyx::GetComponent<engine::WorldTransformComponent>(lookChildScaled);
                check(wt && SameRotation(wt->rotation, EulerToQuat(lookChildScaledEulerBeforeFrame)),
                      "frame update gives the world rotation GetRotationEulerDeg returned after LookAt");
            }

            Vec3 center{}, extents{};
            float sphere = 0.f;
            check(Nyx::GetWorldBounds(boundsRoot, center, extents, sphere), "GetWorldBounds of a mesh hierarchy");
            check(NearVec(center, {2.f, 10.f, 0.f}) && NearVec(extents, {3.f, 1.f, 1.f}) &&
                  Near(sphere, std::sqrt(11.f)),
                  "GetWorldBounds covers root and child");
            check(Nyx::GetWorldBounds(boundsChild, center, extents, sphere) &&
                  NearVec(center, {4.f, 10.f, 0.f}) && NearVec(extents, {1.f, 1.f, 1.f}),
                  "GetWorldBounds of the child alone");
            check(!Nyx::GetWorldBounds(noBounds, center, extents, sphere), "GetWorldBounds without bounds fails");

            // GetWorldBounds right after a setter in the same step (no transform
            // update in between) returns the new box.
            Nyx::SetPosition(boundsRoot, 0.f, 20.f, 0.f);
            check(Nyx::GetWorldBounds(boundsRoot, center, extents, sphere) &&
                  NearVec(center, {2.f, 20.f, 0.f}) && NearVec(extents, {3.f, 1.f, 1.f}),
                  "GetWorldBounds right after SetPosition of the root covers the moved root and child");
            check(Nyx::GetWorldBounds(boundsChild, center, extents, sphere) &&
                  NearVec(center, {4.f, 20.f, 0.f}) && NearVec(extents, {1.f, 1.f, 1.f}),
                  "GetWorldBounds of the child right after SetPosition of its parent");
            Nyx::SetScale(boundsRoot, 2.f);   // child at local x 4 -> world x 8, extents 2
            check(Nyx::GetWorldBounds(boundsRoot, center, extents, sphere) &&
                  NearVec(center, {4.f, 20.f, 0.f}) && NearVec(extents, {6.f, 2.f, 2.f}) &&
                  Near(sphere, std::sqrt(44.f)),
                  "GetWorldBounds right after SetScale of the root");
            check(Nyx::GetWorldBounds(boundsChild, center, extents, sphere) &&
                  NearVec(center, {8.f, 20.f, 0.f}) && NearVec(extents, {2.f, 2.f, 2.f}),
                  "GetWorldBounds of the child right after SetScale of its parent");
            check(Nyx::Detach(boundsChild, false) &&
                  Nyx::GetWorldBounds(boundsChild, center, extents, sphere) &&
                  NearVec(center, {4.f, 0.f, 0.f}) && NearVec(extents, {1.f, 1.f, 1.f}),
                  "GetWorldBounds of the child right after Detach without keepWorldTransform");
            check(Nyx::GetWorldBounds(boundsRoot, center, extents, sphere) &&
                  NearVec(center, {0.f, 20.f, 0.f}) && NearVec(extents, {2.f, 2.f, 2.f}),
                  "GetWorldBounds of the root right after Detach of its child");
            check(Nyx::SetParent(boundsChild, boundsRoot, false) &&
                  Nyx::GetWorldBounds(boundsChild, center, extents, sphere) &&
                  NearVec(center, {8.f, 20.f, 0.f}) && NearVec(extents, {2.f, 2.f, 2.f}),
                  "GetWorldBounds of the child right after SetParent without keepWorldTransform");
            // Leave a pending change for the frame: the next frame's systems must
            // write exactly what GetWorldBounds returns now.
            Nyx::SetPosition(boundsRoot, 0.f, 30.f, 0.f);
            Nyx::SetRotationEulerDeg(boundsChild, 0.f, 30.f, 0.f);
            boundsFreshOk = Nyx::GetWorldBounds(boundsRoot, boundsFreshRootCenter, boundsFreshRootExtents, sphere) &&
                            Nyx::GetWorldBounds(boundsChild, boundsFreshChildCenter, boundsFreshChildExtents, sphere);
            check(boundsFreshOk && NearVec(boundsFreshChildCenter, {8.f, 30.f, 0.f}),
                  "GetWorldBounds right after SetPosition / SetRotationEulerDeg in a hierarchy");
        }
        else if (frame == 3)
        {
            {
                Vec3 center{}, extents{};
                float sphere = 0.f;
                const auto* childBounds = Nyx::GetComponent<engine::BoundsComponent>(boundsChild);
                check(boundsFreshOk && childBounds &&
                      NearVec(childBounds->centerWorld, boundsFreshChildCenter, 1.0e-5f) &&
                      NearVec(childBounds->extentsWorld, boundsFreshChildExtents, 1.0e-5f),
                      "the frame's bounds update writes what GetWorldBounds returned before it (child)");
                check(Nyx::GetWorldBounds(boundsRoot, center, extents, sphere) &&
                      NearVec(center, boundsFreshRootCenter, 1.0e-5f) && NearVec(extents, boundsFreshRootExtents, 1.0e-5f),
                      "GetWorldBounds after the frame equals the value before it (root and child)");
                check(Nyx::GetWorldBounds(boundsChild, center, extents, sphere) &&
                      NearVec(center, boundsFreshChildCenter, 1.0e-5f) && NearVec(extents, boundsFreshChildExtents, 1.0e-5f),
                      "GetWorldBounds after the frame equals the value before it (child)");
            }
            check(NearVec(WorldForward(entityLooker), {0.6f, 0.f, -0.8f}) &&
                  NearVec(WorldPosition(lookTarget), {3.f, 0.f, -1.f}),
                  "frame update keeps LookAt(entity) towards the moved target");
        }
        else if (frame == 5)
        {
            check(Nyx::IsAlive(mainCam) && Nyx::IsAlive(sun) && Nyx::IsAlive(visRoot), "entities alive after 5 frames");
            check(Nyx::DestroyEntity(visRoot) && !Nyx::IsAlive(visChild), "DestroyEntity during Run");
            Nyx::Quit();
        }
    });
    check(frame == 5, "five frames rendered");
    Nyx::Shutdown();
    return failures == 0 && runResult == 0 ? 0 : 1;
}
