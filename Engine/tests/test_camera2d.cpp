// =============================================================================
// KROM Engine - tests/test_camera2d.cpp
// Nyx::Create2DCamera (src/app/Krom2DCamera.cpp) with a world of the test: the
// wrapper around it (window, mouse) is replaced by the few functions below.
// =============================================================================
#include "TestFramework.hpp"

#include "nyx2d.h"
#include "addons/camera/CameraComponents.hpp"
#include "addons/sprite2d/Camera2D.hpp"
#include "addons/sprite2d/SpriteComponents.hpp"
#include "ecs/Components.hpp"
#include "ecs/World.hpp"
#include "src/app/Krom2DSetup.hpp"

#include <limits>
#include <utility>
#include <vector>

namespace {
engine::ecs::World* g_world = nullptr;
}

namespace Nyx {

int MouseX() { return 0; }
int MouseY() { return 0; }

namespace internal {

Wrapper2DContext Get2DContext()
{
    Wrapper2DContext ctx;
    ctx.world = g_world;
    ctx.viewportWidth = 640u;
    ctx.viewportHeight = 480u;
    return ctx;
}

const engine::sprite2d::Camera2DComponent* MainCamera2D(const engine::ecs::World& world, engine::EntityID* outCamera)
{
    return engine::sprite2d::FindMainCamera2D(world, outCamera);
}

} // namespace internal
} // namespace Nyx

namespace {

using namespace engine;

struct TestWorld
{
    TestWorld()
    {
        RegisterCoreComponents(registry);
        RegisterCameraComponents(registry);
        sprite2d::RegisterSprite2DComponents(registry);
        g_world = &world;
    }
    ~TestWorld() { g_world = nullptr; }

    // The flags themselves: FindMainCamera2D falls back to any 2D camera.
    [[nodiscard]] std::vector<std::pair<uint32_t, bool>> MainFlags() const
    {
        std::vector<std::pair<uint32_t, bool>> flags;
        world.View<CameraComponent>([&](EntityID id, const CameraComponent& camera) {
            flags.emplace_back(id.value, camera.isMainCamera);
        });
        return flags;
    }
    [[nodiscard]] bool IsOnlyMain(EntityID camera) const
    {
        bool found = false;
        for (const auto& [id, main] : MainFlags())
        {
            if (main != (id == camera.value))
                return false;
            found = found || main;
        }
        return found;
    }

    ecs::ComponentMetaRegistry registry;
    ecs::World world{registry};
};

void CheckFailuresKeepMain(test::TestContext& ctx, TestWorld& test)
{
    struct Case { int width, height, stretch; float pixelsPerUnit; };
    const Case cases[] = {
        {0, 480, Nyx::STRETCH_FIT, 1.f},
        {640, 0, Nyx::STRETCH_FIT, 1.f},
        {640, 480, 999, 1.f},
        {640, 480, Nyx::STRETCH_FIT, 0.f},
        {640, 480, Nyx::STRETCH_FIT, std::numeric_limits<float>::quiet_NaN()},
    };
    const auto before = test.MainFlags();
    const size_t entities = test.world.EntityCount();
    for (const Case& c : cases)
    {
        CHECK(ctx, !Nyx::Create2DCamera(c.width, c.height, c.stretch, c.pixelsPerUnit).IsValid());
        CHECK(ctx, test.MainFlags() == before);
        CHECK_EQ(ctx, test.world.EntityCount(), entities);   // nothing half made stays behind
    }
}

void TestFailureKeepsMainCamera(test::TestContext& ctx)
{
    TestWorld test;
    const LPENTITY first = Nyx::Create2DCamera(640, 480);
    CHECK(ctx, first.IsValid() && test.IsOnlyMain(first));
    CheckFailuresKeepMain(ctx, test);
    CHECK(ctx, test.IsOnlyMain(first));
}

void TestTwoCameras(test::TestContext& ctx)
{
    TestWorld test;
    const LPENTITY first = Nyx::Create2DCamera(640, 480);
    const LPENTITY second = Nyx::Create2DCamera(320, 240);
    CHECK(ctx, second.IsValid() && test.IsOnlyMain(second));
    CheckFailuresKeepMain(ctx, test);
    CHECK(ctx, test.IsOnlyMain(second));

    // Flags a scene set itself, here on both, survive a failure as they are.
    test.world.Get<CameraComponent>(first)->isMainCamera = true;
    CheckFailuresKeepMain(ctx, test);

    const LPENTITY third = Nyx::Create2DCamera(800, 600, Nyx::STRETCH_EXPAND, 2.f);
    CHECK(ctx, third.IsValid() && Nyx::Is2DMode(third));
    CHECK_EQ(ctx, test.MainFlags().size(), size_t{3});
    CHECK(ctx, test.IsOnlyMain(third));
}

} // namespace

int RunCamera2DTests()
{
    test::TestSuite suite("Camera2D");
    suite
        .Add("Create2DCamera: a failure keeps the main camera", TestFailureKeepsMainCamera)
        .Add("Create2DCamera: two cameras, failure and switch", TestTwoCameras);
    return suite.Run();
}
