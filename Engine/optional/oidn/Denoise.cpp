#include "addons/editor/EditorLocalization.hpp"
#include "../offline_common/Editor.hpp"
#include "addons/editor/EditorExtension.hpp"
#include <OpenImageDenoise/oidn.h>
#include <future>
#include <stdexcept>

namespace engine::renderer::addons::editor {
namespace {
struct Session {
    OIDNDevice device = oidnNewDevice(OIDN_DEVICE_TYPE_CPU);
    OIDNFilter filter{};
    ~Session() {
        if (filter) oidnReleaseFilter(filter);
        if (device) oidnReleaseDevice(device);
    }
    void check() const {
        const char* error = nullptr;
        if (oidnGetDeviceError(device, &error) != OIDN_ERROR_NONE)
            throw std::runtime_error(error ? error : Translate("offline.oidn_error"));
    }
};
std::shared_ptr<const offline::Image> process(std::shared_ptr<const offline::Image> input) {
    if (!input || !input->valid()) throw std::invalid_argument(Translate("offline.oidn_input"));
    auto output = std::make_shared<offline::Image>(*input);
    Session s;
    if (!s.device) throw std::runtime_error(Translate("offline.oidn_device"));
    oidnSetDeviceInt(s.device, "numThreads", 1);
    oidnCommitDevice(s.device);
    s.check();
    s.filter = oidnNewFilter(s.device, "RT");
    s.check();
    if (!s.filter) throw std::runtime_error(Translate("offline.oidn_filter"));
    // OIDN supports in-place filtering. Only the private copy is changed.
    for (auto role : {"color", "output"})
        oidnSetSharedFilterImage(s.filter, role, output->rgb.data(), OIDN_FORMAT_FLOAT3,
                                 output->width, output->height, 0, 0, 0);
    oidnSetFilterBool(s.filter, "hdr", true);
    oidnCommitFilter(s.filter);
    s.check();
    oidnExecuteFilter(s.filter);
    s.check();
    if (!output->valid()) throw std::runtime_error(Translate("offline.oidn_out"));
    return output;
}
class Denoise final : public IEditorExtension {
    bool open{};
    std::future<std::shared_ptr<const offline::Image>> job;
    std::shared_ptr<const offline::Image> output;
    std::string message;
public:
    const char* Name() const override { return "oidn"; }
    void AppendWindowEntries(std::vector<EditorWindowEntry>& entries) override {
        static const bool available=[] {
            try {
                auto test=std::make_shared<offline::Image>();
                test->width=test->height=32;
                test->rgb.resize(32*32*3,0.5f);
                return process(test)->valid();
            } catch (...) { return false; }
        }();
        if (!available) return;
        entries.push_back({"window.oidn", "Open Image Denoise", nullptr, &open, EditorWindowMenu::Rendering, true});
    }
    void DrawWindows(EditorFrameContext&) override {
        using namespace std::chrono_literals;
        if (job.valid() && job.wait_for(0s) == std::future_status::ready) {
            try { output = job.get(); message = Translate("offline.oidn_done"); }
            catch (const std::exception& e) { message = e.what(); }
        }
        if (!open) return;
        engine::offline::sizeToolWindow();
        if (ImGui::Begin("Open Image Denoise", &open)) {
            if (job.valid()) ImGui::TextDisabled(Translate("offline.denoising"));
            else {
                if (!offline::latest) ImGui::TextWrapped(Translate("offline.need"));
                else if (ImGui::Button(Translate("offline.denoise"))) {
                    try {
                        output.reset();
                        message.clear();
                        job = std::async(std::launch::async, process, offline::latest);
                    } catch (const std::exception& e) { message = e.what(); }
                }
                offline::saveButton(output, message);
            }
            ImGui::TextWrapped("%s", message.c_str());
        }
        ImGui::End();
    }
};
}
void RegisterDenoise() { RegisterEditorExtension(std::make_unique<Denoise>()); }
}
