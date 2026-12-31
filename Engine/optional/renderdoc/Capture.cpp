#include "addons/editor/EditorLocalization.hpp"
#include "addons/editor/EditorExtension.hpp"
#include <imgui.h>
#include <renderdoc_app.h>
#ifdef _WIN32
#   define WIN32_LEAN_AND_MEAN
#   define NOMINMAX
#   include <windows.h>
#else
#   include <dlfcn.h>
#endif

namespace engine::renderer::addons::editor {
namespace {
class Capture final : public IEditorExtension {
    bool open{};
    bool requested{};
    RENDERDOC_API_1_0_0* api{};
#ifndef _WIN32
    void* module{};
#endif
public:
    Capture() {
        // Only use RenderDoc if the editor was launched with capture enabled.
#ifdef _WIN32
        auto module = GetModuleHandleW(L"renderdoc.dll");
        if (!module) return;
        auto get = reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(module, "RENDERDOC_GetAPI"));
#else
        module = dlopen("librenderdoc.so", RTLD_NOW | RTLD_NOLOAD);
        if (!module) return;
        auto get = reinterpret_cast<pRENDERDOC_GetAPI>(dlsym(module, "RENDERDOC_GetAPI"));
#endif
        void* table = nullptr;
        if (get && get(eRENDERDOC_API_Version_1_0_0, &table) == 1)
            api = static_cast<RENDERDOC_API_1_0_0*>(table);
    }
    ~Capture() override {
#ifndef _WIN32
        if (module) dlclose(module);
#endif
    }
    const char* Name() const override { return "renderdoc"; }
    void AppendWindowEntries(std::vector<EditorWindowEntry>& entries) override {
        if (!api) return;
        entries.push_back({"window.renderdoc", "RenderDoc", nullptr, &open, EditorWindowMenu::Debugging});
    }
    void DrawWindows(EditorFrameContext&) override {
        if (!open) return;
        if (ImGui::Begin("RenderDoc", &open)) {
            if (!api) {
                ImGui::TextWrapped(Translate("offline.connect"));
            } else {
                ImGui::Text(Translate("offline.captures"), api->GetNumCaptures());
                if (ImGui::Button(Translate("offline.capture"))) {
                    api->TriggerCapture();
                    requested = true;
                }
                if (requested) ImGui::TextDisabled(Translate("offline.requested"));
            }
        }
        ImGui::End();
    }
};
}
void RegisterRenderDoc() {
    RegisterEditorExtension(std::make_unique<Capture>());
}
}
