#include "WalkController.hpp"

#include <algorithm>
#include <cmath>

using Nyx::Quat;
using Nyx::Vec3;
using Key = engine::platform::Key;

void WalkController::OnUpdate(engine::script::IScriptContext& ctx)
{
    const auto mouse = ctx.MouseDelta();
    m_yaw -= mouse.x * mouseSpeed;
    m_pitch = std::clamp(m_pitch - mouse.y * mouseSpeed, -80.0f, 80.0f);

    // W walks where the camera looks. The physics adds height, slopes and steps.
    Vec3 move = Quat::FromEulerDeg(0.0f, m_yaw, 0.0f)
                    .Rotate({ctx.Axis(Key::A, Key::D), 0.0f, ctx.Axis(Key::W, Key::S)});
    if (move.Length() > 0.01f)
    {
        move = move.Normalized();
        ctx.SetRotationEulerDeg(0.0f, std::atan2(-move.x, -move.z) * 57.29578f, 0.0f);
    }
    ctx.SetMoveVelocity(move * (ctx.KeyDown(Key::LeftShift) ? runSpeed : walkSpeed));
    if (ctx.KeyHit(Key::Space))
        ctx.Jump(jumpSpeed);
}

// After the physics, so the camera does not lag behind the figure.
void WalkController::OnLateUpdate(engine::script::IScriptContext& ctx)
{
    const auto eye = ctx.FindEntity(camera);
    if (!eye.IsValid())
        return;
    const Vec3 head = ctx.GetWorldPosition() + Vec3{0.0f, eyeHeight, 0.0f};
    const Quat look = Quat::FromEulerDeg(m_pitch, m_yaw, 0.0f);
    const Vec3 back = look.Rotate({0.0f, 0.0f, 1.0f});
    // Not through a hill or a wall.
    float distance = cameraDistance;
    engine::collision::RaycastHit hit;
    if (distance > 0.0f && ctx.PhysicsRaycast(head, back, distance + 0.3f, hit))
        distance = std::max(hit.distance - 0.3f, 0.0f);
    ctx.SetPosition(head + back * distance, eye);
    ctx.SetRotation(look, eye);
}
