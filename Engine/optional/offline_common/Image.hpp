#pragma once
#include "core/Math.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace engine::offline {
using math::Vec3;
struct Image {
    unsigned width{}, height{};
    std::vector<float> rgb;
    bool valid() const {
        return width && height && width <= 8192 && height <= 8192 &&
            rgb.size() == size_t(width) * height * 3 &&
            std::all_of(rgb.begin(), rgb.end(), [](float v) { return std::isfinite(v) && v >= 0; });
    }
};

// Only the editor thread publishes or takes a snapshot. Jobs own their inputs.
inline std::shared_ptr<const Image> latest;
inline unsigned char display(float v) {
    return static_cast<unsigned char>(std::lround(255.f * std::pow(v / (1.f + v), 1.f / 2.2f)));
}
inline std::filesystem::path save(const Image& image, const std::filesystem::path& directory) {
    if (!image.valid()) throw std::runtime_error("Ungültiges Bild");
    // Reserve a new directory atomically. Never overwrite an earlier result.
    std::filesystem::path target;
    for (unsigned n = 1; n <= 10000; ++n) {
        target = directory / ("Render-" + std::to_string(n));
        if (std::filesystem::create_directory(target)) break;
        if (n == 10000) throw std::runtime_error("Kein freier Ausgabeordner");
    }
    std::ofstream ppm(target / "preview.ppm", std::ios::binary);
    std::ofstream pfm(target / "linear.pfm", std::ios::binary);
    ppm << "P6\n" << image.width << ' ' << image.height << "\n255\n";
    pfm << "PF\n" << image.width << ' ' << image.height << "\n-1.0\n";
    for (float v : image.rgb)
        ppm.put(static_cast<char>(display(v)));
    for (unsigned y = image.height; y-- > 0;)
        pfm.write(reinterpret_cast<const char*>(image.rgb.data() + size_t(y) * image.width * 3),
                  std::streamsize(image.width * 3 * sizeof(float)));
    ppm.close();
    pfm.close();
    if (!ppm || !pfm) throw std::runtime_error("Bild konnte nicht vollständig geschrieben werden");
    return target;
}
struct Camera {
    Vec3 origin{}, forward{0,0,-1}, right{1,0,0}, up{0,1,0};
    float nearPlane{0.01f}, farPlane{2000};
    Vec3 direction(float u, float v) const {
        return (forward + right * (2*u-1) + up * (1-2*v)).Normalized();
    }
};
}
