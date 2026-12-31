// Optional, user-installed FSR 1.x SDK. EASU operates on display-referred RGB.
#define A_GPU 1
#define A_HLSL 1
#define FSR_EASU_F 1
#include "ffx_a.h"
#include "ffx_fsr1.h"

StructuredBuffer<float3> source : register(t0);
RWStructuredBuffer<float3> result : register(u0);
cbuffer Dimensions : register(b0) { uint2 sizeIn; uint2 sizeOut; };

float channel(int2 p, uint c) {
    p = clamp(p, int2(0,0), int2(sizeIn)-1);
    return source[p.y*sizeIn.x+p.x][c];
}
float4 gatherAt(float2 uv, uint c) {
    int2 p = int2(floor(uv*sizeIn-0.5));
    return float4(channel(p+int2(0,1),c),channel(p+int2(1,1),c),
                  channel(p+int2(1,0),c),channel(p,c));
}
AF4 FsrEasuRF(AF2 uv) { return gatherAt(uv, 0); }
AF4 FsrEasuGF(AF2 uv) { return gatherAt(uv, 1); }
AF4 FsrEasuBF(AF2 uv) { return gatherAt(uv, 2); }

[numthreads(8,8,1)]
void main(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= sizeOut)) return;
    uint4 a,b,c,d;
    FsrEasuCon(a,b,c,d, sizeIn.x,sizeIn.y, sizeIn.x,sizeIn.y, sizeOut.x,sizeOut.y);
    float3 pixel;
    FsrEasuF(pixel, id.xy, a,b,c,d);
    result[id.y*sizeOut.x+id.x] = saturate(pixel);
}
