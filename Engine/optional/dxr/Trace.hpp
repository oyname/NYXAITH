#pragma once
#include "../offline_common/DxJob.hpp"
#include "../offline_common/Image.hpp"
namespace engine::offline::gpu {
D3D12_RAYTRACING_TIER tier(ID3D12Device*);
Image render(ID3D12Device*, const std::vector<Vec3>&, Camera, unsigned, unsigned);
}
