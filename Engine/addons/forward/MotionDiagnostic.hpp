#pragma once
#include "renderer/IDevice.hpp"
#include <cstdlib>

namespace engine::renderer::addons::forward {
// Test-only second resolve attachment. No debug colours pass through exposure,
// bloom or tone mapping. Read it on the render thread before the next view.
struct MotionDiagnostic {
    TextureHandle texture;
    uint64_t frame{};
    uint32_t width{}, height{};
    uint32_t jitter{};
    bool alignNext{};
};
inline MotionDiagnostic& LastMotionDiagnostic() {
    static thread_local MotionDiagnostic last;
    return last;
}
inline bool CaptureMotionDiagnostic() {
    static const bool enabled = std::getenv("KROM_PERF_SEQUENCE") && std::getenv("KROM_PERF_FIXED_60HZ");
    return enabled;
}
}
