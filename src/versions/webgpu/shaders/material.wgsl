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

// Every pass decodes the same draw and synthesizes identical shadow geometry.
fn meadowVertex(raw: VertexInput) -> VertexInput {
    var v = raw;
    v.object = raw.object >> 4u;
    let blade = raw.object & 15u;
    if (blade == 0u) {
        let obj = objects[v.object];
        if ((obj.flags & 32u) != 0u) {
            let foot = obj.model[3].xyz;
            let reach = smoothstep(0.1, 2.8, length(v.position.xz)) * smoothstep(0.0, 1.8, v.position.y);
            let phase = frame.fogHeightTime.z * 0.91 - dot(foot.xz,vec2f(0.091,0.054));
            let limb = dot(v.position,vec3f(0.71,-0.35,-0.46));
            let flex = sin(phase * 2.0 + limb);
            let fine = sin(phase * 5.0 + limb * 2.2 + v.texCoord.y);
            let motion = vec2f(0.053,0.036)*flex + vec2f(-0.018,0.024)*fine*reach;
            v.position += vec3f(motion.x, 0.009*flex, motion.y)*reach;
        }
        return v;
    }
    let root = raw.tangent.xyz;
    let t = raw.tangent.w;
    let k = f32(blade - 1u);
    let angle = k * 2.399963;
    let turn = mat2x2f(cos(angle), sin(angle), -sin(angle), cos(angle));
    let delta = v.position - root;
    let size = 0.78 + 0.42 * fract(k * 0.618034 + 0.51);
    let phase = frame.fogHeightTime.z * 0.91 - dot(root.xz, vec2f(0.091, 0.054));
    let wind = 0.026 + 0.071*sin(phase) + 0.021*sin(phase*3.0 + k);
    let bend = turn * delta.xz * size + vec2f(1.0,0.54) * (delta.y*t*wind);
    v.position = root + vec3f(bend.x, delta.y*size, bend.y);
    let n = turn * v.normal.xz;
    v.normal = vec3f(n.x,v.normal.y,n.y);
    v.tangent = vec4f(0.0);
    return v;
}

@vertex
fn vertexMain(raw: VertexInput) -> VertexOutput {
    let input = meadowVertex(raw);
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
fn shadowVertexMain(raw: VertexInput) -> @builtin(position) vec4f {
    let input = meadowVertex(raw);
    return toClip(frame.shadowViewProjs[passData.shadowMatrixIndex] * worldPosition(input, objects[input.object]));
}

struct ShadowCard {
    @builtin(position) clip: vec4f,
    @location(0) uv: vec2f,
    @location(1) @interpolate(flat) slot: u32,
}

@vertex
fn maskedShadowVertex(raw: VertexInput) -> ShadowCard {
    let v = meadowVertex(raw);
    let obj = objects[v.object];
    let clip = frame.shadowViewProjs[passData.shadowMatrixIndex] * worldPosition(v, obj);
    return ShadowCard(toClip(clip), v.texCoord, obj.materialIndex);
}

@fragment
fn maskedShadowFragment(card: ShadowCard) {
    let mat = materials[card.slot];
    let coverage = mat.baseColorFactor.a * textureSample(baseColorMap,materialSampler,card.uv).a;
    if (coverage < mat.alphaCutoff) { discard; }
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
    if (material.emissiveFactor.w == kAlphaMask && coverage < material.alphaCutoff) { discard; }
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
    // Blade normals are intentionally bent upward, even on the back of a ribbon.
    if ((object.flags & 64u) == 0u) {
        normal = select(normal, -normal, dot(normal, viewDir) < 0.0);
    }
    result.surface.baseRoughness = vec4f(baseColor, roughness);
    result.surface.normalMetalness = vec4f(normal, metalness);
    result.surface.emissiveFlags = vec4f(emissive, ambientOcclusion + 2.0 * f32(object.flags & (kUnlitFlag | kWaterFlag | 96u)));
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
    return vec4f(shadeSurface(input.worldPos, evaluated.surface, object.flags & (kUnlitFlag | kWaterFlag | 96u)), evaluated.alpha);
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
