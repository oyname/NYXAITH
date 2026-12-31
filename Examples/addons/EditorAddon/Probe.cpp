#include "addons/editor/EditorExtension.hpp"
#include "addons/editor/EditorLocalization.hpp"
#include <imgui.h>

namespace engine::renderer::addons::editor {
namespace {
class Example final : public IEditorExtension {
    bool open{};
public:
    const char* Name() const override { return "catalog.example"; }
    void AppendWindowEntries(std::vector<EditorWindowEntry>& entries) override {
        entries.push_back({"module.catalog.example.name", "Example tool", nullptr, &open});
    }
    void DrawWindows(EditorFrameContext&) override {
        if (!open) return;
        if (ImGui::Begin(TranslateLabel("module.catalog.example.name","Beispielwerkzeug").c_str(), &open))
            ImGui::TextUnformatted(Translate("module.catalog.example.status"));
        ImGui::End();
    }
};
}
void RegisterCatalogExample() {
    RegisterEditorExtension(std::make_unique<Example>());
}
}
