// Hills, noise and erosion of the terrain editor template.
#include "TestFramework.hpp"

#include "nyx_editor.h"
#undef NYX_EDITOR_WINDOW
#define NYX_EDITOR_WINDOW(Class, path)
#include "../templates/editor/TerrainEditor.cpp"

namespace {

std::vector<float> Hills(int side, float cell, float height, uint32_t seed)
{
    std::vector<float> heights;
    for (int z = 0; z < side; ++z)
        for (int x = 0; x < side; ++x)
            heights.push_back(height * HillNoise(static_cast<float>(x) * cell, static_cast<float>(z) * cell, 30.f, 5, seed, cell));
    return heights;
}

float SteepestSlope(const std::vector<float>& heights, int side, float cell)
{
    float steepest = 0.f;
    for (int z = 0; z < side; ++z)
        for (int x = 0; x + 1 < side; ++x)
        {
            const size_t a = static_cast<size_t>(z * side + x), b = static_cast<size_t>(x * side + z);
            steepest = std::max({steepest, std::fabs(heights[a] - heights[a + 1u]),
                                 std::fabs(heights[b] - heights[b + static_cast<size_t>(side)])});
        }
    return steepest / cell;
}

void TestTerrainNoise(test::TestContext& ctx)
{
    float low = 0.f, high = 0.f, kink = 0.f;
    for (int i = -4000; i < 4000; ++i)
    {
        const float x = static_cast<float>(i) * 0.013f, z = static_cast<float>(i) * 0.0071f;
        const float value = GradientNoise(x, z, 3u);
        low = std::min(low, value);
        high = std::max(high, value);
    }
    CHECK(ctx, low >= -1.01f && low < -0.5f && high <= 1.01f && high > 0.5f);
    // No kink at the grid lines: the slope is the same on both sides, also below zero.
    for (int line = -5; line <= 5; ++line)
    {
        const float x = static_cast<float>(line), z = static_cast<float>(line) * 0.37f + 0.21f, e = 0.01f;
        const float middle = GradientNoise(x, z, 3u);
        kink = std::max(kink, std::fabs((GradientNoise(x + e, z, 3u) - middle) - (middle - GradientNoise(x - e, z, 3u))) / e);
    }
    CHECK(ctx, kink < 0.05f);
    CHECK(ctx, Hills(65, 0.5f, 10.f, 1u) == Hills(65, 0.5f, 10.f, 1u));
    CHECK(ctx, Hills(65, 0.5f, 10.f, 1u) != Hills(65, 0.5f, 10.f, 2u));
}

void TestTerrainErosion(test::TestContext& ctx)
{
    constexpr int side = 129;
    constexpr float cell = 0.5f;
    const auto before = Hills(side, cell, 30.f, 1u);
    auto heights = before;
    Erode(heights, side, cell, 1.f, 35.f, 1u);
    float change = 0.f;
    bool finite = true;
    const auto [low, high] = std::minmax_element(before.begin(), before.end());
    for (size_t i = 0; i < heights.size(); ++i)
    {
        finite = finite && std::isfinite(heights[i]) && heights[i] > *low - 0.05f && heights[i] < *high + 0.5f;
        change = std::max(change, std::fabs(heights[i] - before[i]));
    }
    CHECK(ctx, finite);
    CHECK(ctx, change > 0.2f);
    const float limit = std::tan(35.f * 0.01745329f);
    CHECK(ctx, SteepestSlope(before, side, cell) > limit * 1.2f);
    CHECK(ctx, SteepestSlope(heights, side, cell) < limit * 1.05f);
    auto again = before;
    Erode(again, side, cell, 1.f, 35.f, 1u);
    CHECK(ctx, again == heights);

    // Flat ground stays flat; too small a grid is left alone.
    std::vector<float> flat(static_cast<size_t>(side) * side, 2.f);
    Erode(flat, side, cell, 1.f, 35.f, 1u);
    CHECK(ctx, std::all_of(flat.begin(), flat.end(), [](float h) { return std::fabs(h - 2.f) < 1e-4f; }));
    std::vector<float> tiny{0.f, 9.f, 0.f, 9.f};
    Erode(tiny, 2, 1.f, 1.f, 35.f, 1u);
    CHECK(ctx, tiny[1] == 9.f);
}

} // namespace

void AddTerrainEditorTests(test::TestSuite& suite)
{
    suite.Add("terrain: noise without kinks", TestTerrainNoise);
    suite.Add("terrain: erosion", TestTerrainErosion);
}
