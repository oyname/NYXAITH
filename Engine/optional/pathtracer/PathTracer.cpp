#include "addons/editor/EditorLocalization.hpp"
#include "Trace.hpp"
#include "../offline_common/Editor.hpp"
#include "addons/editor/EditorCommands.hpp"
#include "addons/editor/EditorExtension.hpp"
#include "addons/lighting/LightingComponents.hpp"
#include "addons/mesh_renderer/MeshSceneBvh.hpp"
#include "ecs/Components.hpp"
#include "ecs/World.hpp"
#include "renderer/MaterialSystem.hpp"
#include <future>
#include <utility>

namespace engine::renderer::addons::editor {
namespace {
using namespace engine::offline;
struct Snapshot {
    mesh_renderer::MeshSceneBvh bvh;
    std::vector<Surface> surfaces;
    std::vector<Lamp> lights;
    Camera camera;
};
class PathTracer final : public IEditorExtension {
    bool open{};
    std::future<Image> job;
    State status;
    int resolution{}, samples{8}, bounces{3};
    unsigned rows{};
    std::string message;
    std::shared_ptr<const Image> result;

    void start(EditorFrameContext& ctx) {
        Settings s;
        s.width <<= resolution;
        s.height <<= resolution;
        s.samples = unsigned(samples);
        s.bounces = unsigned(bounces);
        rows = s.height;
        auto data = std::make_unique<Snapshot>();
        data->camera = cameraOf(ctx.state, s.width, s.height);
        data->bvh.Update(ctx.world, ctx.registry, &ctx.materials);
        const auto& instances = data->bvh.Scene().Instances();
        if (instances.empty()) throw std::runtime_error(Translate("offline.mesh"));
        for (const auto& instance : instances) {
            Surface surf;
            if (auto* material = ctx.materials.GetInstance(MaterialHandle(instance.materialId))) {
                for (const auto& p : material->parameterOverrides) {
                    if (p.type != MaterialValueType::Vec4 && p.type != MaterialValueType::Vec3) continue;
                    auto f = p.value.f;
                    if (p.name == "baseColorFactor")
                        surf.albedo = {std::clamp(f[0],0.f,1.f), std::clamp(f[1],0.f,1.f), std::clamp(f[2],0.f,1.f)};
                    if (p.name == "emissiveFactor")
                        surf.emission = {std::max(f[0],0.f), std::max(f[1],0.f), std::max(f[2],0.f)};
                }
            }
            data->surfaces.push_back(surf);
        }
        const auto& world = std::as_const(ctx.world);
        world.ForEachAlive([&](EntityID id) {
            const auto* l = world.Get<LightComponent>(id);
            if (!l || l->intensity <= 0 || IsEditorRuntimeEntity(ctx,id)) return;
            if (auto a = world.Get<ActiveComponent>(id); a && !a->active) return;
            if (auto v = world.Get<VisibilityComponent>(id); v && !v->visible) return;
            auto tr = world.Get<WorldTransformComponent>(id);
            if (!tr || (l->type != LightType::Directional && l->type != LightType::Point)) return;
            const bool parallel = l->type == LightType::Directional;
            data->lights.push_back({parallel ? -tr->rotation.Rotate(math::Vec3::Forward()) : tr->position,
                                    l->color * l->intensity, l->range, parallel});
        });
        message = std::to_string(instances.size()) + Translate("offline.instances") + std::to_string(data->lights.size()) +
                  Translate("offline.lights") + std::to_string(data->bvh.MissingCasters().size());
        status.rows = 0;
        status.stop = false;
        // Transfer owned geometry and numerical values. Never access the live editor on the worker.
        job = std::async(std::launch::async, [this, data = std::move(data), s]() {
            return trace(data->bvh.Scene(), data->surfaces, data->lights, data->camera, s, status);
        });
    }
public:
    ~PathTracer() override { status.stop = true; if (job.valid()) job.wait(); }
    const char* Name() const override { return "pathtracer"; }
    void AppendWindowEntries(std::vector<EditorWindowEntry>& entries) override {
        entries.push_back({"window.pathtracer", "Offline-Pathtracing", nullptr, &open, EditorWindowMenu::Rendering, true});
    }
    void DrawWindows(EditorFrameContext& ctx) override {
        using namespace std::chrono_literals;
        if (job.valid() && job.wait_for(0s) == std::future_status::ready) {
            try {
                auto pixels = job.get();
                if (status.stop) message = Translate("offline.stopped");
                else if (pixels.valid()) result = latest = std::make_shared<Image>(std::move(pixels));
                else message = Translate("offline.invalid");
            } catch (const std::exception& e) { message = e.what(); }
        }
        if (!open) return;
        engine::offline::sizeToolWindow();
        if (ImGui::Begin(TranslateLabel("window.pathtracer", "Offline-Pathtracing").c_str(), &open)) {
            ImGui::TextWrapped(Translate("offline.info"));
            if (job.valid()) {
                ImGui::ProgressBar(float(status.rows.load())/float(rows));
                if (ImGui::Button(Translate("offline.cancel"))) status.stop = true;
            } else {
                ImGui::Combo(Translate("offline.resolution"), &resolution, "320 x 180\0" "640 x 360\0" "1280 x 720\0");
                ImGui::SliderInt(Translate("offline.paths"), &samples, 1, 256, "%d", ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderInt(Translate("offline.bounces"), &bounces, 1, 8, "%d", ImGuiSliderFlags_AlwaysClamp);
                ImGui::BeginDisabled(ctx.state.viewport2D || ctx.playActive);
                if (ImGui::Button(Translate("offline.render"))) {
                    try { start(ctx); } catch (const std::exception& e) { message = e.what(); }
                }
                ImGui::EndDisabled();
                saveButton(result, message);
            }
            ImGui::TextWrapped("%s", message.c_str());
        }
        ImGui::End();
    }
};
}
void RegisterOfflinePathTracer() { RegisterEditorExtension(std::make_unique<PathTracer>()); }
}
