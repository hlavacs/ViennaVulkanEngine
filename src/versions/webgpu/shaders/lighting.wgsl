// Lighting shared by forward fragments and deferred samples: shadow PCF, the Vienna WebGPU Engine's GGX helpers,
// the physical sky and haze, and VVE's classic/physically based light loop.

@group(1) @binding(0) var spotShadows: texture_depth_2d_array;
@group(1) @binding(1) var directionalShadows: texture_depth_2d_array;
@group(1) @binding(2) var pointShadows: texture_depth_2d_array;
@group(1) @binding(3) var shadowSampler: sampler_comparison;
@group(1) @binding(4) var environmentTexture: texture_2d<f32>;
@group(1) @binding(5) var materialSampler: sampler;

const kShadowOccludedFactor: f32 = 0.35;
const kDirectionalCompareBias: f32 = 0.00005;
const kShadowNearPlane: f32 = 0.1;

/// Surface attributes; also the G-buffer layout.
struct Surface {
    baseRoughness: vec4f,
    normalMetalness: vec4f,
    emissiveFlags: vec4f, // Emission; AO + twice the unlit/water flags.
}

/// Converts a two-centimetre world-space receiver offset to nonlinear perspective depth.
fn perspectiveShadowBias(farPlane: f32, axialDepth: f32) -> f32 {
    let worldBias = 0.02;
    let biasedDepth = max(axialDepth, kShadowNearPlane + worldBias);
    let depthScale = (farPlane * kShadowNearPlane) / max(farPlane - kShadowNearPlane, 0.001);
    return max(depthScale * worldBias / (biasedDepth * max(biasedDepth - worldBias, 0.001)), 0.000002);
}

/// Averages a 3x3 grid of hardware-filtered depth comparisons (level zero, so allowed in non-uniform control flow).
fn pcfShadow(shadows: texture_depth_2d_array, uv: vec2f, layer: u32, referenceDepth: f32) -> f32 {
    let texelSize = 1.0 / kShadowMapResolution;
    var visibility = 0.0;
    for (var y = -1; y <= 1; y++) {
        for (var x = -1; x <= 1; x++) {
            visibility += textureSampleCompareLevel(shadows, shadowSampler, uv + vec2f(f32(x), f32(y)) * texelSize, layer, referenceDepth);
        }
    }
    return visibility / 9.0;
}

// --- Physical sky, clouds and weather haze (SkySettings); metres, sea level at y = 0. ---------------------------------

const kRayleigh = vec3f(5.8e-6, 13.6e-6, 33.1e-6);
const kMie: f32 = 1.2e-5;
const kEarthRadius: f32 = 6.36e6;
const kAtmosphereTop: f32 = 6.0e4;

fn physicalSky() -> bool { return frame.skySun.w > 0.0; }
fn cloudsEnabled() -> bool { return physicalSky() && frame.cloudLayer.z > 0.0; }

fn henyeyGreenstein(cosine: f32, g: f32) -> f32 {
    return (1.0 - g * g) / (4.0 * kPi * pow(max(1.0 + g * g - 2.0 * g * cosine, 1.0e-4), 1.5));
}

/// Optical depth over d metres of a medium whose density falls by exp(-falloff * height).
fn exponentialDepth(falloff: f32, y0: f32, dy: f32, d: f32) -> f32 {
    let k = falloff * dy;
    let mean = select((1.0 - exp(clamp(-k, -80.0, 80.0))) / k, 1.0, abs(k) < 0.001);
    return exp(clamp(-falloff * y0, -80.0, 80.0)) * mean * d;
}

fn hazeDepth(eye: vec3f, dir: vec3f, d: f32) -> f32 {
    return frame.fogColorDensity.w * exponentialDepth(frame.fogHeightTime.y, eye.y - frame.fogHeightTime.x, dir.y * d, d);
}

fn distanceMistAmount(distance: f32) -> f32 {
    return select(0.0, smoothstep(frame.distanceMist.x, frame.distanceMist.y, distance), frame.distanceMist.y > frame.distanceMist.x);
}

fn airDepth(eye: vec3f, dir: vec3f, d: f32) -> vec3f {
    return kRayleigh * exponentialDepth(1.0 / 8000.0, max(eye.y, 0.0), dir.y * d, d) +
        (kMie * frame.skyParams.x / 0.9) * exponentialDepth(1.0 / 1200.0, max(eye.y, 0.0), dir.y * d, d);
}

fn heightAlong(h: f32, mu: f32, t: f32) -> f32 { return h + t * mu + t * t / (2.0 * kEarthRadius); }
fn atmosphereLength(h: f32, mu: f32) -> f32 { return kEarthRadius * (sqrt(mu * mu + 2.0 * (kAtmosphereTop - h) / kEarthRadius) - mu); }

fn sunDepth(h: f32) -> vec3f {
    let mu = max(frame.skySun.y, 0.0);
    let pathLength = atmosphereLength(h, mu);
    var depth = vec3f(0.0);
    var previous = 0.0;
    for (var i = 1u; i <= 4u; i++) {
        let t = pathLength * f32(i * i) / 16.0;
        let y = max(heightAlong(h, mu, 0.5 * (previous + t)), 0.0);
        depth += (kRayleigh * exp(-y / 8000.0) + (kMie * frame.skyParams.x / 0.9) * exp(-y / 1200.0)) * (t - previous);
        previous = t;
    }
    return depth;
}

fn sunlightAt(h: f32) -> vec3f { return frame.skySun.w * exp(-sunDepth(max(h, 0.0))); }
fn diffuseTransmission(depth: f32) -> f32 { return 1.0 / (1.0 + 0.25 * depth); }

fn cloudCover(y: f32) -> vec2f {
    if (!cloudsEnabled() || y > frame.cloudLayer.x + frame.cloudLayer.y) { return vec2f(0.0); }
    let cover = frame.cloudLayer.z * frame.cloudLayer.z;
    return vec2f(cover, cover * diffuseTransmission(frame.cloudLayer.w * frame.cloudLayer.y));
}

fn skyRadiance(h: f32, direction: vec3f, steps: u32) -> vec3f {
    let dir = normalize(vec3f(direction.x, max(direction.y, 0.0), direction.z) + vec3f(0.0, 1.0e-4, 0.0));
    let sun = frame.skySun.xyz;
    let cosine = dot(dir, sun);
    let rayleighPhase = 3.0 / (16.0 * kPi) * (1.0 + cosine * cosine) + 0.05;
    let miePhase = henyeyGreenstein(cosine, 0.8) + 0.05;
    let altitude = max(h, 0.0);
    let pathLength = atmosphereLength(altitude, dir.y);
    var depth = vec3f(0.0);
    var light = vec3f(0.0);
    var diffuse = vec3f(0.0);
    var previous = 0.0;
    for (var i = 1u; i <= steps; i++) {
        let t = pathLength * f32(i * i) / f32(steps * steps);
        let dt = t - previous;
        let y = max(heightAlong(altitude, dir.y, 0.5 * (previous + t)), 0.0);
        let rayleigh = kRayleigh * exp(-y / 8000.0);
        let mie = kMie * frame.skyParams.x * exp(-y / 1200.0);
        let transmittance = exp(-(depth + sunDepth(y)));
        let cover = cloudCover(y);
        light += transmittance * (rayleigh * rayleighPhase + mie * miePhase) * ((1.0 - cover.x) * dt);
        diffuse += transmittance * (rayleigh + mie) * (cover.y * dt);
        depth += (rayleigh + mie / 0.9) * dt;
        previous = t;
    }
    return frame.skySun.w * (light + diffuse * (saturate(sun.y + 0.1) / kPi));
}

fn skyLight(eye: vec3f, dir: vec3f) -> vec3f {
    // At fixed elevation only the two scattering phase functions vary with azimuth.
    let horizontal = dir.xz * inverseSqrt(max(dot(dir.xz, dir.xz), 1.0e-12));
    let mu = clamp(dot(horizontal, frame.skySun.xz), -1.0, 1.0);
    let rayleigh = 3.0 / (16.0 * kPi) * (1.0 + mu * mu) + 0.05;
    let mie = henyeyGreenstein(mu, 0.8) + 0.05;
    var light = frame.skyRayleigh.rgb * rayleigh + frame.skyMie.rgb * mie + frame.skyDiffuse.rgb;
    if (dir.y > 0.01) { light = mix(light, frame.skyZenith.rgb, sqrt(dir.y)); }
    let cover = cloudCover(eye.y);
    if (cover.x <= 0.0) { return light; }
    let overcast = vec3f(frame.skySun.w * (cover.y / cover.x) * saturate(frame.skySun.y + 0.1) / kPi * 0.9);
    return mix(light, overcast, cover.x);
}

fn sunDisk(dir: vec3f) -> vec3f {
    let radius = frame.skyParams.y;
    let r = sqrt(max(2.0 * (1.0 - dot(dir, frame.skySun.xyz)), 0.0)) / max(radius, 1.0e-6);
    if (radius <= 0.0 || r >= 1.0 || dir.y < 0.0) { return vec3f(0.0); }
    let limb = 1.0 - 0.6 * (1.0 - sqrt(1.0 - r * r));
    return exp(-airDepth(vec3f(0.0), dir, 1.0e5)) * min(frame.skySun.w / (kPi * radius * radius), 3000.0) * limb * saturate((1.0 - r) * 6.0);
}

fn latticeHash(point: vec3f) -> f32 {
    let p = fract(point * 0.3183099 + 0.1) * 17.0;
    return fract(p.x * p.y * p.z * (p.x + p.y + p.z));
}

fn valueNoise(x: vec3f) -> f32 {
    let i = floor(x);
    let f = fract(x);
    let u = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(latticeHash(i), latticeHash(i + vec3f(1, 0, 0)), u.x), mix(latticeHash(i + vec3f(0, 1, 0)), latticeHash(i + vec3f(1, 1, 0)), u.x), u.y),
        mix(mix(latticeHash(i + vec3f(0, 0, 1)), latticeHash(i + vec3f(1, 0, 1)), u.x), mix(latticeHash(i + vec3f(0, 1, 1)), latticeHash(i + vec3f(1, 1, 1)), u.x), u.y), u.z);
}

fn cloudDensity(p: vec3f, detail: bool) -> f32 {
    let layer = (p.y - frame.cloudLayer.x) / frame.cloudLayer.y;
    if (layer <= 0.0 || layer >= 1.0) { return 0.0; }
    let coverage = frame.cloudLayer.z;
    let q = (p + vec3f(frame.cloudWind.x, 0.0, frame.cloudWind.y)) / 1500.0;
    var shape = 0.5 * valueNoise(q * 0.2) + 0.33 * valueNoise(q * 0.9) + 0.17 * valueNoise(q * 2.3);
    // Dense columns build high turrets, thinner banks break up earlier.
    shape -= 0.14 * smoothstep(0.38, 0.98, layer) * (1.0 - smoothstep(0.42, 0.76, shape));
    if (detail) { shape -= 0.12 * valueNoise(q * 7.0) * (1.0 - layer); }
    let profile = saturate(layer * 10.0) * saturate((1.0 - layer) / (1.0 - mix(0.3, 0.8, coverage)));
    return saturate((shape * profile - (1.0 - coverage) * 0.75) * 4.0) * coverage;
}

fn marchClouds(eye: vec3f, dir: vec3f, maxDistance: f32, skyBehind: vec3f, dither: f32) -> vec4f {
    let rise = select(dir.y, 1.0e-4, abs(dir.y) < 1.0e-4);
    let t0 = (frame.cloudLayer.x - eye.y) / rise;
    let t1 = (frame.cloudLayer.x + frame.cloudLayer.y - eye.y) / rise;
    let start = max(min(t0, t1), 0.0);
    let end = min(min(max(t0, t1), maxDistance), start + 6.0e4);
    if (end <= start) { return vec4f(0.0, 0.0, 0.0, 1.0); }
    let steps = 48u;
    let dt = (end - start) / f32(steps);
    let sun = frame.skySun.xyz;
    let cosine = dot(dir, sun);
    let phase = mix(henyeyGreenstein(cosine, 0.8), henyeyGreenstein(cosine, -0.3), 0.3);
    let sunlight = sunlightAt(frame.cloudLayer.x + frame.cloudLayer.y);
    let above = skyRadiance(frame.cloudLayer.x + frame.cloudLayer.y, vec3f(0.0, 1.0, 0.0), 6u);
    var light = vec3f(0.0);
    var transmittance = 1.0;
    var distance = 0.0;
    var weight = 0.0;
    for (var i = 0u; i < steps && transmittance > 0.01; i++) {
        let t = start + (f32(i) + dither) * dt;
        let p = eye + dir * t;
        let density = cloudDensity(p, true);
        if (density <= 0.0) { continue; }
        var lightDepth = 0.0;
        for (var j = 1u; j <= 4u; j++) { lightDepth += cloudDensity(p + sun * (50.0 * f32(j * j)), false) * 50.0 * f32(2u * j - 1u); }
        lightDepth *= frame.cloudLayer.w;
        let scattered = sunlight * (phase * exp(-lightDepth)
            + (0.92 * diffuseTransmission(lightDepth) + 0.41 * exp(-0.39 * lightDepth)
            + 0.17 * exp(-0.14 * lightDepth)) / (4.0 * kPi)) +
            above * (0.4 + 0.6 * saturate((p.y - frame.cloudLayer.x) / frame.cloudLayer.y));
        let absorbed = transmittance * (1.0 - exp(-density * frame.cloudLayer.w * dt));
        light += absorbed * scattered;
        distance += absorbed * t;
        weight += absorbed;
        transmittance -= absorbed;
    }
    if (transmittance <= 0.01) { transmittance = 0.0; }
    let air = exp(-airDepth(eye, dir, select(end, distance / weight, weight > 0.0)));
    return vec4f(light * air + skyBehind * (1.0 - air) * (1.0 - transmittance), transmittance);
}

fn cloudShadow(p: vec3f) -> f32 {
    if (!cloudsEnabled() || p.y >= frame.cloudLayer.x + frame.cloudLayer.y) { return 1.0; }
    let sun = frame.skySun.xyz;
    let rise = max(sun.y, 0.05);
    let start = max(frame.cloudLayer.x - p.y, 0.0) / rise;
    let step = frame.cloudLayer.y / rise / 3.0;
    var depth = 0.0;
    for (var i = 0u; i < 3u; i++) { depth += cloudDensity(p + sun * (start + (f32(i) + 0.5) * step), false) * step; }
    return exp(-depth * frame.cloudLayer.w);
}

fn hazeLight(eye: vec3f, dir: vec3f) -> vec3f {
    return 0.9 * (sunlightAt(eye.y) * cloudShadow(eye) * henyeyGreenstein(dot(dir, frame.skySun.xyz), 0.5) + skyLight(eye, vec3f(0.0, 1.0, 0.0)));
}

/// Sky, sun, clouds and camera haze seen in one direction.
fn skyColour(dir: vec3f, dither: f32) -> vec3f {
    let eye = worldEye();
    let deck = select(0.0, smoothstep(0.98, 1.0, frame.cloudLayer.z), cloudsEnabled());
    let sky = mix(skyRadiance(eye.y, dir, 16u), skyLight(eye, dir), deck);
    var clouds = vec4f(0.0, 0.0, 0.0, 1.0);
    if (cloudsEnabled()) { clouds = marchClouds(eye, dir, 1.0e9, skyLight(eye, dir), dither); }
    var colour = (sky + sunDisk(dir) * (1.0 - deck)) * clouds.a + clouds.rgb;
    colour = mix(colour, vec3f(dot(colour, vec3f(0.2126, 0.7152, 0.0722))), deck);
    if (frame.fogColorDensity.w > 0.0) {
        let haze = exp(-hazeDepth(eye, dir, 1.0e5));
        colour = colour * haze + hazeLight(eye, dir) * (1.0 - haze);
    }
    if (frame.distanceMist.y > frame.distanceMist.x) {
        colour = mix(colour, frame.fogColorDensity.rgb, 1.0 - smoothstep(0.05, 0.18, dir.y));
    }
    return colour;
}

fn applySkyAtmosphere(surfaceColour: vec3f, worldPos: vec3f) -> vec3f {
    let eye = worldEye();
    let d = length(worldPos - eye);
    if (d <= 0.0) { return surfaceColour; }
    let dir = (worldPos - eye) / d;
    let horizon = skyLight(eye, vec3f(dir.x, 0.0, dir.z));
    let air = exp(-airDepth(eye, dir, d));
    var colour = surfaceColour * air + horizon * (1.0 - air);
    if (cloudsEnabled() && max(eye.y, worldPos.y) > frame.cloudLayer.x && min(eye.y, worldPos.y) < frame.cloudLayer.x + frame.cloudLayer.y) {
        let clouds = marchClouds(eye, dir, d, horizon, latticeHash(worldPos));
        colour = colour * clouds.a + clouds.rgb;
    }
    if (frame.fogColorDensity.w == 0.0) { return colour; }
    let haze = exp(-hazeDepth(eye, dir, d));
    return colour * haze + hazeLight(eye, dir) * (1.0 - haze);
}

/// Physical sky or exponential height haze, then distance mist; zero density leaves surfaces unchanged.
fn applyAtmosphere(surfaceColour: vec3f, worldPos: vec3f) -> vec3f {
    let eye = worldEye();
    let d = length(worldPos - eye);
    if (frame.distanceMist.y > frame.distanceMist.x && d >= frame.distanceMist.y) { return frame.fogColorDensity.rgb; }
    var colour = surfaceColour;
    if (physicalSky()) {
        colour = applySkyAtmosphere(colour, worldPos);
    } else if (frame.fogColorDensity.w > 0.0 && d > 0.0) {
        colour = mix(frame.fogColorDensity.rgb, colour, exp(-hazeDepth(eye, (worldPos - eye) / d, d)));
    }
    return mix(colour, frame.fogColorDensity.rgb, distanceMistAmount(d));
}

// --- Materials: GGX/Smith/Schlick, as in the Vienna WebGPU Engine's lib/lighting.wgsl. ----------------------------------

fn fresnelSchlick(cosine: f32, f0: vec3f) -> vec3f {
    return f0 + (vec3f(1.0) - f0) * pow(clamp(1.0 - cosine, 0.0, 1.0), 5.0);
}

/// Analytic split-sum environment response (Karis 2014).
fn environmentReflectance(cosine: f32, roughness: f32, f0: vec3f) -> vec3f {
    let fit = saturate(roughness) * vec4f(-1.0, -0.0275, -0.572, 0.022) + vec4f(1.0, 0.0425, 1.04, -0.04);
    let grazing = min(fit.x * fit.x, exp2(-9.28 * saturate(cosine))) * fit.x + fit.y;
    let integrated = vec2f(-1.04, 1.04) * grazing + fit.zw;
    return saturate(f0 * integrated.x + integrated.y);
}

fn microfacetLight(color: vec3f, metalness: f32, roughness: f32, n: vec3f, v: vec3f, l: vec3f, flags: u32) -> vec3f {
    let nv = max(dot(n, v), 0.0001);
    let nl = saturate(dot(n, l));
    let h = normalizeOrZero(v + l);
    let nh = saturate(dot(n, h));
    let vh = saturate(dot(v, h));
    let a = max(roughness * roughness, 0.0025);
    let a2 = a * a;
    let denominator = nh * nh * (a2 - 1.0) + 1.0;
    let distribution = a2 / max(kPi * denominator * denominator, 1.0e-12);
    let visibilityV = 2.0 * nv / (nv + sqrt(a2 + (1.0 - a2) * nv * nv));
    let visibilityL = 2.0 * nl / max(nl + sqrt(a2 + (1.0 - a2) * nl * nl), 0.0001);
    let fresnel = fresnelSchlick(vh, mix(vec3f(select(select(0.04, 0.02, (flags & (kWaterFlag | 32u)) != 0u), 0.012, (flags & 64u) != 0u)), color, metalness));
    return ((vec3f(1.0) - fresnel) * color * (1.0 - metalness) / kPi +
        distribution * visibilityV * visibilityL * fresnel / max(4.0 * nv * nl, 0.0001)) * nl;
}

/// Filters the sky panorama (or the physical sky) over a GGX reflection lobe; roughness one approximates diffuse sky light.
fn sampleEnvironment(direction: vec3f, roughness: f32) -> vec3f {
    if (physicalSky()) {
        let eye = worldEye();
        let dir = normalize(direction);
        let above = skyLight(eye, vec3f(0.0, 1.0, 0.0));
        let mean = mix(0.15 * above, above, saturate(0.5 + 0.5 * dir.y));
        return mix(skyLight(eye, dir), mean, roughness) * frame.environmentLighting.y;
    }
    if (frame.environmentLighting.x < 0.0) { return vec3f(0.0); }
    let size = textureDimensions(environmentTexture);
    let levels = textureNumLevels(environmentTexture);
    let n = normalize(direction);
    let tangent = normalize(cross(select(vec3f(1, 0, 0), vec3f(0, 1, 0), abs(n.y) < 0.99), n));
    let bitangent = cross(n, tangent);
    let a = max(roughness * roughness, 0.001);
    let lod = min(f32(levels - 1u), roughness * f32(levels - 1u) * 0.65);
    let edge = min(0.5, 0.5 * exp2(lod) / f32(size.y));
    var result = vec3f(0.0);
    var weight = 0.0;
    for (var i = 0u; i < 8u; i++) {
        let u = (f32(i) + 0.5) / 8.0;
        let phi = f32(i) * 2.39996323;
        let cosine = sqrt((1.0 - u) / (1.0 + (a * a - 1.0) * u));
        let sine = sqrt(max(0.0, 1.0 - cosine * cosine));
        let h = tangent * (cos(phi) * sine) + bitangent * (sin(phi) * sine) + n * cosine;
        let l = reflect(-n, h);
        let w = saturate(dot(n, l));
        let uv = vec2f(atan2(l.x, -l.z) / (2.0 * kPi) + 0.5, clamp(1.0 - acos(clamp(l.y, -1.0, 1.0)) / kPi, edge, 1.0 - edge));
        result += textureSampleLevel(environmentTexture, materialSampler, uv, lod).rgb * w;
        weight += w;
    }
    return result * frame.environmentLighting.y / max(weight, 0.0001);
}

/// One lighting implementation shared by forward fragments and reconstructed deferred samples.
fn shadeSurface(worldPos: vec3f, surface: Surface, flags: u32) -> vec3f {
    let baseColor = surface.baseRoughness.rgb;
    if ((flags & kUnlitFlag) != 0u) { return applyAtmosphere(baseColor, worldPos); }
    let roughness = surface.baseRoughness.a;
    let metalness = surface.normalMetalness.a;
    let normal = normalize(surface.normalMetalness.xyz);
    let emissive = surface.emissiveFlags.rgb;
    let ambientOcclusion = surface.emissiveFlags.a - 2.0 * f32(flags);
    let viewDir = normalize(worldEye() - worldPos);
    let ambient = frame.ambient * ambientOcclusion;
    let shininess = mix(4.0, 128.0, (1.0 - roughness) * (1.0 - roughness));
    let specularStrength = mix(0.3, 1.0, metalness);
    let diffuseColor = baseColor * (1.0 - metalness);
    let specularColor = mix(vec3f(specularStrength), baseColor * specularStrength, metalness);
    let physicallyBased = frame.environmentLighting.z != 0.0 || (flags & kWaterFlag) != 0u;

    var pointContribution = vec3f(0.0);
    for (var i = 0u; i < frame.activePointLightCount; i++) {
        let range = frame.pointLightPositionRanges[i].w;
        let offset = frame.pointLightPositionRanges[i].xyz - worldPos;
        let distance = length(offset);
        let lightDir = offset / max(distance, 0.001);
        let falloff = saturate(1.0 - distance / range);
        let attenuation = falloff * falloff;
        let halfVector = normalize(lightDir + viewDir);
        let light = frame.pointLightColorIntensities[i].rgb * frame.pointLightColorIntensities[i].w;
        let toFragment = -offset;
        let a = abs(toFragment);
        var face = select(5u, 4u, toFragment.z >= 0.0);
        if (a.x >= a.y && a.x >= a.z) { face = select(1u, 0u, toFragment.x >= 0.0); }
        else if (a.y >= a.z) { face = select(3u, 2u, toFragment.y >= 0.0); }
        let layer = i * kPointShadowFaces + face;
        let clip = frame.shadowViewProjs[kPointShadowBase + layer] * vec4f(worldPos, 1.0);
        let ndc = clip.xyz / select(0.001, clip.w, abs(clip.w) > 0.001);
        let uv = ndc.xy * 0.5 + 0.5;
        let inside = clip.w > 0.001 && all(uv >= vec2f(0.0)) && all(uv <= vec2f(1.0)) && ndc.z >= 0.0 && ndc.z <= 1.0;
        var pcf = 1.0;
        if (inside) { pcf = pcfShadow(pointShadows, uv, layer, ndc.z - perspectiveShadowBias(range, clip.w)); }
        var response = diffuseColor * max(dot(normal, lightDir), 0.0) + specularColor * pow(max(dot(normal, halfVector), 0.0), shininess);
        if (physicallyBased) { response = microfacetLight(baseColor, metalness, roughness, normal, viewDir, lightDir, flags); }
        pointContribution += light * response * attenuation * mix(kShadowOccludedFactor, 1.0, pcf);
    }

    let viewDepth = -(frame.view * vec4f(worldPos, 1.0)).z;
    var directionalContribution = vec3f(0.0);
    for (var i = 0u; i < min(frame.activeDirectionalLightCount, kMaxDirectionalLights); i++) {
        let lightAmbient = frame.directionalLightAmbients[i].w * ambientOcclusion;
        if (frame.directionalLightDirections[i].w != 0.0) {
            directionalContribution += baseColor * lightAmbient;
            continue;
        }
        let lightDir = -frame.directionalLightDirections[i].xyz;
        let halfVector = normalize(lightDir + viewDir);
        let light = frame.directionalLightColorIntensities[i].rgb * frame.directionalLightColorIntensities[i].w;
        var pcf = 1.0;
        var cascade = kNumShadowCascades;
        for (var c = 0u; c < kNumShadowCascades; c++) {
            if (viewDepth <= frame.cascadeSplits[c]) { cascade = c; break; }
        }
        if (cascade < kNumShadowCascades) {
            let layer = i * kNumShadowCascades + cascade;
            let clip = frame.shadowViewProjs[kDirShadowBase + layer] * vec4f(worldPos, 1.0);
            let ndc = clip.xyz / clip.w;
            if (ndc.z >= 0.0 && ndc.z <= 1.0) {
                pcf = pcfShadow(directionalShadows, ndc.xy * 0.5 + 0.5, layer, ndc.z - kDirectionalCompareBias * f32(cascade + 1u));
            }
        }
        let floorLight = select(kShadowOccludedFactor,frame.cloudWind.w,physicalSky());
        var shadow = mix(floorLight, 1.0, pcf);
        if (f32(i) == frame.skyParams.z && frame.cloudWind.z > 0.0) {
            shadow *= mix(1.0, cloudShadow(worldPos), frame.cloudWind.z);
        }
        var response = diffuseColor * max(dot(normal, lightDir), 0.0) + specularColor * pow(max(dot(normal, halfVector), 0.0), shininess);
        if (physicallyBased) { response = microfacetLight(baseColor, metalness, roughness, normal, viewDir, lightDir, flags); }
        // Transmitted sunlight belongs to the directional light, including
        // its shadow test. Leaf cards (32) and blades (64) are thin surfaces.
        if ((flags & 96u) != 0u) {
            let back = saturate(dot(viewDir, -lightDir));
            let wrap = saturate(0.5 - 0.5 * dot(normal, lightDir));
            let tint = select(vec3f(0.55,0.51,0.32),vec3f(0.39,0.46,0.23),(flags & 32u) != 0u);
            response += baseColor * tint * ambientOcclusion * (0.12 + wrap * 0.51 + back*back*0.32);
        }
        directionalContribution += baseColor * lightAmbient + light * response * shadow;
    }

    var spotContribution = vec3f(0.0);
    for (var i = 0u; i < min(frame.activeSpotLightCount, kMaxSpotLights); i++) {
        let lightAmbient = frame.spotLightConeAmbients[i].w * ambientOcclusion;
        if (frame.spotLightDirections[i].w != 0.0) {
            spotContribution += baseColor * lightAmbient;
            continue;
        }
        let toLight = frame.spotLightPositionRanges[i].xyz - worldPos;
        let distance = length(toLight);
        let lightDir = toLight / max(distance, 0.001);
        let range = max(frame.spotLightPositionRanges[i].w, 0.001);
        let falloff = saturate(1.0 - distance / range) * select(0.0, 1.0, frame.spotLightPositionRanges[i].w > 0.0);
        let halfVector = normalize(lightDir + viewDir);
        let cone = smoothstep(frame.spotLightConeAmbients[i].y, frame.spotLightConeAmbients[i].x, dot(-lightDir, frame.spotLightDirections[i].xyz));
        let light = frame.spotLightColorIntensities[i].rgb * frame.spotLightColorIntensities[i].w;
        let clip = frame.shadowViewProjs[i] * vec4f(worldPos, 1.0);
        let ndc = clip.xyz / clip.w;
        var pcf = 1.0;
        if (ndc.z >= 0.0 && ndc.z <= 1.0) { pcf = pcfShadow(spotShadows, ndc.xy * 0.5 + 0.5, i, ndc.z - perspectiveShadowBias(range, clip.w)); }
        var response = diffuseColor * max(dot(normal, lightDir), 0.0) + specularColor * pow(max(dot(normal, halfVector), 0.0), shininess);
        if (physicallyBased) { response = microfacetLight(baseColor, metalness, roughness, normal, viewDir, lightDir, flags); }
        spotContribution += baseColor * lightAmbient + light * response * falloff * falloff * cone * mix(kShadowOccludedFactor, 1.0, pcf);
    }

    var litColor = baseColor * ambient + pointContribution + directionalContribution + spotContribution + emissive;
    if (physicallyBased) {
        let reflection = environmentReflectance(dot(normal, viewDir), roughness,
            mix(vec3f(select(select(0.04, 0.02, (flags & (kWaterFlag | 32u)) != 0u), 0.012, (flags & 64u) != 0u)), baseColor, metalness));
        litColor += ambientOcclusion * ((vec3f(1.0) - reflection) * diffuseColor * sampleEnvironment(normal, 1.0) +
            reflection * sampleEnvironment(reflect(-viewDir, normal), roughness));
    }
    return applyAtmosphere(litColor, worldPos);
}
