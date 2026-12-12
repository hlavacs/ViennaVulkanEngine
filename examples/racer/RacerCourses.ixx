/** @file @brief Named circuits and road conditions, shared by the game and renderer-independent tests. */
export module Racer.Courses;
import std;
export import Racer.Logic;

export namespace racer {
/// @brief Weather changes tyre adhesion as well as the sky and precipitation.
enum class Weather { clear, overcast, rain, storm, snow };
/// @brief Scenery families around a circuit.
enum class Landscape { countryside, forest, coast, desert, alpine, harbor };
inline constexpr std::array weatherNames{"clear", "overcast", "rain", "storm", "snow"}; ///< CLI spellings and menu labels.
/// @brief One authored layout; points describe a closed road rather than a scaled copy of another circuit.
struct Course {
    std::string_view id, name; ///< Stable CLI identifier and readable menu name.
    Landscape landscape{}; ///< Surrounding landscape.
    std::vector<Vec2f> control{}; ///< Catmull-Rom centre-line control points, in metres.
};

/// @brief Original Ring Circuit and ten additional layouts with different corner sequences and landmarks.
[[nodiscard]] const std::array<Course, 11> &courses() {
    static const std::array<Course, 11> catalog{{
        {"ring", "Ring Circuit", Landscape::countryside, ringCircuit()},
        {"pine", "Pinewood Chase", Landscape::forest,
            {{0,-100},{65,-100},{125,-65},{142,-5},{110,55},{65,55},{25,110},{-35,115},{-110,80},{-135,15},{-100,-40},{-65,-100}}},
        {"coast", "Azure Coast", Landscape::coast,
            {{0,-100},{80,-100},{145,-65},{160,5},{115,70},{40,100},{-35,85},{-125,105},{-160,35},{-125,-40},{-65,-100}}},
        {"mesa", "Red Mesa", Landscape::desert,
            {{0,-100},{85,-100},{155,-65},{160,10},{105,35},{95,110},{20,145},{-60,120},{-105,65},{-145,0},{-110,-65},{-65,-100}}},
        {"alpine", "Alpine Crown", Landscape::alpine,
            {{0,-110},{65,-110},{115,-70},{145,-15},{100,30},{130,95},{60,140},{-5,95},{-85,125},{-145,60},{-120,-20},{-65,-110}}},
        {"harbor", "Harbor Grand Prix", Landscape::harbor,
            {{0,-100},{90,-100},{155,-60},{155,50},{105,100},{30,100},{-15,50},{-75,80},{-150,45},{-150,-40},{-80,-100}}},
        {"orchard", "Orchard Run", Landscape::countryside,
            {{0,-100},{65,-100},{120,-50},{105,10},{130,75},{65,120},{0,100},{-65,125},{-130,70},{-125,0},{-90,-65},{-65,-100}}},
        {"lake", "Silver Lake", Landscape::coast,
            {{0,-115},{90,-115},{155,-65},{175,10},{140,90},{65,140},{-15,155},{-105,110},{-170,40},{-155,-40},{-80,-115}}},
        {"canyon", "Canyon Sweep", Landscape::desert,
            {{0,-105},{75,-105},{145,-65},{150,10},{90,65},{25,40},{-10,110},{-85,130},{-145,70},{-155,-5},{-100,-65},{-65,-105}}},
        {"village", "Village Circuit", Landscape::countryside,
            {{0,-100},{65,-100},{120,-65},{135,5},{85,60},{30,40},{-25,95},{-100,90},{-145,30},{-105,-25},{-65,-100}}},
        {"summit", "Summit Endurance", Landscape::alpine,
            {{0,-120},{85,-120},{155,-80},{180,-5},{130,65},{60,90},{25,160},{-65,170},{-135,110},{-170,25},{-145,-55},{-70,-120}}}
    }};
    return catalog;
}

/// @brief Resolves a stable course id or a zero-based numeric selection; invalid input is rejected by the caller.
[[nodiscard]] std::optional<std::size_t> courseIndex(std::string_view text) {
    std::size_t index{};
    const auto number = std::from_chars(text.data(), text.data()+text.size(), index);
    if (number.ec == std::errc{} && number.ptr == text.data()+text.size() && index < courses().size()) { return index; }
    const auto found = std::ranges::find(courses(), text, &Course::id);
    return found == courses().end() ? std::nullopt : std::optional{static_cast<std::size_t>(found-courses().begin())};
}

/// @brief Relative adhesion used by both human cars and the AI's braking/cornering forecast.
[[nodiscard]] constexpr float weatherGrip(Weather weather) {
    constexpr std::array values{1.F, .94F, .72F, .55F, .38F};
    return values[static_cast<std::size_t>(weather)];
}
} // namespace racer
