#pragma once
#include "serialization/SceneSerializer.hpp"

namespace engine {
struct RigidBodyComponent;
struct CharacterControllerComponent;
struct MeshColliderComponent;
struct VehicleComponent;
}

namespace engine::physics {

void RegisterPhysicsSerializationHandlers(
    serialization::SceneSerializer& serializer);

void UnregisterPhysicsSerializationHandlers(
    serialization::SceneSerializer& serializer);

void RegisterPhysicsDeserializationHandlers(
    serialization::SceneDeserializer& deserializer);

void UnregisterPhysicsDeserializationHandlers(
    serialization::SceneDeserializer& deserializer);

// Einzelne Komponentenfelder ins aktuell offene JSON-Objekt schreiben bzw. aus
// einem Objekt lesen (fehlende Felder behalten ihren Wert). Gemeinsames Format
// fuer Szenen-Handler und Prefabs.
void WriteRigidBodyFields(serialization::JsonWriter& w, const RigidBodyComponent& c);
void ReadRigidBodyFields(const serialization::JsonValue& v, RigidBodyComponent& c);
void WriteCharacterControllerFields(serialization::JsonWriter& w, const CharacterControllerComponent& c);
void ReadCharacterControllerFields(const serialization::JsonValue& v, CharacterControllerComponent& c);
void WriteMeshColliderFields(serialization::JsonWriter& w, const MeshColliderComponent& c);
void ReadMeshColliderFields(const serialization::JsonValue& v, MeshColliderComponent& c);
void WriteVehicleFields(serialization::JsonWriter& w, const VehicleComponent& c);
void ReadVehicleFields(const serialization::JsonValue& v, VehicleComponent& c);

} // namespace engine::physics
