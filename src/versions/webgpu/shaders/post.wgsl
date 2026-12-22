// Fullscreen output passes: HDR to display (optional Khronos PBR Neutral), copies to the window, and mipmap downsampling.
// Neutral is adapted from KhronosGroup/ToneMapping PBR_Neutral/pbrNeutral.glsl, Apache-2.0 (Copyright 2024 Khronos Group).

struct OutputSettings {
    exposure: f32,
    neutral: u32,
    contrast: f32,
    saturation: f32,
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

// SDR AgX approximation. Rec.709 / inset and outset coefficients rounded
// from Godot's tonemap.glsl. See https://allenwp.com/blog/2025/05/29/allenwp-tonemapping-curve/
// The two segments share a tangent at 18% grey. White rolls off near 16.
fn agx(rgb: vec3f) -> vec3f {
    let c = vec3f(dot(rgb,vec3f(.544815,.373787,.081398)),
                      dot(rgb,vec3f(.140417,.754138,.105445)),
                      dot(rgb,vec3f(.088810,.178872,.732318)));
    let toe = pow(min(c,vec3f(.18)),vec3f(1.25));
    let low = toe / (toe + 0.5341116);
    let h = max(c - 0.18, vec3f(0.0));
    let high = saturate(0.18 + (1.025 * h) * (1.0 + h / 312.9) / (1.0 + 1.25 * h));
    let mapped = select(high,low,c < vec3f(.18));
    return saturate(vec3f(dot(mapped,vec3f(1.964887,-.855988,-.108899)),
                           dot(mapped,vec3f(-.299313,1.326398,-.027085)),
                           dot(mapped,vec3f(-.164353,-.238184,1.402537))));
}

fn srgb(value: f32) -> f32 {
    return select(1.055 * pow(value, 1.0 / 2.4) - 0.055, 12.92 * value, value <= 0.0031308);
}

/// Linear HDR to sRGB-encoded display colour on a UNORM target; the legacy path clamps without tone mapping.
@fragment
fn outputMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
    let pixel = textureLoad(source, vec2i(position.xy), 0);
    var color = saturate(pixel.rgb);
    if (settings.neutral != 0u) {
        let scene = vec3f(exposed(pixel.r), exposed(pixel.g), exposed(pixel.b));
        if (settings.neutral == 2u) { color = agx(scene); }
        else { color = saturate(neutral(scene)); }
        if (settings.contrast != 1.0 || settings.saturation != 1.0) {
            let display = (pow(saturate(color),vec3f(1.0/2.2)) - 0.5) * settings.contrast + 0.5;
            let grey = dot(display,vec3f(0.2126,0.7152,0.0722));
            color = pow(saturate(mix(vec3f(grey),display,settings.saturation)),vec3f(2.2));
        }
    }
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
