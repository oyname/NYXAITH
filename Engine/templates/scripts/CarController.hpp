#pragma once
#include "nyx.h"

#include <string>

// Drives a car over the terrain and follows it with the camera.
// Put it on an object with a Vehicle; the ground needs a collider (terrain: Mesh
// Collider). W/S gas and reverse, A/D steer, Space handbrake, R back on the wheels.
class CarController final : public engine::script::ComponentScript
{
public:
    float cameraDistance = 7.0f;
    float cameraHeight = 2.5f;
    float cameraSpeed = 4.0f;        // how fast the camera turns behind the car
    std::string camera = "Camera";   // name of the camera object

    void OnUpdate(engine::script::IScriptContext& ctx) override;
    void OnLateUpdate(engine::script::IScriptContext& ctx) override;

private:
    float m_yaw = 0.0f;
    bool m_started = false;
};
