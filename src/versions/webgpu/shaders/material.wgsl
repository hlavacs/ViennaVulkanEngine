// Scene geometry: vertex transform, material evaluation, forward colour, G-buffer and shadow entry points.
// Absent material maps are bound as white textures and always sampled, which keeps textureSample in uniform control flow.

@group(2) @binding(0) var baseColorMap: texture_2d<f32>;
@group(2) @binding(1) var normalMap: texture_2d<f32>;
@group(2) @binding(2) var metalnessMap: texture_2d<f32>;
@group(2) @binding(3) var roughnessMap: texture_2d<f32>;
@group(2) @binding(4) var emissiveMap: texture_2d<f32>;
@group(2) @binding(5) var occlusionMap: texture_2d<f32>;

struct VertexInput {
    @builtin(instance_index) object: u32,
    @location(0) position: vec3f,
    @location(1) normal: vec3f,
    @location(2) texCoord: vec2f,
    @location(3) tangent: vec4f,
}

struct VertexOutput {
    @invariant @builtin(position) position: vec4f, // The depth pre-pass and the blending pass must agree exactly.
    @location(0) worldPos: vec3f,
    @location(1) texCoord: vec2f,
    @location(2) normal: vec3f,
    @location(3) tangent: vec4f,
    @location(4) @interpolate(flat) object: u32,
}

fn worldPosition(input: VertexInput, object: GpuObject) -> vec4f {
    var position = object.model * vec4f(input.position, 1.0);
    if ((object.flags & kWaterFlag) != 0u) { position.y += oceanWave(position.xz, object.waves).x; }
    return position;
}

@vertex
fn vertexMain(input: VertexInput) -> VertexOutput {
    let object = objects[input.object];
    var output: VertexOutput;
    output.object = input.object;
    // The sky follows the camera's rotation only and lies just inside the far plane.
    if ((object.flags & kSkyFlag) != 0u) {
        var clip = frame.projection * vec4f(upper3x3(frame.view) * input.position, 1.0);
        clip.z = 0.999999 * clip.w;
        output.position = toClip(clip);
        output.worldPos = input.position;
        return output;
    }
    var world = worldPosition(input, object);
    // Sprites keep their world origin and span the quad along the camera's right and up vectors.
    if ((object.flags & kSpriteFlag) != 0u) {
        let scale = vec2f(length(object.model[0].xyz), length(object.model[1].xyz));
        let right = vec3f(frame.view[0].x, frame.view[1].x, frame.view[2].x);
        let up = vec3f(frame.view[0].y, frame.view[1].y, frame.view[2].y);
        world = vec4f(object.model[3].xyz + right * (input.position.x * scale.x) + up * (input.position.y * scale.y), 1.0);
        output.position = toClip(frame.projection * frame.view * world);
        output.worldPos = world.xyz;
        output.texCoord = input.texCoord;
        output.normal = vec3f(frame.view[0].z, frame.view[1].z, frame.view[2].z);
        return output;
    }
    output.position = toClip(frame.projection * frame.view * world);
    output.worldPos = world.xyz;
    output.texCoord = input.texCoord;
    output.normal = normalizeTransformed(input.normal, normalMatrix(object.model) * input.normal);
    output.tangent = vec4f(normalizeTransformed(input.tangent.xyz, upper3x3(object.model) * input.tangent.xyz), input.tangent.w);
    return output;
}

@vertex
fn shadowVertexMain(input: VertexInput) -> @builtin(position) vec4f {
    return toClip(frame.shadowViewProjs[passData.shadowMatrixIndex] * worldPosition(input, objects[input.object]));
}

struct Evaluated {
    surface: Surface,
    alpha: f32,
}

/// Samples the material maps and applies cut-out alpha, normal mapping and animated water normals.
fn evaluateSurface(input: VertexOutput) -> Evaluated {
    let object = objects[input.object];
    let material = materials[object.materialIndex];
    let rawNormal = normalize(cross(dpdx(input.worldPos), dpdy(input.worldPos)));
    var texCoord = input.texCoord;
    if ((object.flags & kSpriteFlag) != 0u) { // A sprite edge must not blend with the opposite edge.
        let edge = 0.5 / vec2f(textureDimensions(baseColorMap));
        texCoord = clamp(texCoord, edge, 1.0 - edge);
    }
    let texel = textureSample(baseColorMap, materialSampler, texCoord);
    let mapped = textureSample(normalMap, materialSampler, input.texCoord).rgb * 2.0 - 1.0;
    let metalnessTexel = textureSample(metalnessMap, materialSampler, input.texCoord).b;
    let roughnessTexel = textureSample(roughnessMap, materialSampler, input.texCoord).g;
    let emissiveTexel = textureSample(emissiveMap, materialSampler, input.texCoord).rgb;
    let occlusionTexel = textureSample(occlusionMap, materialSampler, input.texCoord).r;

    let baseColor = material.baseColorFactor.rgb * texel.rgb;
    let coverage = material.baseColorFactor.a * texel.a;
    if (material.emissiveFactor.w == kAlphaMask && coverage < kAlphaCutoff) { discard; }
    let blended = material.emissiveFactor.w == kAlphaBlend || (object.flags & kSpriteFlag) != 0u;
    var result: Evaluated;
    result.alpha = select(1.0, coverage, blended) * object.opacity;
    let roughness = saturate(material.roughnessFactor * select(1.0, roughnessTexel, material.roughnessTexture != kNoTexture));
    let metalness = saturate(material.metalnessFactor * select(1.0, metalnessTexel, material.metalnessTexture != kNoTexture));
    let emissive = material.emissiveFactor.rgb * select(vec3f(1.0), emissiveTexel, material.emissiveTexture != kNoTexture);
    let ambientOcclusion = select(1.0, occlusionTexel, material.ambientOcclusionTexture != kNoTexture);
    let viewDir = normalize(worldEye() - input.worldPos);
    var normal = select(rawNormal, normalize(input.normal), length(input.normal) > 0.5);
    if (material.normalTexture != kNoTexture) {
        let tangentRaw = input.tangent.xyz - normal * dot(normal, input.tangent.xyz);
        let tangentLengthSquared = dot(tangentRaw, tangentRaw);
        if (tangentLengthSquared > 1.0e-8) {
            let tangent = tangentRaw * inverseSqrt(tangentLengthSquared);
            let bitangent = cross(normal, tangent) * select(1.0, -1.0, input.tangent.w < 0.0);
            let perturbed = normalizeOrZero(tangent * mapped.x + bitangent * mapped.y + normal * mapped.z);
            normal = select(normal, perturbed, dot(perturbed, perturbed) > 0.0);
        }
    }
    if ((object.flags & kWaterFlag) != 0u) {
        let wave = oceanWave(input.worldPos.xz, object.waves);
        normal = normalize(vec3f(normal.x - wave.y * normal.y, normal.y, normal.z - wave.z * normal.y));
    }
    normal = select(normal, -normal, dot(normal, viewDir) < 0.0);
    result.surface.baseRoughness = vec4f(baseColor, roughness);
    result.surface.normalMetalness = vec4f(normal, metalness);
    result.surface.emissiveFlags = vec4f(emissive, ambientOcclusion + 2.0 * f32(object.flags & (kUnlitFlag | kWaterFlag)));
    return result;
}

@fragment
fn fragmentMain(input: VertexOutput) -> @location(0) vec4f {
    let object = objects[input.object];
    let material = materials[object.materialIndex];
    let evaluated = evaluateSurface(input); // Samples in uniform control flow, before the per-object sky branch.
    let size = vec2f(textureDimensions(baseColorMap));
    let d = normalize(input.worldPos);
    var uv = vec2f(atan2(d.x, -d.z) / (2.0 * kPi) + 0.5, 1.0 - acos(clamp(d.y, -1.0, 1.0)) / kPi);
    uv.y = clamp(uv.y, 0.5 / size.y, 1.0 - 0.5 / size.y); // The repeat sampler must not wrap over the poles.
    let panorama = textureSampleLevel(baseColorMap, materialSampler, uv, 0.0).rgb;
    if ((object.flags & kSkyFlag) != 0u) {
        if (physicalSky()) {
            let pixel = input.position.xy;
            return vec4f(skyColour(d, fract(52.9829189 * fract(dot(pixel, vec2f(0.06711056, 0.00583715))))), 1.0);
        }
        return vec4f(panorama * material.baseColorFactor.rgb, 1.0);
    }
    return vec4f(shadeSurface(input.worldPos, evaluated.surface, object.flags & (kUnlitFlag | kWaterFlag)), evaluated.alpha);
}

/// Depth-only pre-pass of blended surfaces: only their fully opaque texels hide what lies behind them.
@fragment
fn opaqueDepthMain(input: VertexOutput) -> @location(0) vec4f {
    if (evaluateSurface(input).alpha < kOpaqueAlpha) { discard; }
    return vec4f(0.0);
}

struct GBufferOutput {
    @location(0) baseRoughness: vec4f,
    @location(1) normalMetalness: vec4f,
    @location(2) emissiveFlags: vec4f,
}

/// Opaque geometry stores its attributes without evaluating lights.
@fragment
fn gbufferMain(input: VertexOutput) -> GBufferOutput {
    let surface = evaluateSurface(input).surface;
    return GBufferOutput(surface.baseRoughness, surface.normalMetalness, surface.emissiveFlags);
}
