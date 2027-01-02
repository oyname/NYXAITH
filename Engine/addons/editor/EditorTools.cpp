// =============================================================================
// KROM Engine - addons/editor/EditorTools.cpp
// =============================================================================
#include "addons/editor/EditorTools.hpp"

#ifdef KROM_EDITOR_HAS_IMGUI

#include "nyx_editor.h"

#include "addons/debug_draw/DebugDraw.hpp"
#include "addons/editor/EditorAssetBrowser.hpp"
#include "addons/editor/EditorCommands.hpp"
#include "addons/editor/EditorExtension.hpp"
#include "addons/editor/EditorIcons.hpp"
#include "addons/editor/EditorLocalization.hpp"
#include "addons/editor/EditorMaterialLibrary.hpp"
#include "addons/editor/EditorScriptAssets.hpp"
#include "addons/editor/EditorUIInternal.hpp"
#include "addons/editor/EditorValueClipboard.hpp"
#include "addons/mesh_renderer/MeshBounds.hpp"
#include "addons/mesh_renderer/MeshRendererSerialization.hpp"
#include "addons/mesh_renderer/MeshSceneQueries.hpp"
#include "assets/AssetPipeline.hpp"
#include "assets/KMeshSerializer.hpp"
#include "assets/MeshTangents.hpp"
#include "assets/MeshletBuilder.hpp"
#include "core/Debug.hpp"
#include "core/PathUtf8.hpp"
#include "platform/StdFilesystem.hpp"
#include "serialization/SceneSerializer.hpp"

#include "imgui.h"
#include "imgui_internal.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <system_error>

namespace engine::renderer::addons::editor {

namespace {

namespace fs = std::filesystem;
namespace api = Nyx::Editor;
using Snapshot = std::shared_ptr<const api::Mesh>;

struct WindowEntry
{
    std::string file;       // relative to Assets/Editor
    std::string path;
    std::string title;      // last part of the path
    api::Window* (*create)() = nullptr;
    std::unique_ptr<api::Window> window;
    bool open = false;
    bool focus = false;
    uint64_t lastUsed = 0u;   // State::useCounter when it last had the focus
};

struct InspectorEntry
{
    std::string file;
    std::string title;
    std::unique_ptr<api::Inspector> inspector;
};

struct CommandEntry
{
    std::string file;
    std::string path;
    void (*run)(api::IEditor&) = nullptr;
};

struct HelperLine { math::Vec3 a, b; math::Vec4 color; };

struct State
{
    EditorToolActions actions;
    std::vector<WindowEntry> windows;
    std::vector<InspectorEntry> inspectors;
    std::vector<CommandEntry> commands;
    std::vector<std::string> pending;        // chosen in a menu, run outside of it
    std::vector<HelperLine> lines;
    // editor/tools.json of the open project.
    std::string settingsRoot;
    std::map<std::string, std::string> values;
    std::set<std::string> openPaths;
    std::set<std::string> enabledFiles;      // switched on in Manage Tools
    bool enabledSaved = false;               // false: tools.json is from before the switch
    bool manageOpen = false;
    std::string manageSearch;
    bool settingsDirty = false;
    // Last saved state of each mesh a tool has touched, for undo.
    std::map<std::string, Snapshot> meshes;
    bool undoOpen = false;
    uint64_t useCounter = 0u;
    std::map<std::string, std::pair<double, std::vector<std::string>>> assetLists;
};

State& Get()
{
    static State state;
    return state;
}

std::string LastPart(const std::string& path)
{
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1u);
}

// ---------------------------------------------------------------- project files

bool AssetFile(const EditorFrameContext& ctx, const std::string& path, fs::path& file)
{
    if (path.empty() || ctx.currentProjectRoot.empty() || !IsPortableAssetPath(path))
        return false;
    file = PathFromUtf8(ctx.currentProjectRoot) / "Assets" / PathFromUtf8(path);
    return true;
}

bool ReadFile(const fs::path& file, std::string& text)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        return false;
    text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

// Through a second file, so a crash or a full disk never leaves half a level.
bool WriteFile(const fs::path& file, const std::string& text)
{
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path temporary = file;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out)
        {
            out.close();
            fs::remove(temporary, ec);
            return false;
        }
    }
    fs::rename(temporary, file, ec);
    if (!ec)
        return true;
    std::error_code ignored;
    fs::remove(temporary, ignored);
    return false;
}

void LoadSettings(const EditorFrameContext& ctx)
{
    State& s = Get();
    s.settingsRoot = ctx.currentProjectRoot;
    s.values.clear();
    s.openPaths.clear();
    s.enabledSaved = false;
    s.enabledFiles = {"TerrainEditor.cpp"};   // new tools are off, so the menu stays short
    s.settingsDirty = false;
    std::string text, error;
    if (s.settingsRoot.empty() || !ReadFile(PathFromUtf8(s.settingsRoot) / "editor" / "tools.json", text))
        return;
    const auto root = serialization::JsonParser::Parse(text, error);
    if (!error.empty())
        return;
    if (const auto* open = root.Get("open"); open && open->IsArray())
        for (const auto& item : open->arrayVal)
            s.openPaths.insert(item.AsString());
    if (const auto* enabled = root.Get("enabled"); enabled && enabled->IsArray())
    {
        s.enabledSaved = true;
        s.enabledFiles.clear();
        for (const auto& item : enabled->arrayVal)
            s.enabledFiles.insert(item.AsString());
    }
    if (const auto* values = root.Get("values"); values && values->IsObject())
        for (const auto& [key, value] : values->objectVal)
            s.values[key] = value.AsString();
}

void SaveSettings()
{
    State& s = Get();
    if (!s.settingsDirty || s.settingsRoot.empty())
        return;
    s.settingsDirty = false;
    serialization::JsonWriter json;
    json.BeginObject();
    json.BeginArray("open");
    for (const auto& path : s.openPaths)
        json.WriteString("", path);
    json.EndArray();
    json.BeginArray("enabled");
    for (const auto& file : s.enabledFiles)
        json.WriteString("", file);
    json.EndArray();
    json.BeginObject("values");
    for (const auto& [key, value] : s.values)
        json.WriteString(key, value);
    json.EndObject();
    json.EndObject();
    if (!WriteFile(PathFromUtf8(s.settingsRoot) / "editor" / "tools.json", json.GetString()))
        Debug::LogWarning("EditorTools.cpp: editor/tools.json could not be written");
}

// "Sub/Tool.cpp" for <project>/Assets/Editor/Sub/Tool.cpp.
std::string ToolFile(const char* source)
{
    std::string file = source ? source : "";
    std::replace(file.begin(), file.end(), '\\', '/');
    const std::string folder = "/Assets/Editor/";
    const size_t at = file.rfind(folder);
    return at == std::string::npos ? LastPart(file) : file.substr(at + folder.size());
}

std::vector<std::string> SplitExtensions(const std::string& list)
{
    std::vector<std::string> result;
    std::stringstream in(list);
    std::string part;
    while (std::getline(in, part, ','))
    {
        std::erase(part, ' ');
        if (!part.empty())
            result.push_back(part.front() == '.' ? part : "." + part);
    }
    return result;
}

bool HasExtension(const fs::path& file, const std::vector<std::string>& extensions)
{
    std::string extension = PathToUtf8(file.extension());
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extensions.empty() || std::find(extensions.begin(), extensions.end(), extension) != extensions.end();
}

// ---------------------------------------------------------------------- meshes

bool ValidMesh(const api::Mesh& mesh)
{
    const size_t count = mesh.positions.size();
    if (count == 0u || mesh.indices.empty() || mesh.indices.size() % 3u != 0u ||
        (!mesh.normals.empty() && mesh.normals.size() != count) || (!mesh.uvs.empty() && mesh.uvs.size() != count) ||
        (!mesh.colors.empty() && mesh.colors.size() != count))
        return false;
    for (const auto& p : mesh.positions)
        if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
            return false;
    return std::all_of(mesh.indices.begin(), mesh.indices.end(), [count](uint32_t index) { return index < count; });
}

std::vector<assets::SubMeshData> ToSubmeshes(const api::Mesh& mesh)
{
    std::vector<assets::SubMeshData> result(1u);
    assets::SubMeshData& sub = result.front();
    const size_t count = mesh.positions.size();
    std::vector<math::Vec3> normals = mesh.normals;
    if (normals.empty())
    {
        normals.assign(count, math::Vec3{});
        for (size_t i = 0; i + 2u < mesh.indices.size(); i += 3u)
        {
            const uint32_t a = mesh.indices[i], b = mesh.indices[i + 1u], c = mesh.indices[i + 2u];
            const math::Vec3 face = math::Vec3::Cross(mesh.positions[b] - mesh.positions[a], mesh.positions[c] - mesh.positions[a]);
            normals[a] = normals[a] + face;
            normals[b] = normals[b] + face;
            normals[c] = normals[c] + face;
        }
        for (auto& n : normals)
            n = n.Length() > 1.0e-12f ? n.Normalized() : math::Vec3{0.f, 1.f, 0.f};
    }
    sub.positions.reserve(count * 3u);
    sub.normals.reserve(count * 3u);
    for (size_t i = 0; i < count; ++i)
    {
        sub.positions.insert(sub.positions.end(), {mesh.positions[i].x, mesh.positions[i].y, mesh.positions[i].z});
        sub.normals.insert(sub.normals.end(), {normals[i].x, normals[i].y, normals[i].z});
    }
    for (const auto& uv : mesh.uvs)
        sub.uvs.insert(sub.uvs.end(), {uv.x, uv.y});
    if (mesh.uvs.empty())
        sub.uvs.assign(count * 2u, 0.f);
    for (const auto& c : mesh.colors)
        sub.colors.insert(sub.colors.end(), {c.x, c.y, c.z, c.w});
    sub.indices = mesh.indices;
    (void)assets::EnsureTangents(sub);   // normal maps need them; the renderer's default is mirrored
    return result;
}

api::Mesh FromSubmeshes(const std::vector<assets::SubMeshData>& submeshes)
{
    api::Mesh mesh;
    for (const auto& sub : submeshes)
    {
        const uint32_t base = static_cast<uint32_t>(mesh.positions.size());
        const size_t count = sub.positions.size() / 3u;
        for (size_t i = 0; i < count; ++i)
        {
            mesh.positions.push_back({sub.positions[i * 3u], sub.positions[i * 3u + 1u], sub.positions[i * 3u + 2u]});
            mesh.normals.push_back(sub.normals.size() >= count * 3u
                ? math::Vec3{sub.normals[i * 3u], sub.normals[i * 3u + 1u], sub.normals[i * 3u + 2u]} : math::Vec3{0.f, 1.f, 0.f});
            mesh.uvs.push_back(sub.uvs.size() >= count * 2u ? math::Vec2{sub.uvs[i * 2u], sub.uvs[i * 2u + 1u]} : math::Vec2{});
        }
        if (sub.colors.size() >= count * 4u && count > 0u)
        {
            mesh.colors.resize(base, math::Vec4{1.f, 1.f, 1.f, 1.f});
            for (size_t i = 0; i < count; ++i)
                mesh.colors.push_back({sub.colors[i * 4u], sub.colors[i * 4u + 1u], sub.colors[i * 4u + 2u], sub.colors[i * 4u + 3u]});
        }
        else if (!mesh.colors.empty())
            mesh.colors.resize(mesh.positions.size(), math::Vec4{1.f, 1.f, 1.f, 1.f});
        for (const uint32_t index : sub.indices)
            mesh.indices.push_back(base + index);
    }
    return mesh;
}

// The registry's mesh under this path gets the new data; materials stay.
void ApplyMesh(EditorFrameContext& ctx, const std::string& path, std::vector<assets::SubMeshData> submeshes,
               uint64_t fileTime = 0u)
{
    auto asset = std::make_unique<assets::MeshAsset>();
    asset->debugName = LastPart(path);
    asset->state = assets::AssetState::Loaded;
    asset->submeshes = std::move(submeshes);
    asset->gpuStatus.dirty = true;
    const MeshHandle known = ctx.registry.FindMeshByPath(path);
    if (const auto* old = ctx.registry.meshes.Get(known))
    {
        asset->materialHandles = old->materialHandles;
        asset->lastModifiedTimestamp = old->lastModifiedTimestamp;
    }
    if (fileTime != 0u)
        asset->lastModifiedTimestamp = fileTime;
    const MeshHandle handle = ctx.registry.ReplaceOrAddMesh(path, std::move(asset));
    std::vector<EntityID> users;
    std::as_const(ctx.world).View<MeshComponent>([&](EntityID id, const MeshComponent& mesh) {
        if (mesh.meshAssetPath == path || mesh.mesh == handle)
            users.push_back(id);
    });
    for (const EntityID id : users)
        mesh_renderer::UpdateLocalBoundsForEntity(ctx.world, id, ctx.registry);
}

bool StoreMesh(EditorFrameContext& ctx, const std::string& path, const api::Mesh& mesh)
{
    fs::path file;
    if (!AssetFile(ctx, path, file))
        return false;
    auto submeshes = ToSubmeshes(mesh);
    assets::EnsureMeshlets(submeshes);
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    if (!assets::KMeshSave(file, submeshes))
        return false;
    // So the hot reload does not read the file back.
    const uint64_t fileTime = platform::StdFilesystem{}.GetFileStats(PathToUtf8(file).c_str()).lastModifiedTimestamp;
    ApplyMesh(ctx, path, std::move(submeshes), fileTime);
    return true;
}

void NotifyUndoRedo(EditorFrameContext& ctx);

// ---------------------------------------------------------------- IEditor

class EditorApi final : public api::IEditor
{
public:
    explicit EditorApi(EditorFrameContext& frame) : ctx(frame) {}

    ecs::World& World() override { return ctx.world; }
    bool Alive(EntityID entity) const override { return entity.IsValid() && ctx.world.IsAlive(entity); }
    std::vector<EntityID> Selection() const override { return GetSelectedEntities(ctx); }
    void Select(std::span<const EntityID> entities) override
    {
        std::vector<EntityID> alive;
        for (const EntityID entity : entities)
            if (Alive(entity))
                alive.push_back(entity);
        if (alive.empty())
            ClearMultiSelection(ctx);
        else
            SetMultiSelection(ctx, alive, alive.front());
        if (alive.empty())
            ctx.state.selectedEntity = NULL_ENTITY;
    }
    std::string Name(EntityID entity) const override
    {
        const auto* name = Alive(entity) ? std::as_const(ctx.world).Get<NameComponent>(entity) : nullptr;
        return name ? name->name : std::string();
    }
    math::Vec3 Position(EntityID entity) const override
    {
        if (!Alive(entity))
            return {};
        // The world matrix of an object changed in this frame is not current yet.
        const auto* transform = std::as_const(ctx.world).Get<TransformComponent>(entity);
        const auto* parent = std::as_const(ctx.world).Get<ParentComponent>(entity);
        if (transform && (!parent || !parent->parent.IsValid()))
            return transform->localPosition;
        const auto* world = std::as_const(ctx.world).Get<WorldTransformComponent>(entity);
        return world ? world->position : math::Vec3{};
    }
    bool SetPosition(EntityID entity, const math::Vec3& position) override
    {
        if (!Alive(entity) || !ctx.world.Has<TransformComponent>(entity))
            return false;
        return EditComponents<TransformComponent>(ctx, "history.position", entity, [&] {
            detail::SetWorldPosition(ctx, entity, *ctx.world.Get<TransformComponent>(entity), position);
        });
    }
    bool SetTransform(EntityID entity, const math::Vec3& position, const math::Vec3& euler, const math::Vec3& scale) override
    {
        if (!Alive(entity) || !ctx.world.Has<TransformComponent>(entity))
            return false;
        return EditComponents<TransformComponent>(ctx, "history.position", entity, [&] {
            detail::SetWorldTransform(ctx, entity, *ctx.world.Get<TransformComponent>(entity),
                math::Mat4::TRS(position, math::Quat::FromEulerDeg(euler.x, euler.y, euler.z), scale));
        });
    }
    bool Raycast(const api::Ray& ray, api::Hit& hit, EntityID only) override
    {
        mesh_renderer::MeshCollisionPipeline pipeline;
        pipeline.Build(ctx.world);
        mesh_renderer::MeshCollisionRaycastOptions options{};
        options.includeEntity = [&](EntityID entity) {
            return (!only.IsValid() || entity == only) && detail::IsScenePickEntity(ctx.world, entity);
        };
        collision::RaycastHit found{};
        if (!pipeline.Raycast(ctx.world, ctx.registry, collision::Ray{ray.origin, ray.direction}, 1.0e5f, found, options))
            return false;
        hit = {found.entity, found.position, found.normal, found.distance};
        return true;
    }

    EntityID Create(const std::string& name, const math::Vec3& position, EntityID parent) override
    {
        return CreateEditorEntity(ctx, "history.create_entity", name.c_str(), Alive(parent) ? parent : NULL_ENTITY, {}, &position);
    }
    EntityID Place(const std::string& asset, const math::Vec3& position) override
    {
        fs::path file;
        std::error_code ec;
        if (!AssetFile(ctx, asset, file) || !fs::exists(file, ec))
        {
            LogError("Place: file not found: " + asset);
            return NULL_ENTITY;
        }
        return PlaceAssetInScene(ctx, file, &position);
    }
    EntityID CreateMesh(const std::string& name, const std::string& mesh, const math::Vec3& position) override
    {
        fs::path file;
        std::error_code ec;
        if (!ctx.assetPipeline || !AssetFile(ctx, mesh, file) || !fs::exists(file, ec))
        {
            LogError("CreateMesh: call SaveMesh first, file not found: " + mesh);
            return NULL_ENTITY;
        }
        return CreateEditorEntity(ctx, "history.create_mesh", name.c_str(), NULL_ENTITY, [&](EntityID entity) {
            ctx.world.Add<MeshComponent>(entity, MeshComponent{}).meshAssetPath = mesh;
            ctx.world.Add<BoundsComponent>(entity);
            const std::span<const EntityID> target{&entity, 1u};
            engine::addons::mesh_renderer::ResolveMeshAssetBindings(*ctx.assetPipeline, ctx.registry, ctx.world, target);
            ResolveMaterialAssetBindings(ctx, target);
            mesh_renderer::UpdateLocalBoundsForEntity(ctx.world, entity, ctx.registry);
        }, &position);
    }
    bool Delete(EntityID entity) override
    {
        if (!Alive(entity))
            return false;
        std::vector<EntityID> selection = GetSelectedEntities(ctx);
        SetMultiSelection(ctx, std::span<const EntityID>{&entity, 1u}, entity);
        const bool deleted = DestroySelectedEntityHierarchies(ctx);
        Select(selection);
        return deleted;
    }
    bool SetMaterial(EntityID entity, const std::string& material) override
    {
        fs::path file;
        return Alive(entity) && AssetFile(ctx, material, file) &&
               AssignMaterialAssetToEntities(ctx, std::span<const EntityID>{&entity, 1u}, file);
    }
    bool AddComponent(EntityID entity, const std::string& component) override
    {
        std::string error;
        if (Alive(entity) && AddEditorComponent(ctx, entity, component, "box", error))
            return true;
        LogError("AddComponent " + component + ": " + error);
        return false;
    }
    bool SetFields(EntityID entity, const std::string& component, const std::string& json) override
    {
        std::string error;
        std::vector<std::string> ignored;
        const auto fields = serialization::JsonParser::Parse(json, error);
        const uint32_t type = FindComponentTypeId(ctx.world, component);
        if (error.empty() && type == UINT32_MAX)
            error = "unknown component";
        if (error.empty() && Alive(entity) && SetEditorComponentFields(ctx, entity, type, fields, error, ignored))
        {
            for (const auto& name : ignored)
                LogError("SetFields " + component + ": unknown field " + name);
            return true;
        }
        LogError("SetFields " + component + ": " + error);
        return false;
    }
    bool AddScript(EntityID entity, const std::string& scriptClass) override
    {
        if (!Alive(entity))
            return false;
        AddScriptClassToEntity(ctx, entity, scriptClass);
        return true;
    }
    bool BeginUndo(const std::string& label) override
    {
        if (Get().undoOpen)
            return false;
        Get().undoOpen = BeginEditorTransaction(ctx, label.c_str());
        return Get().undoOpen;
    }
    void EndUndo() override
    {
        if (!Get().undoOpen)
            return;
        Get().undoOpen = false;
        (void)CommitEditorTransaction(ctx);
    }

    std::vector<std::string> Assets(const std::string& extensions) override
    {
        auto& cached = Get().assetLists[extensions];
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (cached.first > 0.0 && now - cached.first < 1.0)
            return cached.second;
        cached = {now, {}};
        if (ctx.currentProjectRoot.empty())
            return {};
        const fs::path root = PathFromUtf8(ctx.currentProjectRoot) / "Assets";
        const auto wanted = SplitExtensions(extensions);
        std::error_code ec;
        for (auto it = fs::recursive_directory_iterator(root, fs::directory_options::skip_permission_denied, ec);
             !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        {
            std::error_code ignored;
            if (it->path().filename().native().front() == '.')
            {
                if (it->is_directory(ignored))
                    it.disable_recursion_pending();
                continue;
            }
            if (it->is_regular_file(ignored) && HasExtension(it->path(), wanted))
                cached.second.push_back(PathToGenericUtf8(it->path().lexically_relative(root)));
        }
        std::sort(cached.second.begin(), cached.second.end());
        return cached.second;
    }
    bool ReadText(const std::string& path, std::string& text) override
    {
        fs::path file;
        return AssetFile(ctx, path, file) && ReadFile(file, text);
    }
    bool SaveText(const std::string& path, const std::string& text, const std::string& undoLabel) override
    {
        fs::path file;
        if (!AssetFile(ctx, path, file))
        {
            LogError("SaveText: not a path inside Assets: " + path);
            return false;
        }
        std::string before;
        const bool existed = ReadFile(file, before);
        if (!WriteFile(file, text))
        {
            LogError("SaveText: could not write " + path);
            return false;
        }
        Get().assetLists.clear();
        if (!undoLabel.empty() && (!existed || before != text))
            Record(undoLabel,
                [file, before, existed](EditorFrameContext& frame) {
                    std::error_code ec;
                    const bool ok = existed ? WriteFile(file, before) : fs::remove(file, ec) || !ec;
                    NotifyUndoRedo(frame);
                    return ok;
                },
                [file, text](EditorFrameContext& frame) {
                    const bool ok = WriteFile(file, text);
                    NotifyUndoRedo(frame);
                    return ok;
                });
        return true;
    }

    bool ReadMesh(const std::string& path, api::Mesh& mesh) override
    {
        const auto* asset = ctx.registry.meshes.Get(ctx.registry.FindMeshByPath(path));
        if (asset && asset->state == assets::AssetState::Loaded && !asset->submeshes.empty())
        {
            mesh = FromSubmeshes(asset->submeshes);
            return true;
        }
        const Snapshot saved = Saved(path);
        if (saved)
            mesh = *saved;
        return saved != nullptr;
    }
    bool ShowMesh(const std::string& path, const api::Mesh& mesh) override
    {
        fs::path file;
        if (!CheckMesh("ShowMesh", path, mesh, file))
            return false;
        (void)Saved(path);   // the state undo returns to, before it is replaced
        ApplyMesh(ctx, path, ToSubmeshes(mesh));
        return true;
    }
    bool SaveMesh(const std::string& path, const api::Mesh& mesh, const std::string& undoLabel) override
    {
        fs::path file;
        if (!CheckMesh("SaveMesh", path, mesh, file))
            return false;
        const Snapshot before = Saved(path);
        if (!StoreMesh(ctx, path, mesh))
        {
            LogError("SaveMesh: could not write " + path);
            return false;
        }
        Get().assetLists.clear();
        const Snapshot after = std::make_shared<api::Mesh>(mesh);
        Get().meshes[path] = after;
        if (!undoLabel.empty() && before)
        {
            const auto restore = [path](EditorFrameContext& frame, const Snapshot& state) {
                const bool ok = StoreMesh(frame, path, *state);
                Get().meshes[path] = state;
                NotifyUndoRedo(frame);
                return ok;
            };
            Record(undoLabel, [restore, before](EditorFrameContext& frame) { return restore(frame, before); },
                              [restore, after](EditorFrameContext& frame) { return restore(frame, after); });
        }
        return true;
    }

    std::string Setting(const std::string& key, const std::string& fallback) const override
    {
        const auto it = Get().values.find(key);
        return it == Get().values.end() ? fallback : it->second;
    }
    void SetSetting(const std::string& key, const std::string& value) override
    {
        auto [it, added] = Get().values.try_emplace(key, value);
        if (!added && it->second == value)
            return;
        it->second = value;
        Get().settingsDirty = true;
    }
    bool Playing() const override { return ctx.playActive; }
    float DeltaSeconds() const override { return ctx.deltaSeconds; }
    void Log(const std::string& text) override { Debug::Log("[Editor tool] %s", text.c_str()); }
    void LogError(const std::string& text) override { Debug::LogError("[Editor tool] %s", text.c_str()); }

private:
    bool EditComponent(EntityID entity, uint32_t type, const std::string& label, const std::function<void()>& change) override
    {
        if (!Alive(entity))
            return false;
        const EditorComponentTarget target{entity, type};
        return EditComponents(ctx, label.c_str(), std::span<const EditorComponentTarget>{&target, 1u}, change);
    }
    bool CheckMesh(const char* what, const std::string& path, const api::Mesh& mesh, fs::path& file)
    {
        if (!AssetFile(ctx, path, file) || !path.ends_with(".kmesh"))
            LogError(std::string(what) + ": the path must be inside Assets and end with .kmesh: " + path);
        else if (!ValidMesh(mesh))
            LogError(std::string(what) + ": the mesh is empty or an index or array size does not fit: " + path);
        else
            return true;
        return false;
    }
    Snapshot Saved(const std::string& path)
    {
        auto& meshes = Get().meshes;
        if (const auto it = meshes.find(path); it != meshes.end())
            return it->second;
        fs::path file;
        std::vector<assets::SubMeshData> submeshes;
        std::error_code ec;
        if (!AssetFile(ctx, path, file) || !fs::exists(file, ec) || !assets::KMeshTryLoad(file, submeshes))
            return nullptr;
        return meshes[path] = std::make_shared<api::Mesh>(FromSubmeshes(submeshes));
    }
    void Record(const std::string& label, std::function<bool(EditorFrameContext&)> undo,
                std::function<bool(EditorFrameContext&)> redo)
    {
        EditorHistoryOperation operation{std::move(undo), std::move(redo)};
        if (AddEditorTransactionOperation(ctx, operation))
            return;
        if (!BeginEditorTransaction(ctx, label.c_str()))
            return;
        (void)AddEditorTransactionOperation(ctx, std::move(operation));
        (void)CommitEditorTransaction(ctx);
    }

    EditorFrameContext& ctx;
};

// ------------------------------------------------------------------- IGui

class GuiApi final : public api::IGui
{
public:
    explicit GuiApi(EditorFrameContext& frame) : ctx(frame) {}
    // What a tool left open (also after an exception) must not leak into the editor.
    ~GuiApi()
    {
        while (m_disabled > 0) EndDisabled();
        while (m_lists > 0) EndList();
    }

    void Text(const std::string& text) override { ImGui::TextUnformatted(text.data(), text.data() + text.size()); }
    void Hint(const std::string& text) override
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", text.c_str());
        ImGui::PopStyleColor();
    }
    void Header(const std::string& text) override { ImGui::SeparatorText(text.c_str()); }
    void Separator() override { ImGui::Separator(); }
    void Spacing() override { ImGui::Spacing(); }
    void SameLine() override { ImGui::SameLine(); }
    void Tooltip(const std::string& text) override { ImGui::SetItemTooltip("%s", text.c_str()); }

    bool Button(const std::string& label, float width) override { return ImGui::Button(Id(label), ImVec2(width, 0.f)); }
    bool Checkbox(const std::string& label, bool& value) override { return value_ui::Checkbox(Id(label), &value); }
    bool Slider(const std::string& label, float& value, float min, float max) override
    {
        return value_ui::SliderFloat(Id(label), &value, min, max);
    }
    bool Slider(const std::string& label, int& value, int min, int max) override
    {
        return value_ui::SliderInt(Id(label), &value, min, max);
    }
    bool Drag(const std::string& label, float& value, float speed, float min, float max) override
    {
        return value_ui::DragFloat(Id(label), &value, speed, min, max);
    }
    bool Drag(const std::string& label, math::Vec3& value, float speed) override
    {
        return value_ui::DragFloat3(Id(label), &value.x, speed);
    }
    bool TextField(const std::string& label, std::string& value) override
    {
        std::vector<char> buffer(std::max<size_t>(value.size() + 1u, 4096u), '\0');
        std::memcpy(buffer.data(), value.data(), value.size());
        if (!value_ui::InputText(Id(label), buffer.data(), buffer.size()))
            return false;
        value = buffer.data();
        return true;
    }
    bool Choice(const std::string& label, int& index, const std::vector<std::string>& items) override
    {
        std::vector<const char*> names;
        for (const auto& item : items)
            names.push_back(item.c_str());
        return !names.empty() && value_ui::Combo(Id(label), &index, names.data(), static_cast<int>(names.size()));
    }
    bool Color(const std::string& label, math::Vec4& value) override { return value_ui::ColorEdit4(Id(label), &value.x); }
    bool Asset(const std::string& label, std::string& path, const std::string& extensions) override
    {
        const auto wanted = SplitExtensions(extensions);
        std::string dropped;
        bool clear = false;
        EditorAssetFieldOptions options;
        options.hint = Translate("editor_tools.drop_file");
        options.menu = [&] {
            if (!path.empty())
                clear = ImGui::MenuItem(TranslateLabel("common.remove", "tool_asset_clear").c_str());
        };
        options.afterField = [&] {
            if (!ImGui::BeginDragDropTarget())
                return;
            const ImGuiPayload* payload = ImGui::GetDragDropPayload();
            if (payload && (std::strncmp(payload->DataType, "KROM_ASSET_", 11u) == 0 || payload->IsDataType("KROM_MOVE_FILE")) &&
                payload->Data && payload->DataSize > 0)
            {
                std::string text(static_cast<const char*>(payload->Data), static_cast<size_t>(payload->DataSize));
                text = text.c_str();
                fs::path file = PathFromUtf8(text);
                if (file.is_absolute())
                    file = file.lexically_relative(PathFromUtf8(ctx.currentProjectRoot) / "Assets");
                const std::string relative = PathToGenericUtf8(file);
                if (!relative.empty() && IsPortableAssetPath(relative) && HasExtension(file, wanted) &&
                    ImGui::AcceptDragDropPayload(payload->DataType))
                    dropped = relative;
            }
            ImGui::EndDragDropTarget();
        };
        (void)EditorAssetField(ctx, Id(label), path.empty() ? std::string() : LastPart(path), path, options);
        if (!dropped.empty() && dropped != path)
        {
            path = dropped;
            return true;
        }
        if (clear)
            path.clear();
        return clear;
    }
    bool Selectable(const std::string& label, bool selected) override { return ImGui::Selectable(Id(label), selected); }
    bool ImageButton(const std::string& id, const std::string& texture, float size, bool selected) override
    {
        if (selected)
            ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        const auto* picture = ctx.state.assetBrowser ? GetAssetTextureThumbnail(ctx, texture) : nullptr;
        const bool pressed = picture && picture->imguiId
            ? ImGui::ImageButton(Id(id), reinterpret_cast<ImTextureID>(picture->imguiId), ImVec2(size, size))
            : ImGui::Button((LastPart(texture) + "###" + Id(id)).c_str(), ImVec2(size, size));
        if (selected)
            ImGui::PopStyleColor();
        return pressed;
    }
    void Progress(float fraction, const std::string& text) override
    {
        ImGui::ProgressBar(fraction, ImVec2(-1.f, 0.f), text.empty() ? nullptr : text.c_str());
    }
    bool Fold(const std::string& label, bool open) override
    {
        return ImGui::CollapsingHeader(Id(label), open ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None);
    }
    void BeginList(const std::string& id, float height) override
    {
        ImGui::BeginChild(Id(id), ImVec2(0.f, height), ImGuiChildFlags_Borders);
        ++m_lists;
    }
    void EndList() override
    {
        if (m_lists == 0)
            return;
        --m_lists;
        ImGui::EndChild();
    }
    void BeginDisabled(bool disabled) override { ImGui::BeginDisabled(disabled); ++m_disabled; }
    void EndDisabled() override
    {
        if (m_disabled == 0)
            return;
        --m_disabled;
        ImGui::EndDisabled();
    }
    float Width() const override { return ImGui::GetContentRegionAvail().x; }

private:
    // ImGui needs a label to tell widgets apart.
    static const char* Id(const std::string& label) { return label.empty() ? "##unnamed" : label.c_str(); }

    EditorFrameContext& ctx;
    int m_lists = 0;
    int m_disabled = 0;
};

// ----------------------------------------------------------------- IScene

class SceneApi final : public api::IScene
{
public:
    // mouseFree: no other window has taken the mouse in this frame.
    SceneApi(EditorFrameContext& frame, bool mouseFree) : ctx(frame), m_inside(mouseFree && EditorMouseInSceneView(frame)) {}
    bool usesMouse = false;

    bool MouseInside() const override { return m_inside; }
    api::Ray MouseRay() const override
    {
        api::Ray ray{{}, {0.f, 0.f, -1.f}};
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        (void)EditorScreenRay(ctx, {mouse.x, mouse.y}, ray.origin, ray.direction);
        return ray;
    }
    bool Pressed(api::MouseButton button) const override { return m_inside && ImGui::IsMouseClicked(static_cast<int>(button)); }
    bool Down(api::MouseButton button) const override { return ImGui::IsMouseDown(static_cast<int>(button)); }
    bool Released(api::MouseButton button) const override { return ImGui::IsMouseReleased(static_cast<int>(button)); }
    bool Shift() const override { return ImGui::GetIO().KeyShift; }
    bool Ctrl() const override { return ImGui::GetIO().KeyCtrl; }
    bool Alt() const override { return ImGui::GetIO().KeyAlt; }
    void UseMouse() override { usesMouse = true; }

    void Line(const math::Vec3& from, const math::Vec3& to, const math::Vec4& color) override
    {
        if (Get().lines.size() < 20000u)
            Get().lines.push_back({from, to, color});
    }
    void Circle(const math::Vec3& center, const math::Vec3& normal, float radius, const math::Vec4& color) override
    {
        const math::Vec3 up = normal.Length() > 1.0e-6f ? normal.Normalized() : math::Vec3{0.f, 1.f, 0.f};
        const math::Vec3 side = math::Vec3::Cross(std::fabs(up.y) < 0.9f ? math::Vec3{0.f, 1.f, 0.f} : math::Vec3{1.f, 0.f, 0.f}, up).Normalized();
        const math::Vec3 front = math::Vec3::Cross(up, side);
        constexpr int kSteps = 48;
        math::Vec3 last = center + side * radius;
        for (int i = 1; i <= kSteps; ++i)
        {
            const float angle = 2.f * math::PI * static_cast<float>(i) / kSteps;
            const math::Vec3 next = center + side * (radius * std::cos(angle)) + front * (radius * std::sin(angle));
            Line(last, next, color);
            last = next;
        }
    }
    void Box(const math::Vec3& min, const math::Vec3& max, const math::Vec4& color) override
    {
        const auto corner = [&](int i) {
            return math::Vec3{i & 1 ? max.x : min.x, i & 2 ? max.y : min.y, i & 4 ? max.z : min.z};
        };
        for (int i = 0; i < 8; ++i)
            for (const int axis : {1, 2, 4})
                if (!(i & axis))
                    Line(corner(i), corner(i | axis), color);
    }

private:
    EditorFrameContext& ctx;
    bool m_inside = false;
};

// ---------------------------------------------------------------- running tools

// Project code must not take the editor down with an exception. False: it failed.
template<typename Call>
bool Guarded(EditorFrameContext& ctx, const std::string& name, Call&& call)
{
    std::string error;
    try
    {
        call();
        return true;
    }
    catch (const std::exception& exception) { error = exception.what(); }
    catch (...) { error = "unknown exception"; }
    EditorApi(ctx).EndUndo();
    Debug::LogError("[Editor tool] %s", TranslateWithValue("editor_tools.failed", name + ": " + error).c_str());
    return false;
}

void CloseWindow(EditorFrameContext& ctx, WindowEntry& entry, bool remember)
{
    if (entry.window)
    {
        EditorApi editor(ctx);
        (void)Guarded(ctx, entry.title, [&] { entry.window->OnClose(editor); });
        editor.EndUndo();
        entry.window.reset();
    }
    entry.open = false;
    if (!remember && Get().openPaths.erase(entry.path) > 0u)
        Get().settingsDirty = true;
}

void OpenWindow(EditorFrameContext& ctx, WindowEntry& entry)
{
    EditorApi editor(ctx);
    entry.open = Guarded(ctx, entry.title, [&] {
        entry.window.reset(entry.create());
        entry.window->OnOpen(editor);
    });
    if (!entry.open)
    {
        entry.window.reset();
        return;
    }
    entry.focus = true;
    entry.lastUsed = ++Get().useCounter;
    if (Get().openPaths.insert(entry.path).second)
        Get().settingsDirty = true;
}

void NotifyUndoRedo(EditorFrameContext& ctx)
{
    EditorApi editor(ctx);
    for (auto& entry : Get().windows)
        if (entry.window && !Guarded(ctx, entry.title, [&] { entry.window->OnUndoRedo(editor); }))
            CloseWindow(ctx, entry, false);
}

class ToolsExtension final : public IEditorExtension
{
public:
    const char* Name() const override { return "project-tools"; }

    void AppendMenuCommands(std::vector<EditorMenuCommand>& commands) override
    {
        State& s = Get();
        const auto queue = [&s](const std::string& path) { return [&s, path] { s.pending.push_back(path); }; };
        // Tools of the project have one place: Tools > Project Tools. A tool that names a
        // menu of its own ("Level/Build") keeps it. The check mark shows an open window.
        const std::string group = std::string("Tools/") + Translate("editor_tools.menu") + "/";
        const auto place = [&group](const std::string& path) {
            if (path.starts_with("Tools/"))
                return group + path.substr(6u);
            return path.find('/') == std::string::npos ? group + path : path;
        };
        const size_t before = commands.size();
        for (const auto& window : s.windows)
            if (s.enabledFiles.contains(window.file))
                commands.push_back({place(window.path), queue(window.path), window.open});
        for (const auto& command : s.commands)
            if (s.enabledFiles.contains(command.file))
                commands.push_back({place(command.path), queue(command.path), false});
        if (!s.actions.create)
            return;
        const bool separator = std::any_of(commands.begin() + static_cast<std::ptrdiff_t>(before), commands.end(),
                                           [&](const auto& command) { return command.path.starts_with(group); });
        commands.push_back({group + Translate("editor_tools.manage"), [&s] { s.manageOpen = true; }, false, separator});
        // The list opens with it: a new tool is switched on there.
        commands.push_back({group + Translate("editor_tools.new"), [&s] { s.manageOpen = true; s.actions.create("NewTool"); }, false});
        commands.push_back({group + Translate("editor_tools.rebuild"), s.actions.rebuild, false});
    }

    void DrawWindows(EditorFrameContext& ctx) override
    {
        State& s = Get();
        const auto pending = std::move(s.pending);
        s.pending.clear();
        for (const auto& path : pending)
            (void)RunEditorTool(ctx, path);

        EditorApi editor(ctx);
        for (auto& entry : s.windows)
        {
            if (!entry.window)
                continue;
            bool open = true;
            bool ok = true;
            ImGui::SetNextWindowSize(ImVec2(360.f, 480.f), ImGuiCond_FirstUseEver);
            const ImVec2 corner = ImGui::GetMainViewport()->Pos;
            ImGui::SetNextWindowPos(ImVec2(corner.x + 320.f, corner.y + 110.f), ImGuiCond_FirstUseEver);
            if (entry.focus)
                ImGui::SetNextWindowFocus();
            entry.focus = false;
            if (ImGui::Begin((entry.title + "###tool:" + entry.path).c_str(), &open))
            {
                if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
                    entry.lastUsed = ++s.useCounter;
                value_ui::GridScope grid;
                GuiApi gui(ctx);
                ok = Guarded(ctx, entry.title, [&] { entry.window->OnGui(editor, gui); });
            }
            ImGui::End();
            if (!open || !ok)
                CloseWindow(ctx, entry, false);
        }
        if (s.manageOpen)
            DrawManageWindow(ctx);
        if (!ImGui::IsAnyItemActive())
            SaveSettings();
    }

    bool UpdateViewportInput(EditorFrameContext& ctx) override
    {
        State& s = Get();
        s.lines.clear();
        bool usesMouse = false;
        EditorApi editor(ctx);
        // Two open tools must not both work with one click: the window used last goes first.
        std::vector<WindowEntry*> order;
        for (auto& entry : s.windows)
            order.push_back(&entry);
        std::stable_sort(order.begin(), order.end(), [](const auto* a, const auto* b) { return a->lastUsed > b->lastUsed; });
        for (auto* window : order)
        {
            auto& entry = *window;
            if (!entry.window)
                continue;
            SceneApi scene(ctx, !usesMouse);
            if (!Guarded(ctx, entry.title, [&] { entry.window->OnScene(editor, scene); }))
                CloseWindow(ctx, entry, false);
            usesMouse = usesMouse || scene.usesMouse;
        }
        return usesMouse;
    }

    void DrawViewport(EditorFrameContext& ctx) override
    {
        if (ctx.debugDraw)
            for (const auto& line : Get().lines)
                ctx.debugDraw->Line(line.a, line.b, line.color);
        Get().lines.clear();
    }

    void DrawInspectorSections(EditorFrameContext& ctx, EntityID entity) override
    {
        EditorApi editor(ctx);
        auto& inspectors = Get().inspectors;
        for (auto it = inspectors.begin(); it != inspectors.end();)
        {
            if (!Get().enabledFiles.contains(it->file))
            {
                ++it;
                continue;
            }
            const bool ok = Guarded(ctx, it->title, [&] {
                if (!it->inspector->Shows(editor, entity) ||
                    !EditorComponentHeader((it->title + "###toolsection:" + it->title).c_str(), nullptr, 0xffffffffu))
                    return;
                ImGui::PushID(it->title.c_str());
                try
                {
                    value_ui::GridScope grid;
                    GuiApi gui(ctx);
                    it->inspector->OnGui(editor, gui, entity);
                }
                catch (...)
                {
                    ImGui::PopID();
                    throw;
                }
                ImGui::PopID();
            });
            it = ok ? it + 1 : inspectors.erase(it);
            if (!ctx.world.IsAlive(entity))
                return;
        }
    }

private:
    // The scripts of Assets/Editor with a check mark that switches each on and off.
    static void DrawManageWindow(EditorFrameContext& ctx)
    {
        State& s = Get();
        ImGui::SetNextWindowSize(ImVec2(360.f, 420.f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_FirstUseEver, ImVec2(0.5f, 0.5f));
        if (ImGui::Begin((std::string(Translate("editor_tools.manage_title")) + "###manage_tools").c_str(), &s.manageOpen))
        {
            const auto tools = EditorToolFiles();
            const auto lower = [](std::string text) {
                std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return text;
            };
            char search[128]{};
            s.manageSearch.copy(search, sizeof(search) - 1u);
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputTextWithHint("##search", (std::string(ICON_LC_SEARCH "  ") + Translate("settings.search")).c_str(), search, sizeof(search)))
                s.manageSearch = search;
            ImGui::Spacing();
            if (ImGui::BeginChild("##tools"))
            {
                if (tools.empty())
                    ImGui::TextWrapped("%s", Translate("editor_tools.manage_empty"));
                const std::string wanted = lower(s.manageSearch);
                for (const auto& file : tools)
                {
                    // Named after its window, a script without one after its file.
                    const auto window = std::find_if(s.windows.begin(), s.windows.end(), [&](const auto& entry) { return entry.file == file; });
                    const std::string name = window != s.windows.end() ? window->title : PathToUtf8(PathFromUtf8(file).stem());
                    if (lower(name + " " + file).find(wanted) == std::string::npos)
                        continue;
                    bool enabled = s.enabledFiles.contains(file);
                    if (ImGui::Checkbox((name + "###manage:" + file).c_str(), &enabled))
                        SetEditorToolEnabled(ctx, file, enabled);
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", file.c_str());
                }
            }
            ImGui::EndChild();
        }
        ImGui::End();
    }
};

} // namespace

void RegisterEditorTools(EditorToolActions actions)
{
    Get().actions = std::move(actions);
    for (const auto& extension : EditorExtensions())
        if (std::strcmp(extension->Name(), "project-tools") == 0)
            return;
    RegisterEditorExtension(std::make_unique<ToolsExtension>());
}

void LoadEditorTools(EditorFrameContext& ctx, const api::Registration* first)
{
    State& s = Get();
    UnloadEditorTools(&ctx);
    if (s.settingsRoot != ctx.currentProjectRoot)
    {
        s.meshes.clear();
        LoadSettings(ctx);
    }
    for (const auto* entry = first; entry; entry = entry->next)
    {
        const std::string path = entry->path ? entry->path : "";
        const std::string file = ToolFile(entry->file);
        if (path.empty())
        {
            Debug::LogError("[Editor tool] an entry without a name was left out");
            continue;
        }
        if (entry->window)
            s.windows.push_back({file, path, LastPart(path), entry->window, nullptr, false, false, 0u});
        else if (entry->command)
            s.commands.push_back({file, path, entry->command});
        else if (entry->inspector)
            (void)Guarded(ctx, path, [&] {
                s.inspectors.push_back({file, path, std::unique_ptr<api::Inspector>(entry->inspector())});
            });
    }
    // Static initialisation order is not fixed between files; the menu order is.
    const auto byPath = [](const auto& a, const auto& b) { return a.path < b.path; };
    std::sort(s.windows.begin(), s.windows.end(), byPath);
    std::sort(s.commands.begin(), s.commands.end(), byPath);
    std::sort(s.inspectors.begin(), s.inspectors.end(), [](const auto& a, const auto& b) { return a.title < b.title; });
    // A window that was open in a project from before the switch stays in use.
    if (!s.enabledSaved)
        for (const auto& entry : s.windows)
            if (s.openPaths.contains(entry.path))
                s.enabledFiles.insert(entry.file);
    for (auto& entry : s.windows)
        if (s.openPaths.contains(entry.path) && s.enabledFiles.contains(entry.file))
        {
            OpenWindow(ctx, entry);
            entry.focus = false;
        }
}

void UnloadEditorTools(EditorFrameContext* ctx)
{
    State& s = Get();
    for (auto& entry : s.windows)
    {
        if (ctx)
            CloseWindow(*ctx, entry, true);
        entry.window.reset();
    }
    s.windows.clear();
    s.inspectors.clear();
    s.commands.clear();
    s.pending.clear();
    s.lines.clear();
    s.undoOpen = false;
    s.assetLists.clear();
    SaveSettings();
    if (!ctx || s.settingsRoot != ctx->currentProjectRoot)
    {
        s.settingsRoot.clear();
        s.meshes.clear();
    }
}

bool RunEditorTool(EditorFrameContext& ctx, const std::string& path)
{
    State& s = Get();
    for (auto& entry : s.windows)
        if (entry.path == path && s.enabledFiles.contains(entry.file))
        {
            if (entry.open)
                CloseWindow(ctx, entry, false);
            else
                OpenWindow(ctx, entry);
            return true;
        }
    for (const auto& command : s.commands)
        if (command.path == path && s.enabledFiles.contains(command.file))
        {
            EditorApi editor(ctx);
            const bool ok = Guarded(ctx, LastPart(path), [&] { command.run(editor); });
            editor.EndUndo();
            return ok;
        }
    return false;
}

void SetEditorToolEnabled(EditorFrameContext& ctx, const std::string& file, bool enabled)
{
    State& s = Get();
    if (enabled ? !s.enabledFiles.insert(file).second : s.enabledFiles.erase(file) == 0u)
        return;
    s.settingsDirty = true;
    if (!enabled)
        for (auto& entry : s.windows)
            if (entry.file == file && entry.open)
                CloseWindow(ctx, entry, false);
}

std::vector<std::string> EditorToolPaths()
{
    std::vector<std::string> paths;
    for (const auto& entry : Get().windows) paths.push_back(entry.path);
    for (const auto& entry : Get().commands) paths.push_back(entry.path);
    return paths;
}

std::set<std::string> EditorToolFiles()
{
    std::set<std::string> files;
    for (const auto& entry : Get().windows) files.insert(entry.file);
    for (const auto& entry : Get().commands) files.insert(entry.file);
    for (const auto& entry : Get().inspectors) files.insert(entry.file);
    return files;
}

bool IsEditorToolOpen(const std::string& path)
{
    return std::any_of(Get().windows.begin(), Get().windows.end(),
                       [&](const auto& entry) { return entry.path == path && entry.open; });
}

} // namespace engine::renderer::addons::editor

#else

namespace engine::renderer::addons::editor {
void RegisterEditorTools(EditorToolActions) {}
void LoadEditorTools(EditorFrameContext&, const Nyx::Editor::Registration*) {}
void UnloadEditorTools(EditorFrameContext*) {}
bool RunEditorTool(EditorFrameContext&, const std::string&) { return false; }
void SetEditorToolEnabled(EditorFrameContext&, const std::string&, bool) {}
std::vector<std::string> EditorToolPaths() { return {}; }
std::set<std::string> EditorToolFiles() { return {}; }
bool IsEditorToolOpen(const std::string&) { return false; }
} // namespace engine::renderer::addons::editor

#endif
