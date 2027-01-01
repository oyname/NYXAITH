// Fixed-time GI regression scene. One neutral wall and floor, a movable
// occluder, a directional shadow and a local light.
#include "nyx.h"
#include <algorithm>

static LPENTITY Panel(const char *name, float halfWidth, float height, float roughness)
{
    auto entity = Nyx::CreateMesh(name);
    auto surface = Nyx::CreateSurface(entity);
    int a = Nyx::AddVertex(surface, -halfWidth,height,0, 0,0, 0,0,1);
    int b = Nyx::AddVertex(surface,  halfWidth,height,0, 1,0, 0,0,1);
    int c = Nyx::AddVertex(surface, -halfWidth,0,0, 0,1, 0,0,1);
    int d = Nyx::AddVertex(surface,  halfWidth,0,0, 1,1, 0,0,1);
    Nyx::AddTriangle(surface,a,c,b);
    Nyx::AddTriangle(surface,b,c,d);
    Nyx::SetPBR(entity, Nyx::PBR{.color=Nyx::Color(.65f,.65f,.65f,1), .roughness=roughness});
    return entity;
}

int main()
{
    if (!Nyx::Graphics(Nyx::Renderer::WebGPU,480,300,"GI room")) return 1;
    auto camera = Nyx::CreateCamera("Camera",{0,1.8f,4},60,true);
    Nyx::SetRotationEulerDeg(camera,-10,0,0);
    Nyx::CreateDirectionalLight();
    Nyx::CreatePointLight("Warm",{-1,2,1},{1,.75f,.5f},5,8);
    Nyx::SetPosition(Panel("Wall",8,6,.8f),0,0,-3);
    auto floor = Panel("Floor",8,10,.25f);
    Nyx::SetRotationEulerDeg(floor,-90,0,0);
    Nyx::SetPosition(floor,0,0,7);
    auto object = Panel("Occluder",.45f,1.4f,.4f);
    Nyx::SetRotationEulerDeg(object,0,20,0);
    float elapsed = 0;
    return Nyx::Run([=](float dt) mutable {
        elapsed += dt;
        float frame = elapsed * 60;
        Nyx::SetPosition(camera, .025f * std::clamp(frame-14,0.f,8.f),1.8f,4);
        Nyx::SetPosition(object, .08f * std::clamp(frame-29,0.f,8.f),0,0);
    });
}
