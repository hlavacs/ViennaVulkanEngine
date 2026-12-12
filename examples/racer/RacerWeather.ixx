/** @file @brief Portable weather: facade sky settings and small batched precipitation meshes. */
export module Racer.Weather;
import std;
import VVEngine;
import Racer.Courses;

export namespace racer {
/// @brief Shared facade sky settings: animated clouds and haze; night uses the existing moon panorama.
[[nodiscard]] vve::SkySettings weatherSky(Weather weather, bool night) {
    const auto index=static_cast<std::size_t>(weather);
    constexpr std::array coverage{.24F,.78F,.90F,.98F,.92F};
    constexpr std::array haze{1.F,3.F,5.F,8.F,7.F};
    return {.enabled=!night, .intensity=weather == Weather::storm ? .62F : 1.F,
        .haze=haze[index], .sun_size=1.5F, .cloud_coverage=coverage[index],
        .cloud_base=weather == Weather::storm ? 380.F : 800.F, .cloud_thickness=1500.F,
        .cloud_density=weather == Weather::storm ? 1.8F : 1.F,
        .wind=weather == Weather::storm ? vve::Vec2{22,9} : vve::Vec2{7,2}};
}

/// @brief Builds eight small particle batches instead of hundreds of individually updated render objects.
[[nodiscard]] auto makePrecipitation(vve::RenderSystem &render, Weather weather)
    -> std::expected<std::vector<vve::RenderObjectHandle>, vve::Error> {
    std::vector<vve::RenderObjectHandle> result;
    if (weather == Weather::clear || weather == Weather::overcast) { return result; }
    const bool snow = weather == Weather::snow;
    std::mt19937 random{8271U};
    std::uniform_real_distribution<float> unit{0.F,1.F};
    for (int group{}; group < 8; ++group) {
        vve::MeshDescriptor mesh{.color = {.value = snow ? vve::Vec3{.93F,.96F,1.F} : vve::Vec3{.48F,.66F,.81F}}};
        for (int particle{}; particle < (snow ? 20 : 48); ++particle) {
            const vve::Vec3 p{(unit(random)-.5F)*36.F, unit(random)*18.F, (unit(random)-.5F)*36.F};
            const float radius = snow ? .055F+.045F*unit(random) : .014F;
            const float length = snow ? radius*2.F : .55F+.7F*unit(random);
            for (const bool across : {false,true}) {
                const auto base = static_cast<std::uint32_t>(mesh.positions.size());
                for (const auto [side,top] : std::array<std::pair<float,float>,4>{{{-1,0},{1,0},{1,1},{-1,1}}}) {
                    mesh.positions.push_back({p.x+(across ? 0.F : side*radius)+(weather == Weather::storm ? top*.5F : 0.F),
                        p.y+top*length,p.z+(across ? side*radius : 0.F)});
                    mesh.normals.push_back({0,0,1});
                }
                // Both faces are explicit: no implementation-specific material flag is needed.
                for (const auto index : {0U,1U,2U,0U,2U,3U,2U,1U,0U,3U,2U,0U}) { mesh.indices.push_back(base+index); }
            }
        }
        const auto object = render.addMesh(std::move(mesh));
        if (!object) { return std::unexpected(object.error()); }
        if (const auto unlit = render.setObjectUnlit(*object,true); !unlit) { return std::unexpected(unlit.error()); }
        (void)render.setObjectCastsShadow(*object,false);
        result.push_back(*object);
    }
    return result;
}

/// @brief Wraps staggered batches through a camera-centred volume; snow falls slowly and drifts sideways.
void animatePrecipitation(vve::RenderSystem &render, std::span<const vve::RenderObjectHandle> groups, Weather weather, vve::Vec3 eye, float time) {
    const bool snow = weather == Weather::snow;
    for (std::size_t index{}; index < groups.size(); ++index) {
        const float phase = time*(snow ? 1.8F : 17.F)+2.25F*static_cast<float>(index);
        vve::Transform transform{.translation = {.value = {eye.x+(snow ? std::sin(time*.8F+index)*1.3F : 0.F),
            eye.y-3.F-std::fmod(phase,18.F),eye.z}}};
        (void)render.setObjectTransform(groups[index],transform);
    }
}
} // namespace racer
