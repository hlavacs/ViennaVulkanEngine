// Dear ImGui geometry over the finished image; colours and images are authored sRGB values on a UNORM target.

struct GuiUniforms {
    scale: vec2f,
    translate: vec2f,
}

@group(0) @binding(0) var<uniform> gui: GuiUniforms;
@group(0) @binding(1) var guiSampler: sampler;
@group(1) @binding(0) var guiTexture: texture_2d<f32>;

struct GuiVertex {
    @location(0) position: vec2f,
    @location(1) uv: vec2f,
    @location(2) color: vec4f,
}

struct GuiFragment {
    @builtin(position) position: vec4f,
    @location(0) uv: vec2f,
    @location(1) color: vec4f,
}

@vertex
fn guiVertex(input: GuiVertex) -> GuiFragment {
    return GuiFragment(vec4f(input.position * gui.scale + gui.translate, 0.0, 1.0), input.uv, input.color);
}

@fragment
fn guiFragment(input: GuiFragment) -> @location(0) vec4f {
    return input.color * textureSample(guiTexture, guiSampler, input.uv);
}
