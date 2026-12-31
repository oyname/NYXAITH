#pragma once
namespace engine {
namespace ecs { class ComponentMetaRegistry; }
namespace serialization { class SceneSerializer; class SceneDeserializer; }
namespace app {
// The same selected registrations run during editing, play, export and game startup.
void RegisterSceneComponents(ecs::ComponentMetaRegistry&);
void RegisterSceneWriter(serialization::SceneSerializer&);
void RegisterSceneReader(serialization::SceneDeserializer&);
}
}