# Custom shader guide

When you create a custom material, the engine reads the `PerMaterial` field offsets from the compiled shader. The shader defines the field order and the `.mat` file supplies values by name.

## Constant buffers

| Slot | Name | Contents |
|---|---|---|
| `b0` | `PerFrame` | Reserved for camera, lights and time |
| `b1` | `PerObject` | Reserved for world matrix and entity ID |
| `b2` | `PerMaterial` | Standard fields and all custom parameters |
| `b3` | `PerPass` | Reserved for per-pass data |

Use a single material buffer called `PerMaterial` at `b2`. The engine only populates custom fields in that buffer.

## Material layout

Declare standard and custom fields in any order. Omit unused standard fields. The engine writes matching values by name and leaves unmatched fields such as `_pad0` at zero.

| Field | Type | Value |
|---|---|---|
| `baseColorFactor` | `float4` | Base color in the material editor |
| `emissiveFactor` | `float4` | Emission |
| `metallicFactor` | `float` | Metallic slider |
| `roughnessFactor` | `float` | Roughness slider |
| `occlusionStrength` | `float` | Occlusion slider |
| `opacityFactor` | `float` | Base color alpha |
| `alphaCutoff` | `float` | Alpha cutoff |
| `materialFeatureMask` | `int` | Bit 1 (2) for albedo texture, bit 11 (2048) for emissive texture |
| `materialModel` | `float` | Always 0 |
| `normalScale` or `normalStrength` | `float` | Normal strength slider |

This example puts a custom field between standard fields and omits occlusion.

```hlsl
cbuffer PerMaterial : register(b2)
{
    float4 baseColorFactor;
    float4 emissiveFactor;
    float  waveSpeed;           // custom field from the .mat file
    float  metallicFactor;
    float  roughnessFactor;
    float  opacityFactor;
    int    materialFeatureMask;
    float4 tint;                // custom field
};
```

### Field offsets

DX11 uses `D3DReflect` on compiled DXBC. Vulkan reads member offsets from SPIR-V built with `-fvk-use-dx-layout` for HLSL packing.

If compilation or reflection fails, the editor or runtime logs a warning and falls back to fixed packing. The first nine fields in the table, from `baseColorFactor` through `materialModel`, start at byte 0. Custom parameters follow in `.mat` order starting at byte 60.

### Custom parameters

Use one line per parameter in the `.mat` file.

```text
float waveSpeed 0.5
vec4 tint 1 0 0 1
int mode 2
bool enabled true
texture noiseMap Textures/noise.png
```

When renaming a shader field, rename the corresponding material entry or the value will remain zero. Match `float`, `int`, `bool` and `float2` through `float4` (`vec2` through `vec4`) to the shader types. Oversized values are truncated to the field size to protect adjacent fields. The editor hides names starting with `_` and the engine skips them.

## Texture slots

| Slot | Usage |
|---|---|
| `t0` | Albedo or base color (`materialFeatureMask & 2`) |
| `t1` | Normal map |
| `t2` | Occlusion, roughness and metallic (ORM) |
| `t3` | Emission (`materialFeatureMask & 2048`) |
| `t4`–`t12` | Reserved for shadow maps, IBL, pass textures, history and bloom |
| `t13`–`t15` | Custom textures |

The material supports 16 slots. Match the texture name in the shader and material. For example, `texture noiseMap Textures/noise.png` corresponds to `Texture2D noiseMap : register(t13);`. On DX11 and Vulkan the editor and runtime read the HLSL register from the compiled shader. If reflection fails, the log reports a warning and custom textures bind sequentially from `t2`, which conflicts with ORM and emission.

Check for an albedo texture before sampling.

```hlsl
float4 texColor = (materialFeatureMask & 2)
    ? tAlbedo.Sample(sLinear, uv)
    : float4(1, 1, 1, 1);
```

## Fixed vertex layout

```hlsl
VK_LOC(0) float3 position : POSITION;
VK_LOC(1) float3 normal   : NORMAL;
VK_LOC(4) float2 texCoord : TEXCOORD0;
```

Vulkan locations match `VertexSemantic` values. Position is 0, Normal 1, Tangent 2, Bitangent 3, TexCoord0 4, TexCoord1 5 and Color0 6.

## Entry point

Name the entry point `main`.

```hlsl
float4 main(PSInput IN) : SV_TARGET { ... }  // valid
float4 myShader(...)                { ... }  // invalid
```

## Per-object binding on Vulkan and DX11

Inline the following declarations in custom shaders to avoid a dependency on `per_object_binding.hlsl`.

```hlsl
#ifdef KROM_VULKAN_PUSH_PER_OBJECT
// Vulkan: Push Constants
struct KromPerObjectPushConstantsData {
    float4 worldRow0; float4 worldRow1; float4 worldRow2;
    float4 worldInvTRow0; float4 worldInvTRow1; float4 worldInvTRow2;
    float4 entityId;
};
[[vk::push_constant]] KromPerObjectPushConstantsData g_kromPerObjectPush;

float4 KromObjectPositionWS(float3 p) {
    float4 lp = float4(p, 1.0f);
    return float4(dot(g_kromPerObjectPush.worldRow0, lp),
                  dot(g_kromPerObjectPush.worldRow1, lp),
                  dot(g_kromPerObjectPush.worldRow2, lp), 1.0f);
}
float3 KromObjectNormalWS(float3 n) {
    float4 ln = float4(n, 0.0f);
    return float3(dot(g_kromPerObjectPush.worldInvTRow0, ln),
                  dot(g_kromPerObjectPush.worldInvTRow1, ln),
                  dot(g_kromPerObjectPush.worldInvTRow2, ln));
}
#else
// DX11: Constant Buffer
cbuffer PerObject : register(b1) {
    float4x4 worldMatrix;
    float4x4 worldMatrixInvT;
    float4   entityId;
};
float4 KromObjectPositionWS(float3 p) { return mul(worldMatrix, float4(p, 1.0f)); }
float3 KromObjectNormalWS(float3 n)   { return mul((float3x3)worldMatrixInvT, n); }
#endif
```

## Reserved names

The editor excludes these names and all names starting with `_` from the custom parameter list.

```
baseColorFactor  emissiveFactor  metallicFactor  roughnessFactor
normalStrength   normalScale     occlusionStrength  opacityFactor
alphaCutoff      uvScale         uvOffset        materialFeatureMask
materialModel    albedo  baseColor  baseColorMap  normal  normalMap
orm  ormMap  emissive  emissiveMap  tAlbedo  tNormal  tORM  tEmissive
uAlbedo  uNormal  uORM  uEmissive  sLinear  sLinearWrap
```

## Material editor

The editor reflects custom parameters into sliders, color pickers and texture pickers. Values persist in the `.mat` file across sessions.

The editor scans shader source on every backend. It shows **Metallic**, **Roughness**, **Occlusion** and **Normal Strength** only when `PerMaterial` declares the corresponding field using its exact standard name. The editor and runtime pass the values to the shader. For instance, `animated_color` uses Metallic for speed and Roughness for wave strength. Omit a field to hide its control.
