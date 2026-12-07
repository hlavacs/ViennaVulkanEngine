// Fullscreen lighting of the G-buffer (Vienna WebGPU Engine deferred_composition pattern) with VVE's shared shading.

@group(2) @binding(0) var gBase: texture_2d<f32>;
@group(2) @binding(1) var gNormal: texture_2d<f32>;
@group(2) @binding(2) var gEmissive: texture_2d<f32>;
@group(2) @binding(3) var gDepth: texture_depth_2d;

@vertex
fn fullscreenVertex(@builtin(vertex_index) vertex: u32) -> @builtin(position) vec4f {
    return vec4f(select(-1.0, 3.0, vertex == 1u), select(-1.0, 3.0, vertex == 2u), 0.0, 1.0);
}

/// Reconstructs the world position; pixel rows grow downwards, as Vulkan's clip y does.
fn surfaceWorldPosition(pixel: vec2f, depth: f32) -> vec3f {
    let clip = pixel / frame.viewport.xy * 2.0 - 1.0;
    let homogeneous = frame.inverseViewProjection * vec4f(clip, depth, 1.0);
    return homogeneous.xyz / homogeneous.w;
}

@fragment
fn lightingMain(@builtin(position) position: vec4f) -> @location(0) vec4f {
    let pixel = vec2i(position.xy);
    let depth = textureLoad(gDepth, pixel, 0);
    if (depth >= 1.0) { discard; } // Keeps the clear colour for empty pixels and the later sky pass.
    var surface: Surface;
    surface.baseRoughness = textureLoad(gBase, pixel, 0);
    surface.normalMetalness = textureLoad(gNormal, pixel, 0);
    surface.emissiveFlags = textureLoad(gEmissive, pixel, 0);
    let worldPos = surfaceWorldPosition(position.xy, depth);
    return vec4f(shadeSurface(worldPos, surface, u32(floor(surface.emissiveFlags.a / 2.0))), 1.0);
}
