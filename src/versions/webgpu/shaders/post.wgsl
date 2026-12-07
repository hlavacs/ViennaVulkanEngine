// Fullscreen output passes: HDR to display (optional Khronos PBR Neutral), copies to the window, and mipmap downsampling.
// Neutral is adapted from KhronosGroup/ToneMapping PBR_Neutral/pbrNeutral.glsl, Apache-2.0 (Copyright 2024 Khronos Group).

struct OutputSettings {
    exposure: f32,
    neutral: u32,
}

@group(0) @binding(0) var source: texture_2d<f32>;
@group(0) @binding(1) var sourceSampler: sampler;
@group(0) @binding(2) var<uniform> settings: OutputSettings;

@vertex
fn fullscreenVertex(@builtin(vertex_index) vertex: u32) -> @builtin(position) vec4f {
    return vec4f(select(-1.0, 3.0, vertex == 1u), select(-1.0, 3.0, vertex == 2u), 0.0, 1.0);
}

/// Negative/NaN input becomes zero and +infinity the largest half float; exposed channels saturate at 1e6.
fn exposed(input: f32) -> f32 {
    let value = select(min(input, 65504.0), 0.0, input != input || input < 0.0);
    return select(value * settings.exposure, 1e6, value > 0.0 && settings.exposure > 1e6 / value);
}

fn neutral(input: vec3f) -> vec3f {
    let startCompression = 0.8 - 0.04;
    let desaturation = 0.15;
    let x = min(input.r, min(input.g, input.b));
    let offset = select(0.04, x - 6.25 * x * x, x < 0.08);
    var color = input - offset;
    let peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) { return color; }
    let d = 1.0 - startCompression;
    let newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    let g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return mix(color, vec3f(newPeak), g);
}

fn srgb(value: f32) -> f32 {
    return select(1.055 * pow(value, 1.0 / 2.4) - 0.055, 12.92 * value, value <= 0.0031308);
}

/// Linear HDR to sRGB-encoded display colour on a UNORM target; the legacy path clamps without tone mapping.
@fragment
fn outputMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
    let pixel = textureLoad(source, vec2i(position.xy), 0);
    var color = saturate(pixel.rgb);
    if (settings.neutral != 0u) { color = saturate(neutral(vec3f(exposed(pixel.r), exposed(pixel.g), exposed(pixel.b)))); }
    return vec4f(srgb(color.r), srgb(color.g), srgb(color.b), 1.0);
}

/// Copies the finished window image to the presented surface texture.
@fragment
fn copyMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
    return textureLoad(source, vec2i(position.xy), 0);
}

/// Averages the four texels of the next larger mip level with one bilinear sample.
@fragment
fn downsampleMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
    let targetSize = max(vec2f(textureDimensions(source)) / 2.0, vec2f(1.0));
    return textureSampleLevel(source, sourceSampler, position.xy / targetSize, 0.0);
}
