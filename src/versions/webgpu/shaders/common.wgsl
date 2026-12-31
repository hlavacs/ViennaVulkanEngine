// Frame data shared by every scene pass. Layouts mirror FrameUniforms, GpuObject and GpuMaterial in Render/Renderer.ixx.
// Matrices follow the engine's Vulkan clip convention (y down, depth 0..1); vertex stages flip y for WebGPU (toClip).

const kMaxSpotLights: u32 = 10u;
const kMaxPointLights: u32 = 10u;
const kMaxDirectionalLights: u32 = 10u;
const kNumShadowCascades: u32 = 4u;
const kPointShadowFaces: u32 = 6u;
const kPointShadowBase: u32 = 10u;
const kDirShadowBase: u32 = 70u;
const kShadowMapResolution: f32 = 1024.0;
const kNoTexture: u32 = 0xFFFFFFFFu;
const kUnlitFlag: u32 = 1u;
const kSkyFlag: u32 = 2u;
const kSpriteFlag: u32 = 4u;
const kWaterFlag: u32 = 8u;
const kAlphaMask: f32 = 1.0;
const kAlphaBlend: f32 = 2.0;
const kAlphaCutoff: f32 = 0.5;
const kOpaqueAlpha: f32 = 0.99; // Blended texels at least this opaque also write depth.
const kPi: f32 = 3.14159265358979;

struct FrameUniforms {
    view: mat4x4f,
    projection: mat4x4f,
    shadowViewProjs: array<mat4x4f, 110>,
    cascadeSplits: vec4f,
    pointLightPositionRanges: array<vec4f, 10>,
    pointLightColorIntensities: array<vec4f, 10>,
    spotLightPositionRanges: array<vec4f, 10>,
    spotLightColorIntensities: array<vec4f, 10>,
    spotLightDirections: array<vec4f, 10>,
    spotLightConeAmbients: array<vec4f, 10>,
    directionalLightDirections: array<vec4f, 10>,
    directionalLightColorIntensities: array<vec4f, 10>,
    directionalLightAmbients: array<vec4f, 10>,
    activeDirectionalLightCount: u32,
    activeSpotLightCount: u32,
    ambient: f32,
    activePointLightCount: u32,
    fogColorDensity: vec4f,
    fogHeightTime: vec4f,
    inverseViewProjection: mat4x4f,
    viewport: vec4f,
    environmentLighting: vec4f,
    skySun: vec4f,
    skyParams: vec4f,
    cloudLayer: vec4f,
    cloudWind: vec4f,
    probeOrigin: vec4f,
    probeControl: vec4f,
    distanceMist: vec4f,
    skyRayleigh: vec4f,
    skyMie: vec4f,
    skyDiffuse: vec4f,
    skyZenith: vec4f,
}

struct GpuObject {
    model: mat4x4f,
    materialIndex: u32,
    flags: u32,
    opacity: f32,
    padding: u32,
    waves: vec4f,      // Water height, wavelength, angular speed and enabled flag.
}

struct GpuMaterial {
    baseColorFactor: vec4f,
    emissiveFactor: vec4f, // Alpha mode in w: 0 opaque, 1 mask, 2 blend.
    baseColorTexture: u32,
    normalTexture: u32,
    metalnessTexture: u32,
    roughnessTexture: u32,
    emissiveTexture: u32,
    ambientOcclusionTexture: u32,
    roughnessFactor: f32,
    metalnessFactor: f32,
    alphaCutoff: f32,
    sidedness: u32,
    padding: vec2f,
}

struct PassUniforms {
    shadowMatrixIndex: u32,
}

@group(0) @binding(0) var<uniform> frame: FrameUniforms;
@group(0) @binding(1) var<storage, read> objects: array<GpuObject>;
@group(0) @binding(2) var<storage, read> materials: array<GpuMaterial>;
@group(0) @binding(3) var<uniform> passData: PassUniforms;

/// Vulkan clip space to WebGPU clip space: the y axis points the other way.
fn toClip(position: vec4f) -> vec4f {
    return vec4f(position.x, -position.y, position.z, position.w);
}

fn normalizeOrZero(v: vec3f) -> vec3f {
    let lengthSquared = dot(v, v);
    return select(vec3f(0.0), v * inverseSqrt(lengthSquared), lengthSquared > 1.0e-12);
}

/// Normalizes a transformed mesh direction; zero when the mesh supplies none.
fn normalizeTransformed(source: vec3f, transformed: vec3f) -> vec3f {
    let lengthSquared = dot(transformed, transformed);
    return select(vec3f(0.0), transformed * inverseSqrt(lengthSquared), dot(source, source) > 0.0 && lengthSquared > 0.0);
}

fn upper3x3(m: mat4x4f) -> mat3x3f {
    return mat3x3f(m[0].xyz, m[1].xyz, m[2].xyz);
}

/// Cofactor of the model's upper 3x3: keeps normals perpendicular under non-uniform scale, sign-corrected for mirroring.
fn normalMatrix(model: mat4x4f) -> mat3x3f {
    let m = upper3x3(model);
    let cofactor = mat3x3f(cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]));
    return cofactor * select(1.0, -1.0, dot(m[0], cofactor[0]) < 0.0);
}

/// World-space eye from the inverse rigid view.
fn worldEye() -> vec3f {
    return -(transpose(upper3x3(frame.view)) * frame.view[3].xyz);
}

/// Two directional sine waves: height and its horizontal derivatives.
fn oceanWave(p: vec2f, waves: vec4f) -> vec3f {
    let k = 2.0 * kPi / max(waves.y, 0.001);
    let t = waves.z * frame.fogHeightTime.z;
    let a = k * (p.x + 0.37 * p.y) - t;
    let b = 1.31 * k * (0.33 * p.x + p.y) - 0.73 * t;
    return waves.x * vec3f(0.65 * sin(a) + 0.35 * sin(b),
        k * (0.65 * cos(a) + 0.35 * 1.31 * 0.33 * cos(b)), k * (0.65 * 0.37 * cos(a) + 0.35 * 1.31 * cos(b)));
}
