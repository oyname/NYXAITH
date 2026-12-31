RaytracingAccelerationStructure scene : register(t0);
StructuredBuffer<float3> vertices : register(t1);
RWStructuredBuffer<float3> image : register(u0);
cbuffer Camera : register(b0) {
    float3 eye; float nearPlane;
    float3 forward; float farPlane;
    float3 right; float unused1;
    float3 up; float unused2;
};
struct SampleHit { float3 normal; float distance; };

[shader("miss")]
void Miss(inout SampleHit hit) { hit.distance = -1; }

[shader("closesthit")]
void Closest(inout SampleHit hit, BuiltInTriangleIntersectionAttributes attributes) {
    uint i = 3 * PrimitiveIndex();
    float3 n = normalize(cross(vertices[i+1]-vertices[i], vertices[i+2]-vertices[i]));
    hit.normal = dot(n, WorldRayDirection()) > 0 ? -n : n;
    hit.distance = RayTCurrent();
}

[shader("raygeneration")]
void Primary() {
    uint2 pixel = DispatchRaysIndex().xy;
    uint2 size = DispatchRaysDimensions().xy;
    float2 uv = (pixel + 0.5) / size;
    RayDesc ray;
    ray.Origin = eye;
    ray.Direction = normalize(forward + (uv.x*2-1)*right + (1-uv.y*2)*up);
    float scale = rcp(max(dot(forward, ray.Direction), 0.001));
    ray.TMin = nearPlane * scale;
    ray.TMax = farPlane * scale;
    SampleHit hit = (SampleHit)0;
    TraceRay(scene, RAY_FLAG_FORCE_OPAQUE, 255, 0, 0, 0, ray, hit);
    float3 value = 0;
    if (hit.distance > 0) {
        float3 n = hit.normal;
        float3 light = normalize(float3(0.35,0.65,0.8));
        ray.Origin = eye + ray.Direction * hit.distance + n * 0.001;
        ray.Direction = light;
        ray.TMin = 0.0001;
        ray.TMax = farPlane;
        hit.distance = 0;
        TraceRay(scene, RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH,
                 255, 0, 0, 0, ray, hit);
        value = (0.5 + n * 0.5) * (0.1 + (hit.distance < 0 ? saturate(dot(n, light)) : 0));
    }
    image[pixel.y*size.x+pixel.x] = value;
}
