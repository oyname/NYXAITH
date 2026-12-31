#pragma once
#include "addons/editor/EditorLocalization.hpp"
#include "Image.hpp"
#include "addons/editor/EditorFeature.hpp"
#include "platform/NativeFileDialog.hpp"
#include "core/PathUtf8.hpp"
#include <imgui.h>
#include <array>

namespace engine::offline {
using renderer::addons::editor::Translate;
inline void sizeToolWindow() {
    // Keep controls and a 480 pixel preview readable even after restoring
    // a narrow auto-fit size from an older layout.
    const auto work = ImGui::GetMainViewport()->WorkSize;
    ImGui::SetNextWindowSize({std::min(550.f,work.x),std::min(570.f,work.y)},ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints({std::min(420.f,work.x),std::min(230.f,work.y)}, {FLT_MAX,FLT_MAX});
}
inline Camera cameraOf(const renderer::addons::editor::EditorState& state, unsigned w, unsigned h) {
    const auto& src = state.editorCamera;
    auto rot = math::Quat::FromEulerDeg(src.pitchDeg, src.yawDeg, 0.f);
    float t = std::tan(.5f * src.fovDeg * math::DEG_TO_RAD);
    return {src.position, rot.Rotate(Vec3::Forward()), rot.Rotate(Vec3::Right()) * (t*float(w)/float(h)),
            rot.Rotate(Vec3::Up()) * t, src.nearPlane, src.farPlane};
}

inline void saveButton(const std::shared_ptr<const Image>& image, std::string& message) {
    if (!image) return;
    ImGui::Text("%u x %u   RGB linear", image->width, image->height);
    // A small preview works with every ImGui backend without sharing a native texture.
    const float w = std::clamp(ImGui::GetContentRegionAvail().x, 1.f, 480.f);
    const float h = w * float(image->height) / float(image->width);
    auto origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy({w,h});
    if (ImGui::IsItemVisible()) {
        auto* draw = ImGui::GetWindowDrawList();
        constexpr unsigned cols = 96, rows = 54;
        for (unsigned y = 0; y < rows; ++y)
            for (unsigned x = 0; x < cols; ++x) {
                size_t u = (2*x+1)*image->width/(2*cols), v = (2*y+1)*image->height/(2*rows);
                auto* pixel = &image->rgb[3*(v*image->width+u)];
                draw->AddRectFilled({origin.x+w*x/cols,origin.y+h*y/rows},
                                    {origin.x+w*(x+1)/cols,origin.y+h*(y+1)/rows},
                                    IM_COL32(display(pixel[0]),display(pixel[1]),display(pixel[2]),255));
            }
    }
    static std::array<char,2048> directory{};
    if (!platform::dialog::IsAvailable()) ImGui::InputText(Translate("offline.folder"),directory.data(),directory.size());
    if (ImGui::Button(Translate("offline.save"))) {
        try {
            auto path = platform::dialog::IsAvailable() ? platform::dialog::BrowseForFolder("Offline")
                                                        : std::string(directory.data());
            if (!path.empty()) {
                auto dir = PathFromUtf8(path);
                if (!dir.is_absolute() || !std::filesystem::is_directory(dir))
                    throw std::invalid_argument(Translate("offline.directory"));
                message = Translate("offline.saved") + PathToUtf8(save(*image,dir));
            }
        } catch (const std::exception& e) { message = e.what(); }
    }
}
}
