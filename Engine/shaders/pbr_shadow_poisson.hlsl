// =============================================================================
// KROM Engine - shaders/pbr_shadow_poisson.hlsl
// Shadow filters of the PBR shaders: tent PCF (modes 1, 2, 5) and modes 3 and 4.
// Mode 3 (ShadowFilter::Poisson): 12-tap Poisson disc, rotated
// per pixel by interleaved gradient noise. Include after
// CompareShadowManualBilinear; that function clamps every tap to the atlas
// rect of the shadow view, so the kernel never reads a neighbouring view.
// Mode 4 (ShadowFilter::PCSS) follows below.
// =============================================================================

#include "shadow_receiver.hlsl"

// Pixel position (SV_Position.xy) of the fragment; main() sets it first.
static float2 gKromShadowPixelPos = float2(0.0f, 0.0f);

// Kernel radius in shadow map texels. Each tap is a bilinear 2x2 compare, so
// the filtered footprint is about one texel wider.
static const float kShadowPoissonRadiusTexels = 2.0f;
static const uint  kShadowPoissonTapCount     = 12u;

static const float2 kShadowPoissonDisk[12] =
{
    float2(-0.326212f, -0.405805f),
    float2(-0.840144f, -0.073580f),
    float2(-0.695914f,  0.457137f),
    float2(-0.203345f,  0.620716f),
    float2( 0.962340f, -0.194983f),
    float2( 0.473434f, -0.480026f),
    float2( 0.519456f,  0.767022f),
    float2( 0.185461f, -0.893124f),
    float2( 0.507431f,  0.064425f),
    float2( 0.896420f,  0.412458f),
    float2(-0.321940f, -0.932615f),
    float2(-0.791559f, -0.597705f)
};

// Jimenez 2014, "Next Generation Post Processing in Call of Duty".
float KromInterleavedGradientNoise(float2 pixelPos)
{
    return frac(52.9829189f * frac(dot(pixelPos, float2(0.06711056f, 0.00583715f))));
}

// -----------------------------------------------------------------------------
// Tent PCF (ShadowFilter::Tent3x3 / Tent5x5 / Tent7x7): the "optimized PCF" of
// The Witness (MJP, github.com/TheRealMJP/Shadows).
// Each tap is a bilinear 2x2 compare placed and weighted so that the taps
// together form a tent filter over 3x3, 5x5 or 7x7 texels with 4, 9 or 16
// taps. Unlike the box kernels this gives straight, smooth edges and no noise.
// quality: 1 = 3x3, 2 = 5x5, 3 = 7x7.
// -----------------------------------------------------------------------------

// Weight (normalized per axis) and texel offset of tap k along one axis; s is
// the sub-texel position of the receiver.
// Filter of the shadow light being shaded (ShadowFilter value) and its light
// size. Each light keeps its own filter; set before KromPreparePcss and
// SampleShadowAtlas.
static uint  gKromShadowFilter    = 0u;
static float gKromShadowLightSize = 0.0f;

// Constant-buffer path (pbr_lit, shadow lights 0..3), kShadowFilterFrameParameterBlock:
// featureParams[5] = light sizes, featureParams[6].y = filters, 4 bits per light.
void KromSelectShadowFilterFromFrame(uint shadowIndex)
{
    const uint index = min(shadowIndex, 3u);
    gKromShadowFilter = (asuint(featureParams[6].y) >> (4u * index)) & 0xFu;
    gKromShadowLightSize = featureParams[5][index];
}

// Structured-buffer path (Forward+): GpuShadowLightData::params = (filter, lightSize, 0, 0).
void KromSelectShadowFilter(float4 shadowParams)
{
    gKromShadowFilter = (uint)(shadowParams.x + 0.5f);
    gKromShadowLightSize = shadowParams.y;
}

void KromShadowTentAxis(uint quality, uint k, float s, out float weight, out float offset)
{
    if (quality <= 1u)
    {
        if (k == 0u) { weight = 3.0f - 2.0f * s; offset = (2.0f - s) / weight - 1.0f; }
        else         { weight = 1.0f + 2.0f * s; offset = s / weight + 1.0f; }
        weight *= (1.0f / 4.0f);
    }
    else if (quality == 2u)
    {
        if (k == 0u)      { weight = 4.0f - 3.0f * s; offset = (3.0f - 2.0f * s) / weight - 2.0f; }
        else if (k == 1u) { weight = 7.0f;            offset = (3.0f + s) / 7.0f; }
        else              { weight = 1.0f + 3.0f * s; offset = s / weight + 2.0f; }
        weight *= (1.0f / 12.0f);
    }
    else
    {
        if (k == 0u)      { weight = 6.0f - 5.0f * s;   offset = (5.0f - 4.0f * s) / weight - 3.0f; }
        else if (k == 1u) { weight = 28.0f - 11.0f * s; offset = (16.0f - 4.0f * s) / weight - 1.0f; }
        else if (k == 2u) { weight = 17.0f + 11.0f * s; offset = (5.0f + 7.0f * s) / weight + 1.0f; }
        else              { weight = 1.0f + 5.0f * s;   offset = s / weight + 3.0f; }
        weight *= (1.0f / 52.0f);
    }
}

// Call it with a literal quality: the loops unroll and the weights of the taps become
// constants. As loops over a quality known only at run time they cost more than the
// texture reads. Works in shadow map texels (1 unit = 1 texel).
float KromShadowTentTaps(float2 atlasUv, float depth, float2 dDepth_dUV, float baseBias, float4 atlasRect, uint quality)
{
    const float texel = max(shadowTexelSize, 1e-8f);
    const float2 texelPos = atlasUv / texel;
    const float2 baseTexel = floor(texelPos + 0.5f);
    const float2 st = texelPos + 0.5f - baseTexel;
    // Every tap stays in the tile of its view, as in CompareShadowManualBilinear.
    const float2 tileMin = atlasRect.xy / texel + 0.5f;
    const float2 tileMax = (atlasRect.xy + atlasRect.zw) / texel - 0.5f;
    const float2 depthPerTexel = dDepth_dUV * texel;
    const float receiverDepth = depth - baseBias;

    float visibility = 0.0f;
    [unroll]
    for (uint y = 0u; y <= quality; ++y)
    {
        float wy;
        float oy;
        KromShadowTentAxis(quality, y, st.y, wy, oy);
        [unroll]
        for (uint x = 0u; x <= quality; ++x)
        {
            float wx;
            float ox;
            KromShadowTentAxis(quality, x, st.x, wx, ox);
            const float2 tap = baseTexel - 0.5f + float2(ox, oy);
            // KromShadowPlaneTerm in texels.
            const float2 offset = tap - texelPos;
            const float limit = gKromShadowPlaneLimit * max(length(offset), 1.0f);
            const float depthRef = receiverDepth + clamp(dot(depthPerTexel, offset), -limit, limit);
            // Bilinear 2x2 compare with one read. Gather returns the texels as
            // x = (0, 1), y = (1, 1), z = (1, 0), w = (0, 0).
            const float2 p = clamp(tap, tileMin, tileMax) - 0.5f;
            const float2 corner = floor(p);
            const float2 f = p - corner;
            const float4 lit = step(depthRef, shadowMap.GatherRed(sPoint, (corner + 1.0f) * texel));
            visibility += wx * wy * lerp(lerp(lit.w, lit.z, f.x), lerp(lit.x, lit.y, f.x), f.y);
        }
    }
    return visibility;
}

// Sunlight that only grazes a surface stretches every shadow map texel along the
// light by 1 / sin(angle), and a slanted edge of the shadow showed each row of texels
// as a stair. The wider the tent, the smaller one row is against the ramp of the edge.
// 0 = the filter of the light, 1 = the full width; set per light (directional only).
static float gKromShadowGrazing = 0.0f;
static const float kShadowGrazingStart = 0.42f;   // sin of the angle between light and surface
static const float kShadowGrazingFull  = 0.17f;
static const float kShadowGrazingRadius = 5.5f;   // texels
// The receiver plane of such a surface is steeper than gKromShadowPlaneLimit allows, and
// the outer taps then shadowed the lit surface itself: slack per texel of distance, in
// plane limits. A higher limit instead made the triangles of curved surfaces visible.
// It follows the slope of the surface (Dou et al. 2014, "Adaptive Depth Bias for Shadow
// Maps"); the upper end keeps an occluder close behind a crest from being skipped.
static const float kShadowGrazingSlack    = 1.2f;
static const float kShadowGrazingSlackMax = 2.5f;

float KromShadowGrazing(float3 normalWS, float3 toLight)
{
    return 1.0f - smoothstep(kShadowGrazingFull, kShadowGrazingStart, abs(dot(normalWS, toLight)));
}

// A tent mixes light into points that are in shadow themselves, half of its width deep
// (the inner penumbra). Where a slope turns away from the sun, its own far side is the
// occluder and the light grazes the slope, so that half became a bright band of some
// metres next to the terminator. There the penumbra lies only outside the shadow, as with
// Smoothies (Chan, Durand 2003) and penumbra maps (Wyman, Hansen 2003).
// Both sides of such a crest fall away from the light at about the same slope, so within
// the filter radius its far side is at most 2 * slope * radius nearer to the light than the
// receiver. Occluders further away keep the whole penumbra.
static const float kShadowCrestNear   = 2.5f;    // blocker distance / (slope * radius)
static const float kShadowCrestFar    = 3.5f;
// Highest slope that counts, in plane limits. The slope comes from single triangles and
// jumps between them where the light grazes them; the edge of a far shadow became hard there.
static const float kShadowCrestSlopeMax = 3.0f;
static const float kShadowCrestCentre = 0.65f;   // above 0.5: the outline of a crest is curved

// Share of the filter, in tent weight, that such occluders must cover. Not their mean
// distance: a far slope that shadows the crest as well hid it. A few texels do not count.
static const float kShadowCrestShareMin  = 0.05f;
static const float kShadowCrestShareFull = 0.20f;

// 1 for texels whose occluder is near enough to be the far side of a crest.
float4 KromShadowCrestTap(float4 stored, float receiverDepth, float reach)
{
    return 1.0f - smoothstep(kShadowCrestNear, kShadowCrestFar, (receiverDepth - stored) / max(reach, 1e-12f));
}

float KromShadowCrestPenumbra(float visibility, float crestShare)
{
    const float crest = smoothstep(kShadowCrestShareMin, kShadowCrestShareFull, crestShare)
                      * smoothstep(0.0f, 0.15f, gKromShadowGrazing);
    return lerp(visibility, saturate((visibility - kShadowCrestCentre) / (1.0f - kShadowCrestCentre)), crest);
}

// Which of the four texels around a corner are lit (order of Gather).
float4 KromShadowWideTap(float2 corner, float2 texelPos, float2 depthPerTexel, float receiverDepth, float4 tile,
                         float texel, out float4 stored)
{
    const float2 offset = corner - texelPos;
    const float limit = gKromShadowPlaneLimit * max(length(offset), 1.0f);
    const float slope = length(depthPerTexel) / max(gKromShadowPlaneLimit, 1e-12f);
    const float slack = clamp(slope - 1.0f, kShadowGrazingSlack, kShadowGrazingSlackMax);
    const float depthRef = receiverDepth + clamp(dot(depthPerTexel, offset), -limit, limit)
                         - limit * slack * gKromShadowGrazing;
    stored = shadowMap.GatherRed(sPoint, clamp(corner, tile.xy, tile.zw) * texel);
    return step(depthRef, stored);
}

// A tent of any radius (texels) up to kShadowGrazingRadius, every texel weighted on its
// own: it changes evenly with the position and the radius, without noise.
float KromShadowTentWide(float2 atlasUv, float depth, float2 dDepth_dUV, float baseBias, float4 atlasRect, float radius)
{
    const float texel = max(shadowTexelSize, 1e-8f);
    const float2 texelPos = atlasUv / texel;
    const float4 tile = float4(atlasRect.xy / texel + 1.0f, (atlasRect.xy + atlasRect.zw) / texel - 1.0f);
    const float2 depthPerTexel = dDepth_dUV * texel;
    const float receiverDepth = depth - baseBias;

    // Most of the image is no edge: 4 x 4 reads over the whole kernel first.
    const float2 nearest = floor(texelPos + 0.5f);
    float some = 0.0f;
    float4 stored;
    [loop] for (uint i = 0u; i < 16u; ++i)
        some += dot(KromShadowWideTap(nearest + 3.0f * float2(i & 3u, i >> 2u) - 4.0f,
                                      texelPos, depthPerTexel, receiverDepth, tile, texel, stored), 1.0f);
    [branch] if (some < 0.5f || some > 63.5f)
        return some > 32.0f ? 1.0f : 0.0f;

    const int reach = (int)ceil(radius * 0.5f);
    const float2 centre = floor(texelPos * 0.5f) * 2.0f + 1.0f;   // corner between four texels
    const float crestReach = min(length(depthPerTexel), kShadowCrestSlopeMax * gKromShadowPlaneLimit) * radius;
    float lit = 0.0f, all = 0.0f, crest = 0.0f;
    [loop] for (int y = -reach; y <= reach; ++y)
    [loop] for (int x = -reach; x <= reach; ++x)
    {
        const float2 corner = centre + 2.0f * float2(x, y);
        const float2 wx = max(radius - abs(corner.x - texelPos.x + float2(-0.5f, 0.5f)), 0.0f);
        const float2 wy = max(radius - abs(corner.y - texelPos.y + float2(-0.5f, 0.5f)), 0.0f);
        const float4 w = float4(wx.x * wy.y, wx.y * wy.y, wx.y * wy.x, wx.x * wy.x);   // order of Gather
        const float total = w.x + w.y + w.z + w.w;
        [branch] if (total > 0.0f)
        {
            const float4 tap = KromShadowWideTap(corner, texelPos, depthPerTexel, receiverDepth, tile, texel, stored);
            lit += dot(w, tap);
            crest += dot(w * (1.0f - tap), KromShadowCrestTap(stored, depth, crestReach));
            all += total;
        }
    }
    return KromShadowCrestPenumbra(lit / max(all, 1e-6f), crest / max(all, 1e-6f));
}

float SampleShadowTent(float2 atlasUv, float depth, float2 dDepth_dUV, float baseBias, float4 atlasRect, uint quality)
{
    [branch]
    if (gKromShadowGrazing > 0.0f)
        return KromShadowTentWide(atlasUv, depth, dDepth_dUV, baseBias, atlasRect,
                                  lerp((float)quality + 1.0f, kShadowGrazingRadius, gKromShadowGrazing));
    [branch]
    if (quality == 2u)
        return KromShadowTentTaps(atlasUv, depth, dDepth_dUV, baseBias, atlasRect, 2u);
    [branch]
    if (quality <= 1u)
        return KromShadowTentTaps(atlasUv, depth, dDepth_dUV, baseBias, atlasRect, 1u);
    return KromShadowTentTaps(atlasUv, depth, dDepth_dUV, baseBias, atlasRect, 3u);
}

// Debug view DBG_VIEW_SHADOW_CASCADE: tints the first directional shadow by its
// cascade (0 red, 1 green, 2 blue, 3 yellow) and draws the shadow-map texels as
// a checkerboard, so the size of one shadow texel on screen can be compared with
// the steps of a shadow edge. Darker means shadowed. Grey: no directional shadow.
float3 KromShadowCascadeDebugColor(uint cascade, float4 positionLightCS, float4 atlasRect, float visibility)
{
    if (cascade == 0xFFFFFFFFu || positionLightCS.w <= 1e-6f)
        return float3(0.25f, 0.25f, 0.25f);
    static const float3 kCascadeColors[6] = {
        float3(1.0f, 0.35f, 0.35f), float3(0.35f, 1.0f, 0.35f), float3(0.4f, 0.55f, 1.0f),
        float3(1.0f, 0.9f, 0.3f),   float3(1.0f, 0.4f, 1.0f),   float3(0.3f, 1.0f, 1.0f) };
    const float2 ndc = positionLightCS.xy / positionLightCS.w;
    const float2 localUv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
    const float2 atlasUv = atlasRect.xy + saturate(localUv) * atlasRect.zw;
    const uint2 texel = (uint2)floor(atlasUv / max(shadowTexelSize, 1e-8f));
    const float checker = ((texel.x + texel.y) & 1u) != 0u ? 1.0f : 0.72f;
    return kCascadeColors[min(cascade, 5u)] * checker * (0.25f + 0.75f * saturate(visibility));
}

float SampleShadowPoisson(float2 atlasUv, float depth, float2 dDepth_dUV, float baseBias, float4 atlasRect)
{
    const float angle = KromInterleavedGradientNoise(gKromShadowPixelPos) * 6.28318530718f;
    float sinA;
    float cosA;
    sincos(angle, sinA, cosA);
    const float radius = kShadowPoissonRadiusTexels * shadowTexelSize;

    float visibility = 0.0f;
    [loop]
    for (uint tap = 0u; tap < kShadowPoissonTapCount; ++tap)
    {
        const float2 disk = kShadowPoissonDisk[tap];
        const float2 offset = float2(disk.x * cosA - disk.y * sinA,
                                     disk.x * sinA + disk.y * cosA) * radius;
        const float depthRef = depth + KromShadowPlaneTerm(dDepth_dUV, offset, shadowTexelSize) - baseBias;
        visibility += CompareShadowManualBilinear(atlasUv + offset, depthRef, atlasRect);
    }
    return visibility * (1.0f / 12.0f);
}

// -----------------------------------------------------------------------------
// Shadow filter mode 4 (ShadowFilter::PCSS): percentage-closer soft shadows.
// A blocker search estimates how far the occluder is from the receiver; the
// Poisson filter radius grows with that distance, so shadows are sharp at the
// contact and soft further away.
//
// The light size (ShadowSettings::lightSize) is the one of the light being
// shaded, set with its filter by KromSelectShadowFilter* below.
// The depth-to-distance relation of the shadow view is derived from its
// view-projection (KromPcssGeometryFor), so no near/far planes are needed.
// -----------------------------------------------------------------------------
#define shadowLightSize gKromShadowLightSize

static const float kPcssSearchRadiusTexels = 6.0f;   // blocker search
static const float kPcssMinRadiusTexels    = 1.0f;   // filter radius at the contact
static const float kPcssMaxRadiusTexels    = 12.0f;  // widest penumbra

// Receiver and light direction of the shadow view sampled next, set by
// KromPreparePcss. Both are values the caller holds anyway; the geometry derived
// from them (KromPcssGeometry) is computed inside SampleShadowPcss, so it holds
// no registers across the filter choice of SampleShadowAtlas.
static float3 gPcssReceiverWS = float3(0.0f, 0.0f, 0.0f);
static float3 gPcssToLight    = float3(0.0f, 1.0f, 0.0f);

struct KromPcssGeometry
{
    bool  ortho;         // orthographic view (directional light)
    float depthA;        // perspective: depth = A + B / w
    float depthB;
    float receiverW;     // perspective: receiver distance along the view axis
    float depthPerWorld; // orthographic: depth change per world unit towards the light
    float uvPerWorld;    // atlas UV per world unit at the receiver
};

// Call before SampleShadowAtlas with the receiver position and the direction to
// the light (the view-projection and atlas rect reach SampleShadowPcss directly).
void KromPreparePcss(float4x4 shadowVP, float4 atlasRect, float3 receiverWS, float3 toLightDir)
{
    gPcssReceiverWS = receiverWS;
    gPcssToLight = toLightDir;
}

KromPcssGeometry KromPcssGeometryFor(float4x4 shadowVP, float4 atlasRect)
{
    KromPcssGeometry g;
    g.ortho = true;
    g.depthA = 0.0f;
    g.depthB = 0.0f;
    g.receiverW = 1.0f;
    g.depthPerWorld = 1.0f;
    g.uvPerWorld = 0.0f;

    const float delta = 0.1f;
    const float3 toLightDir = gPcssToLight;
    const float3 receiverWS = gPcssReceiverWS;
    const float3 up = abs(toLightDir.y) < 0.9f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    const float3 side = normalize(cross(toLightDir, up));
    const float4 c0 = mul(shadowVP, float4(receiverWS, 1.0f));
    const float4 c1 = mul(shadowVP, float4(receiverWS + toLightDir * delta, 1.0f));
    const float4 c2 = mul(shadowVP, float4(receiverWS + side * delta, 1.0f));
    if (c0.w <= 1e-6f || c1.w <= 1e-6f || c2.w <= 1e-6f)
        return g;   // behind the view: SampleShadowAtlas returns lit anyway

    const float z0 = c0.z / c0.w;
    const float z1 = c1.z / c1.w;
    const float invW0 = 1.0f / c0.w;
    const float invW1 = 1.0f / c1.w;
    g.receiverW = c0.w;
    g.depthPerWorld = abs(z0 - z1) / delta;
    g.ortho = abs(invW0 - invW1) <= 1e-5f * abs(invW0);
    if (!g.ortho)
    {
        g.depthB = (z0 - z1) / (invW0 - invW1);
        g.depthA = z0 - g.depthB * invW0;
    }
    const float2 uvStep = (c2.xy / c2.w - c0.xy / c0.w) * 0.5f * atlasRect.zw;
    g.uvPerWorld = length(uvStep) / delta;
    return g;
}

float SampleShadowPcss(float2 atlasUv, float depth, float2 dDepth_dUV, float baseBias, float4 atlasRect,
                       float4x4 shadowVP)
{
    // First, so the view matrix is not held through the blocker search.
    const KromPcssGeometry pcss = KromPcssGeometryFor(shadowVP, atlasRect);
    const float texel = max(shadowTexelSize, 1e-8f);
    const float angle = KromInterleavedGradientNoise(gKromShadowPixelPos) * 6.28318530718f;
    float sinA;
    float cosA;
    sincos(angle, sinA, cosA);
    const float2 minUv = atlasRect.xy + (0.5f * texel).xx;
    const float2 maxUv = atlasRect.xy + atlasRect.zw - (0.5f * texel).xx;

    // 1. Blocker search: mean depth of the occluders around the receiver.
    const float searchRadius = kPcssSearchRadiusTexels * texel;
    float blockerSum = 0.0f;
    float blockerCount = 0.0f;
    [loop]
    for (uint tap = 0u; tap < kShadowPoissonTapCount; ++tap)
    {
        const float2 disk = kShadowPoissonDisk[tap];
        const float2 offset = float2(disk.x * cosA - disk.y * sinA,
                                     disk.x * sinA + disk.y * cosA) * searchRadius;
        const float occluderDepth = shadowMap.SampleLevel(sPoint, clamp(atlasUv + offset, minUv, maxUv), 0).r;
        const float depthRef = depth + KromShadowPlaneTerm(dDepth_dUV, offset, shadowTexelSize) - baseBias;
        if (occluderDepth < depthRef)
        {
            blockerSum += occluderDepth;
            blockerCount += 1.0f;
        }
    }
    if (blockerCount < 0.5f)
        return 1.0f;

    // 2. Penumbra width in world units, then in shadow map texels.
    const float blockerDepth = blockerSum / blockerCount;
    float penumbraWorld = 0.0f;
    if (pcss.ortho)
    {
        // Directional light: lightSize is the tangent of the light's angular size.
        penumbraWorld = max(depth - blockerDepth, 0.0f) / max(pcss.depthPerWorld, 1e-8f) * shadowLightSize;
    }
    else
    {
        // Spot / point light: lightSize is the size of the source in world units.
        const float denom = blockerDepth - pcss.depthA;
        float blockerW = pcss.depthB / (abs(denom) > 1e-7f ? denom : -1e-7f);
        blockerW = clamp(blockerW, 1e-3f, pcss.receiverW);
        penumbraWorld = (pcss.receiverW - blockerW) * shadowLightSize / blockerW;
    }
    const float radiusTexels = clamp(penumbraWorld * pcss.uvPerWorld / texel,
                                     kPcssMinRadiusTexels, kPcssMaxRadiusTexels);

    // 3. Filter with that radius.
    const float radius = radiusTexels * texel;
    float visibility = 0.0f;
    [loop]
    for (uint filterTap = 0u; filterTap < kShadowPoissonTapCount; ++filterTap)
    {
        const float2 disk = kShadowPoissonDisk[filterTap];
        const float2 offset = float2(disk.x * cosA - disk.y * sinA,
                                     disk.x * sinA + disk.y * cosA) * radius;
        const float depthRef = depth + KromShadowPlaneTerm(dDepth_dUV, offset, shadowTexelSize) - baseBias;
        visibility += CompareShadowManualBilinear(atlasUv + offset, depthRef, atlasRect);
    }
    return visibility * (1.0f / 12.0f);
}
