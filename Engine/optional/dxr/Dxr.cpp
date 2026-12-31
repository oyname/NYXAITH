#include "addons/editor/EditorLocalization.hpp"
#include "Trace.hpp"
#include "../offline_common/Editor.hpp"
#include "addons/dx12/DX12Device.hpp"
#include "addons/editor/EditorExtension.hpp"
#include "addons/mesh_renderer/MeshSceneBvh.hpp"

namespace engine::renderer::addons::editor {
namespace {
using namespace engine::offline;
std::vector<math::Vec3> flatten(const collision::SceneBvh& scene) {
    std::vector<math::Vec3> out;
    for (const auto& inst : scene.Instances()) {
        const auto* m = inst.objectToWorld;
        auto emit = [&](const float* v) {
            auto row = [&](unsigned i) { return m[i]*v[0]+m[i+1]*v[1]+m[i+2]*v[2]+m[i+3]; };
            out.emplace_back(row(0),row(4),row(8));
        };
        std::vector<uint32_t> todo{0};
        while (!todo.empty()) {
            auto index = todo.back();
            todo.pop_back();
            const auto& node = scene.BlasNodes().at(size_t(inst.blasNodeOffset)+index);
            if (!node.count) {
                todo.push_back(node.a);
                todo.push_back(node.a+1);
                continue;
            }
            if (out.size()+3ull*node.count>3000000)
                throw std::runtime_error(Translate("offline.limit"));
            for (unsigned i=0; i<node.count; ++i) {
                const auto& t = scene.BlasTriangles().at(size_t(inst.blasTriangleOffset)+node.a+i);
                emit(t.v0); emit(t.v1); emit(t.v2);
            }
        }
    }
    return out;
}
class Dxr final : public IEditorExtension {
    bool open{};
    gpu::ComPtr<ID3D12Device> device;
    std::string message;
    std::shared_ptr<const Image> result;
public:
    const char* Name() const override { return "dxr"; }
    void AppendWindowEntries(std::vector<EditorWindowEntry>& entries) override {
        if (!gpu::tier(device.Get())) return;
        entries.push_back({"window.dxr", "DXR-Strahltest", nullptr, &open, EditorWindowMenu::Debugging, true});
    }
    void SubmitView(const EditorViewSubmit& view) override {
        if (auto* dx = dynamic_cast<dx12::DX12Device*>(view.device)) device = dx->native;
        else device.Reset();
    }
    void OnDeviceShutdown() noexcept override { device.Reset(); }
    void DrawWindows(EditorFrameContext& ctx) override {
        if (!open) return;
        engine::offline::sizeToolWindow();
        if (ImGui::Begin(TranslateLabel("window.dxr", "DXR-Strahltest").c_str(),&open)) {
            auto support = gpu::tier(device.Get());
            if (!device) ImGui::TextDisabled(Translate("offline.dx12"));
            else if (!support) ImGui::TextDisabled(Translate("offline.dxr_no"));
            else {
                ImGui::Text("DXR-Tier %u.%u",unsigned(support)/10,unsigned(support)%10);
                ImGui::TextWrapped(Translate("offline.dxr_info"));
                ImGui::BeginDisabled(ctx.state.viewport2D || ctx.playActive);
                if (ImGui::Button(Translate("offline.dxr_run"))) {
                    result.reset();
                    try {
                        mesh_renderer::MeshSceneBvh bvh;
                        bvh.Update(ctx.world,ctx.registry,&ctx.materials);
                        auto vertices = flatten(bvh.Scene());
                        result = std::make_shared<Image>(gpu::render(device.Get(),vertices,
                                                        cameraOf(ctx.state,640,360),640,360));
                        message = std::to_string(vertices.size()/3) + Translate("offline.triangles");
                    } catch (const std::exception& e) { message = e.what(); }
                }
                ImGui::EndDisabled();
                saveButton(result,message);
            }
            ImGui::TextWrapped("%s",message.c_str());
        }
        ImGui::End();
    }
};
}
void RegisterDxr() { RegisterEditorExtension(std::make_unique<Dxr>()); }
}
