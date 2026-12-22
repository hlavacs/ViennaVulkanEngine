/** @file @brief Opt-in fullscreen HDR display transform; scene HDR is never modified.
 * Adapted from KhronosGroup/ToneMapping PBR_Neutral/pbrNeutral.glsl, Apache-2.0,
 * revision 180b1a7bddec33f73fe41712a2963cc3ad8e5547 (Copyright 2024 Khronos Group).
 * https://github.com/KhronosGroup/ToneMapping/blob/180b1a7bddec33f73fe41712a2963cc3ad8e5547/PBR_Neutral/pbrNeutral.glsl
 */
[[vk::binding(0, 0)]] Texture2D<float4> source; ///< Resolved HDR or the completed vvppl destination, in GENERAL.
struct OutputSettings {
    float exposure; ///< Validated positive finite multiplier, applied before Neutral.
    uint encodeSrgb; ///< UNORM output requires shader encoding; sRGB attachments encode themselves.
    uint neutral; ///< Zero selects the clamped identity used to prepare SMAA without tone mapping.
    float contrast;
    float saturation;
};
[[vk::push_constant]] ConstantBuffer<OutputSettings> settings;

/// @brief Vertex-buffer-free triangle covering every output pixel exactly once.
[shader("vertex")]
float4 toneMapVertex(uint id : SV_VulkanVertexID) : SV_Position {
    return float4(float2((id << 1) & 2, id & 2) * 2 - 1, 0, 1);
}

/// @brief Negative/NaN input becomes zero, +infinity becomes 65504 (largest FP16 scene value).
/// Exposed channels saturate at 1e6 before the reference operator, preventing finite-exposure overflow.
float exposed(float value) {
    value = isnan(value) || value < 0 ? 0 : min(value, 65504.0);
    return value > 0 && settings.exposure > 1e6 / value ? 1e6 : value * settings.exposure;
}

/// @brief Pinned Khronos PBR Neutral; ordinary nonnegative exposed values retain the reference behaviour.
float3 neutral(float3 color) {
    const float startCompression = 0.8 - 0.04;
    const float desaturation = 0.15;
    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;
    float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) return color;
    const float d = 1.0 - startCompression;
    float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return lerp(color, float3(newPeak), g);
}

// SDR AgX approximation. Rec.709 / inset and outset coefficients rounded
// from Godot's tonemap.glsl. See https://allenwp.com/blog/2025/05/29/allenwp-tonemapping-curve/
// The two segments share a tangent at 18% grey. White rolls off near 16.
float3 agx(float3 rgb) {
    float3 c = float3(dot(rgb,float3(.544815,.373787,.081398)),
                      dot(rgb,float3(.140417,.754138,.105445)),
                      dot(rgb,float3(.088810,.178872,.732318)));
    float3 toe = pow(min(c,float3(.18)),float3(1.25));
    float3 low = toe / (toe + 0.5341116);
    float3 h = max(c - 0.18, float3(0.0));
    float3 high = saturate(0.18 + (1.025 * h) * (1.0 + h / 312.9) / (1.0 + 1.25 * h));
    float3 mapped = select(c < float3(.18),low,high);
    return saturate(float3(dot(mapped,float3(1.964887,-.855988,-.108899)),
                           dot(mapped,float3(-.299313,1.326398,-.027085)),
                           dot(mapped,float3(-.164353,-.238184,1.402537))));
}

/// @brief Encode RGB exactly once on UNORM SRGB_NONLINEAR surfaces; alpha is never transfer-encoded.
float srgb(float value) {
    return value <= 0.0031308 ? 12.92 * value : 1.055 * pow(value, 1.0 / 2.4) - 0.055;
}

/// @brief Output linear RGB through sRGB attachments, or encoded RGB through UNORM; preserve source alpha.
[shader("fragment")]
float4 toneMapFragment(float4 position : SV_Position) : SV_Target {
    float4 pixel = source.Load(int3(int2(position.xy), 0));
    float3 scene = float3(exposed(pixel.r), exposed(pixel.g), exposed(pixel.b));
    float3 color = settings.neutral == 2 ? agx(scene) : settings.neutral == 1 ? saturate(neutral(scene)) : saturate(pixel.rgb);
    if (settings.neutral != 0 && (settings.contrast != 1 || settings.saturation != 1)) {
        float3 display = (pow(saturate(color),1.0/2.2) - 0.5) * settings.contrast + 0.5;
        float grey = dot(display,float3(0.2126,0.7152,0.0722));
        color = pow(saturate(lerp(grey.xxx,display,settings.saturation)),2.2);
    }
    if (settings.encodeSrgb != 0) color = float3(srgb(color.r), srgb(color.g), srgb(color.b));
    return float4(color, pixel.a);
}
