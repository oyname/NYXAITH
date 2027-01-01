#pragma once
#include "nyx.h"

#include <string>

// Walks a figure over the terrain and follows it with the camera.
// Put it on an object with a Character Controller; the ground needs a collider
// (terrain: Mesh Collider). W A S D walk, Shift runs, Space jumps, mouse looks.
class WalkController final : public engine::script::ComponentScript
{
public:
    float walkSpeed = 4.0f;          // m/s
    float runSpeed = 8.0f;
    float jumpSpeed = 5.0f;
    float mouseSpeed = 0.15f;        // degrees per pixel
    float cameraDistance = 5.0f;     // 0 = through the eyes of the figure
    float eyeHeight = 1.6f;
    std::string camera = "Camera";   // name of the camera object

    void OnUpdate(engine::script::IScriptContext& ctx) override;
    void OnLateUpdate(engine::script::IScriptContext& ctx) override;

private:
    float m_yaw = 0.0f;
    float m_pitch = -15.0f;
};
