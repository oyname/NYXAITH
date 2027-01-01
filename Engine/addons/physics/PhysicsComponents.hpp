#pragma once
// =============================================================================
// KROM Engine - addons/physics/PhysicsComponents.hpp
// Physik-Komponenten des Physics-Addons. Bewusst ohne Jolt-Abhaengigkeit,
// damit Editor und Serialisierung sie ohne die Simulation nutzen koennen.
//
// Koerper und Collider:
//   • RigidBodyComponent macht eine Entity samt Hierarchie zu EINEM Koerper.
//     Alle Collider an ihr und an ihren Kindern (ohne eigenen Rigidbody)
//     werden zu einer gemeinsamen Form zusammengefasst.
//   • Collider ohne Rigidbody in der Hierarchie sind statische Hindernisse.
//   • Die Formen (Box, Kugel, Kapsel, beliebig viele) liegen im Core-
//     ColliderComponent; Trigger-Zonen bleiben OBBComponent mit isTrigger.
// =============================================================================
#include "core/Math.hpp"
#include "ecs/ComponentMeta.hpp"

#include <cstdint>
#include <string>

namespace engine {

enum class RigidBodyType : uint8_t
{
    Static    = 0,  // bewegt sich nie, blockiert nur
    Dynamic   = 1,  // simuliert: Schwerkraft, Kraefte, Kollisionen
    Kinematic = 2,  // folgt der Transform (Script/Animation), schiebt Dynamische weg
};

struct RigidBodyComponent
{
    RigidBodyType type = RigidBodyType::Dynamic;
    // false: Koerper samt Collidern nimmt nicht an der Physik teil.
    bool  enabled        = true;
    float mass           = 1.f;    // kg, nur Dynamic
    float friction       = 0.5f;
    float restitution    = 0.f;    // 0 = kein Abprallen, 1 = voll elastisch
    float linearDamping  = 0.05f;
    float angularDamping = 0.05f;
    float gravityScale   = 1.f;
    bool  lockRotationX  = false;
    bool  lockRotationY  = false;
    bool  lockRotationZ  = false;
    bool operator==(const RigidBodyComponent&) const = default;
};

// Spielfigur (Jolt CharacterVirtual): laeuft ueber Boden, Schraegen und Stufen,
// statt wie ein Rigidbody zu rollen oder zu kippen. Form ist eine aufrechte
// Kapsel mit dem Entity-Ursprung an den Fuessen. Gesteuert wird per Script
// (SetMoveVelocity / Jump); die Physik schreibt nur die Position zurueck,
// die Rotation (Blickrichtung) bleibt beim Script. Collider in der Hierarchie
// einer Figur werden ignoriert.
struct CharacterControllerComponent
{
    bool  enabled       = true;
    float radius        = 0.3f;
    float height        = 1.8f;    // Gesamthoehe inklusive beider Halbkugeln
    float maxSlopeDeg   = 50.f;    // steilere Flaechen gelten nicht als Boden
    float stepHeight    = 0.4f;    // Stufen bis zu dieser Hoehe werden erklommen
    float mass          = 70.f;    // kg, bestimmt wie stark Objekte weggeschoben werden
    float gravityScale  = 1.f;
    bool  showInEditor  = true;
    bool operator==(const CharacterControllerComponent&) const = default;
};

// Collision with the exact triangles of the entity's mesh (MeshComponent), for
// terrain and level geometry. The body never moves by itself: on or below a
// dynamic rigid body it is ignored. A mesh that changes (terrain brush) gets a
// new collision shape.
struct MeshColliderComponent
{
    bool  enabled     = true;
    float friction    = 0.8f;     // without a rigid body on the object
    float restitution = 0.f;
    bool operator==(const MeshColliderComponent&) const = default;
};

enum class VehicleDrive : uint8_t { Front = 0, Rear = 1, All = 2 };

// Car with four wheels (Jolt VehicleConstraint) on the dynamic rigid body of the
// same entity. It drives towards -Z. The wheels are no bodies: each one feels for
// the ground, which gives suspension, grip and drive. Wheel objects are children
// found by name; the physics moves, steers and turns them, and their place in the
// scene is where the wheel sits at rest. A missing one is placed by trackWidth,
// wheelBase and wheelHeight. Controlled by script: SetVehicleInput.
struct VehicleComponent
{
    bool         enabled = true;
    VehicleDrive drive = VehicleDrive::Rear;
    float        engineTorque    = 500.f;    // Nm
    float        brakeTorque     = 1500.f;   // Nm per wheel
    float        handbrakeTorque = 4000.f;   // Nm per rear wheel
    float        maxSteerDeg     = 35.f;     // front wheels
    float        wheelRadius     = 0.35f;
    float        wheelWidth      = 0.25f;
    float        trackWidth      = 1.6f;     // left to right, centre to centre
    float        wheelBase       = 2.6f;     // front to rear axle
    float        wheelHeight     = 0.35f;    // wheel centre above the origin
    float        suspensionTravel    = 0.3f; // m, from fully pressed to fully out
    float        suspensionFrequency = 1.5f; // Hz; higher = harder
    float        suspensionDamping   = 0.5f; // 1 = no swinging
    float        tireGrip            = 1.f;
    float        centerOfMass        = -0.3f; // shifts the centre of mass up or down (m)
    float        maxTiltDeg          = 60.f;  // the car is held upright beyond this; 180 = it may roll over
    std::string  wheelFrontLeft  = "Wheel_FL";
    std::string  wheelFrontRight = "Wheel_FR";
    std::string  wheelRearLeft   = "Wheel_RL";
    std::string  wheelRearRight  = "Wheel_RR";
    bool operator==(const VehicleComponent&) const = default;
};

inline void RegisterPhysicsComponents(ecs::ComponentMetaRegistry& registry)
{
    using namespace ecs;
    RegisterComponent<RigidBodyComponent>(registry, "RigidBodyComponent");
    RegisterComponent<CharacterControllerComponent>(registry, "CharacterControllerComponent");
    RegisterComponent<MeshColliderComponent>(registry, "MeshColliderComponent");
    RegisterComponent<VehicleComponent>(registry, "VehicleComponent");
}

} // namespace engine
