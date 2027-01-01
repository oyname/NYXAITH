#include "CarController.hpp"

#include <algorithm>
#include <cmath>

using Nyx::Quat;
using Nyx::Vec3;
using Key = engine::platform::Key;

void CarController::OnUpdate(engine::script::IScriptContext& ctx)
{
    // Less steering at speed, or the car spins: full lock only below about 30 km/h.
    const float speed = std::fabs(ctx.GetVehicleSpeed());
    const float steer = ctx.Axis(Key::A, Key::D) / (1.0f + std::max(speed - 8.0f, 0.0f) * 0.12f);
    ctx.SetVehicleInput(ctx.Axis(Key::S, Key::W), steer, 0.0f, ctx.KeyDown(Key::Space) ? 1.0f : 0.0f);

    if (ctx.KeyHit(Key::R))
    {
        const Vec3 forward = ctx.Forward();
        ctx.SetPosition(ctx.GetPosition() + Vec3{0.0f, 1.0f, 0.0f});
        ctx.SetRotationEulerDeg(0.0f, std::atan2(-forward.x, -forward.z) * 57.29578f, 0.0f);
        ctx.SetVelocity({0.0f, 0.0f, 0.0f});
    }
}

// After the physics, so the camera does not lag behind the car.
void CarController::OnLateUpdate(engine::script::IScriptContext& ctx)
{
    const auto eye = ctx.FindEntity(camera);
    if (!eye.IsValid())
        return;
    const Vec3 forward = ctx.Forward();
    const float target = std::atan2(-forward.x, -forward.z) * 57.29578f;
    if (!m_started)
        m_yaw = target;
    m_started = true;
    m_yaw += std::remainder(target - m_yaw, 360.0f) * (1.0f - std::exp(-cameraSpeed * ctx.DeltaTime()));

    const Vec3 car = ctx.GetWorldPosition() + Vec3{0.0f, 1.0f, 0.0f};
    Vec3 place = car + Quat::FromEulerDeg(0.0f, m_yaw, 0.0f).Rotate({0.0f, cameraHeight - 1.0f, cameraDistance});
    // Above the ground, also with a hill behind the car.
    engine::collision::RaycastHit hit;
    if (ctx.PhysicsRaycast(place + Vec3{0.0f, 30.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 30.5f, hit))
        place.y = std::max(place.y, hit.position.y + 0.5f);
    ctx.SetPosition(place, eye);
    const Vec3 view = (car - place).Normalized();
    ctx.SetRotation(Quat::FromEulerDeg(std::asin(view.y) * 57.29578f, std::atan2(-view.x, -view.z) * 57.29578f, 0.0f), eye);
}
