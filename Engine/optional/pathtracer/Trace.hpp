#pragma once
#include "../offline_common/Image.hpp"
#include "collision/SceneBvh.hpp"
#include <atomic>
#include <random>

namespace engine::offline {
struct Surface { Vec3 albedo{.7f}, emission{}; };
struct Lamp { Vec3 positionOrToLight, color; float range{}; bool parallel{}; };
struct State { std::atomic_uint rows{}; std::atomic_bool stop{}; };
struct Settings {
    unsigned width{320}, height{180}, samples{8}, bounces{3};
    Vec3 sky{.2f, .27f, .38f};
};
inline Vec3 mul(Vec3 a, Vec3 b) { return {a.x*b.x, a.y*b.y, a.z*b.z}; }

inline Image trace(const collision::SceneBvh& scene, const std::vector<Surface>& surfaces,
                   const std::vector<Lamp>& lights, Camera camera, Settings s, State& status) {
    if (!s.width || !s.height || s.width > 4096 || s.height > 4096 || !s.samples ||
        s.samples > 1024 || !s.bounces || s.bounces > 16 || surfaces.size() != scene.Instances().size())
        throw std::invalid_argument("Ungültige Renderparameter");
    constexpr float pi = 3.14159265359f;
    Image image{s.width, s.height, std::vector<float>(size_t(s.width) * s.height * 3)};
    std::mt19937 generator(88393);
    auto random = [&] { return std::generate_canonical<float, 24>(generator); };
    for (unsigned y = 0; y < s.height; ++y) {
        for (unsigned x = 0; x < s.width; ++x) {
            Vec3 sum{};
            for (unsigned sample = 0; sample < s.samples; ++sample) {
                if (status.stop) return {};
                Vec3 origin = camera.origin, throughput{1.f};
                const float u = (float(x) + random()) / float(s.width);
                const float v = (float(y) + random()) / float(s.height);
                Vec3 direction = camera.direction(u,v);
                const float rayScale = 1.f / std::max(Vec3::Dot(direction, camera.forward), .001f);
                for (unsigned bounce = 0; bounce < s.bounces; ++bounce) {
                    collision::SceneRayHit hit;
                    if (!scene.TraceClosest(origin, direction, bounce ? .0001f : camera.nearPlane*rayScale,
                                            bounce ? 1.e8f : camera.farPlane*rayScale, hit)) {
                        sum += mul(throughput, s.sky);
                        break;
                    }
                    const auto& surface = surfaces.at(hit.instance);
                    sum += mul(throughput, surface.emission);
                    throughput = mul(throughput, surface.albedo);
                    Vec3 n = Vec3::Dot(hit.normal, direction) > 0 ? -hit.normal : hit.normal;
                    origin = hit.position + n * .0005f;
                    for (const Lamp& lamp : lights) {
                        auto delta = lamp.parallel ? lamp.positionOrToLight : lamp.positionOrToLight - origin;
                        float length = delta.Length();
                        if (length < .001f || (!lamp.parallel && lamp.range > 0 && length > lamp.range)) continue;
                        const Vec3 l = delta / length;
                        float cosine = Vec3::Dot(n, l);
                        if (cosine <= 0 || scene.TraceAny(origin, l, .0001f, lamp.parallel ? 1.e8f : length - .0005f))
                            continue;
                        float attenuation = lamp.parallel ? 1.f : 1.f / std::max(.01f, length*length);
                        sum += mul(throughput, lamp.color) * (cosine * attenuation / pi);
                    }
                    // Cosine-weighted hemisphere PDF cancels the Lambertian cosine / pi.
                    Vec3 axis = std::abs(n.y) < .9f ? Vec3::Up() : Vec3::Right();
                    Vec3 tangent = Vec3::Cross(axis,n).Normalized();
                    float a = random() * 2 * pi, r2 = random(), r = std::sqrt(r2);
                    direction = (tangent*(r*std::cos(a)) + Vec3::Cross(n,tangent)*(r*std::sin(a))
                                 + n*std::sqrt(1-r2)).Normalized();
                }
            }
            const auto color = sum / float(s.samples);
            auto* p = &image.rgb[(size_t(y)*s.width+x)*3];
            p[0] = color.x;
            p[1] = color.y;
            p[2] = color.z;
        }
        status.rows = y+1;
    }
    return image;
}
}
