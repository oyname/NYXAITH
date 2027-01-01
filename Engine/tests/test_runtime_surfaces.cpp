// Opt-in integration test of the nyx.h surface API against the real runtime.
// Start from the repository directory; the DX11 window stays hidden.
#include "nyx.h"
#include <cmath>
#include <cstdio>

namespace {
bool Near(float a, float b)
{
    return std::fabs(a - b) <= 1.0e-4f;
}
}

int main()
{
    const auto sourceRoot = std::filesystem::path(__FILE__).parent_path().parent_path();
    Nyx::SetAssetRoot(sourceRoot / "../Examples/projects/DemoProject/Assets");
    Nyx::GraphicsConfig config{};
    config.backend = Nyx::Renderer::DX11;
    config.visible = false;
    config.audioDevice = false;
    config.enableForwardPlus = false;
    config.enableGtao = false;
    config.width = 64;
    config.height = 64;
    if (!Nyx::Graphics(config))
        return 2;

    int failures = 0;
    const auto check = [&](bool ok, const char* message) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", message);
        if (!ok) ++failures;
    };

    // Invalid inputs.
    check(!Nyx::CreateSurface(NULL_LPENTITY).IsValid(), "no surface for null entity");
    const LPENTITY plain = Nyx::CreateEntity("NoMesh");
    check(!Nyx::CreateSurface(plain).IsValid(), "no surface for entity without mesh");
    check(Nyx::AddVertex(NULL_SURFACE, 0.f, 0.f, 0.f) == -1, "AddVertex on null surface fails");
    check(!Nyx::AddTriangle(NULL_SURFACE, 0, 1, 2), "AddTriangle on null surface fails");
    check(Nyx::CountVertices(NULL_SURFACE) == 0 && Nyx::CountTriangles(NULL_SURFACE) == 0,
          "null surface has no vertices or triangles");

    // Two surfaces on one mesh get separate ids and separate submeshes.
    const LPENTITY entity = Nyx::CreateMesh("SurfaceMesh");
    const LPSURFACE surface = Nyx::CreateSurface(entity);
    const LPSURFACE second = Nyx::CreateSurface(entity);
    check(surface.IsValid() && second.IsValid() && surface != second, "two surfaces with distinct ids");

    check(Nyx::AddVertex(surface, -1.f, -1.f, 0.f) == 0, "first vertex index 0");
    check(Nyx::AddVertex(surface, 1.f, -1.f, 0.f, 1.f, 0.f) == 1, "second vertex index 1");
    check(Nyx::AddVertex(surface, 0.f, 1.f, 0.f, 0.5f, 1.f, 0.f, 0.f, 1.f) == 2, "vertex with normal index 2");
    check(Nyx::CountVertices(surface) == 3, "three vertices");
    check(Nyx::CountVertices(second) == 0, "second surface still empty");
    check(Nyx::HasComponent<engine::BoundsComponent>(entity), "touching a surface adds BoundsComponent");

    check(Nyx::AddTriangle(surface, 0, 1, 2), "valid triangle accepted");
    check(!Nyx::AddTriangle(surface, 0, 1, 3), "out-of-range index rejected");
    check(!Nyx::AddTriangle(surface, -1, 1, 2), "negative index rejected");
    check(Nyx::CountTriangles(surface) == 1, "one triangle");

    check(Nyx::VertexNormal(surface, 0, 0.f, 0.f, 1.f), "VertexNormal on valid index");
    check(!Nyx::VertexNormal(surface, 3, 0.f, 0.f, 1.f), "VertexNormal out of range rejected");
    check(Nyx::VertexTexCoords(surface, 0, 0.f, 0.f), "VertexTexCoords on valid index");
    check(!Nyx::VertexTexCoords(surface, -1, 0.f, 0.f), "VertexTexCoords negative index rejected");

    int frame = 0;
    const int runResult = Nyx::Run([&](float) {
        ++frame;
        if (frame == 2)
        {
            engine::math::Vec3 center{};
            engine::math::Vec3 extents{};
            float sphere = 0.f;
            const bool hasBounds = Nyx::GetWorldBounds(entity, center, extents, sphere);
            check(hasBounds && Near(center.x, 0.f) && Near(center.y, 0.f) &&
                  Near(extents.x, 1.f) && Near(extents.y, 1.f) && Near(extents.z, 0.f),
                  "world bounds follow surface vertices after a frame");

            // Changes after the first upload still go through.
            check(Nyx::AddVertex(surface, 2.f, 2.f, 0.f) == 3, "vertex added after rendering");
            check(Nyx::AddTriangle(surface, 1, 3, 2), "triangle added after rendering");
        }
        else if (frame == 3)
        {
            check(Nyx::CountTriangles(surface) == 2, "two triangles after rendering");
            Nyx::DestroyEntity(entity);
            check(Nyx::CountVertices(surface) == 0 && Nyx::AddVertex(surface, 0.f, 0.f, 0.f) == -1,
                  "destroying the entity removes its surfaces");
            check(Nyx::CountVertices(second) == 0 && !Nyx::AddTriangle(second, 0, 1, 2),
                  "second surface removed as well");
            Nyx::Quit();
        }
    });
    Nyx::Shutdown();
    return failures == 0 && runResult == 0 ? 0 : 1;
}
