/** @file @brief CPU regressions for driving, road grip and every selectable Ring Racer course. */
import std;
import Racer.Rules;
import Racer.Courses;

namespace {
using namespace racer;
int failures{}; ///< Every failed check is reported before returning a nonzero exit code.

/// @brief Emits small machine-readable measurements beside each independent assertion.
void check(std::string_view name, bool passed, std::string_view detail) {
    std::println("[RacerDrivingTests] {} {} {}", passed ? "PASS" : "FAIL", name, detail);
    failures += !passed;
}

/// @brief A finite complete physical state, including rotational momentum.
bool finite(const Vehicle &car) {
    return std::isfinite(car.position.x) && std::isfinite(car.position.y) && std::isfinite(car.velocity.x)
        && std::isfinite(car.velocity.y) && std::isfinite(car.heading) && std::isfinite(car.yawRate)
        && std::isfinite(car.steer) && std::isfinite(car.slip) && std::isfinite(car.wheelAngle);
}

/// @brief The same eight-second input sequence at an independently chosen caller step.
Vehicle driveSequence(float dt, float direction = 1.0F) {
    Vehicle car{};
    for (int step{}; step < static_cast<int>(std::lround(8.0F / dt)); ++step) {
        const float time = static_cast<float>(step) * dt;
        const Controls input{.throttle = time < 5.0F ? .75F : 0.0F, .brake = time >= 6.0F ? .6F : 0.0F,
            .steer = direction * (time >= 2.0F && time < 5.0F ? .25F : 0.0F)};
        stepVehicle(car, input, VehicleParams{}, dt);
    }
    return car;
}

/// @brief Distance and elapsed time to brake from 30 m/s to walking speed on one road condition.
std::pair<float, float> stopping(float grip) {
    Vehicle car{.velocity = {30, 0}};
    VehicleParams params{.surfaceGrip = grip};
    constexpr float dt{1.0F / 120.0F};
    float time{};
    while (car.forwardSpeed() > .5F && time < 20.0F) {
        stepVehicle(car, Controls{.brake = 1}, params, dt);
        time += dt;
    }
    return {car.position.x, time};
}

/// @brief True only when both straight-segment interiors cross.
bool crosses(Vec2f a, Vec2f b, Vec2f c, Vec2f d) {
    return cross(b-a, c-a) * cross(b-a, d-a) < -1.0e-5F
        && cross(d-c, a-c) * cross(d-c, b-c) < -1.0e-5F;
}

/// @brief Samples a centred course at equal arc distances, removing uniform scale and translation.
std::array<Vec2f, 64> shape(const Track &track) {
    std::array<Vec2f, 64> points{};
    Vec2f centre{};
    for (std::size_t i{}; i < points.size(); ++i) {
        points[i] = track.at(track.length() * static_cast<float>(i) / points.size()).position;
        centre = centre + points[i] * (1.0F / points.size());
    }
    float squared{};
    for (auto &point : points) { point = point - centre; squared += dot(point, point) / points.size(); }
    for (auto &point : points) { point = point * (1.0F / std::sqrt(squared)); }
    return points;
}

/// @brief Smallest shape error under every cyclic start offset and the best planar rotation.
float shapeDifference(const std::array<Vec2f, 64> &a, const std::array<Vec2f, 64> &b) {
    float best{2};
    for (std::size_t offset{}; offset < a.size(); ++offset) {
        float real{}, imaginary{};
        for (std::size_t i{}; i < a.size(); ++i) {
            real += dot(a[i], b[(i+offset)%b.size()]) / a.size();
            imaginary += cross(a[i], b[(i+offset)%b.size()]) / a.size();
        }
        best = std::min(best, std::max(0.0F, 2.0F - 2.0F * std::hypot(real, imaginary)));
    }
    return best;
}

/// @brief Human drivers must retain steering under full throttle, even when wet-road adhesion limits acceleration.
void checkPoweredCorner(Weather weather) {
    constexpr float dt{1.0F/120.0F};
    const VehicleParams params{.rolling = 0, .drag = 0, .surfaceGrip = weatherGrip(weather)};
    Vehicle turning{.velocity = {18,0}}, straight = turning;
    float maximumAcceleration{}, maximumEnergyExcess{};
    bool valid{true};
    for (int step{}; step < 600; ++step) {
        const auto velocity = turning.velocity;
        stepVehicle(turning, Controls{.throttle = 1, .steer = .35F}, params, dt);
        stepVehicle(straight, Controls{.throttle = 1}, params, dt);
        valid = valid && finite(turning) && finite(straight);
        maximumAcceleration = std::max(maximumAcceleration, length(turning.velocity-velocity)/dt);
        // Rotation counts as kinetic energy too; steering cannot supply free energy beyond the straight acceleration control.
        const float turningEnergy = dot(turning.velocity,turning.velocity) + params.yawInertia*turning.yawRate*turning.yawRate;
        maximumEnergyExcess = std::max(maximumEnergyExcess, turningEnergy-dot(straight.velocity,straight.velocity));
    }
    check(std::format("powered_corner_{}", weatherNames[static_cast<std::size_t>(weather)]),
        valid && turning.position.y > .5F && turning.heading > .05F && maximumEnergyExcess < .5F
        && maximumAcceleration <= params.grip*params.surfaceGrip+.15F,
        std::format("lateral_m={:.3f} heading={:.3f} yaw_rate={:.3f} speed={:.3f} straight_speed={:.3f} acceleration={:.3f} budget={:.3f} energy_excess={:.4f}",
            turning.position.y, turning.heading, turning.yawRate, length(turning.velocity), length(straight.velocity),
            maximumAcceleration, params.grip*params.surfaceGrip, maximumEnergyExcess));
}

/// @brief Body travel angle distinguishes a real sideways drift from ordinary aligned driving.
float bodySlip(const Vehicle &car) {
    return std::atan2(dot(car.velocity,rightOf(headingVector(car.heading))),car.forwardSpeed());
}

/// @brief Mirrored 25/30-degree slides retain forward speed and angular momentum from an earlier bend.
Vehicle driftSeed(float degrees,float side) {
    Vehicle car{.velocity={20,-side*20.F*std::tan(degrees*std::numbers::pi_v<float>/180.F)},
        .yawRate=side*.9F,.steer=side*.16F};
    return car;
}

/// @brief A short handbrake application generates the drift through actual tyre forces instead of assigning slip.
Vehicle initiateDrift(float side,const VehicleParams &params,float dt) {
    Vehicle car{.velocity={20,0}};
    for(int step{};step<static_cast<int>(std::lround(.6F/dt));++step) {
        stepVehicle(car,Controls{.throttle=.2F,.steer=side*.9F,.handbrake=true},params,dt);
    }
    return car;
}

/// @brief Fixed steering, or a simple observable driver response that releases countersteer as the slide settles.
/// Returns final car, peak world acceleration, peak body slip and validity; no hidden heading corrections are made.
std::tuple<Vehicle,float,float,bool> recoverDrift(Vehicle car,const VehicleParams &params,float dt,float duration,
    std::optional<float> steering=std::nullopt) {
    float maximumAcceleration{},maximumSlip{};
    bool valid{true};
    for(int step{};step<static_cast<int>(std::lround(duration/dt));++step) {
        const auto velocity=car.velocity;
        const float beta=bodySlip(car);
        const float command=steering.value_or(std::clamp((beta-.12F*car.yawRate)/.35F,-1.F,1.F));
        stepVehicle(car,Controls{.throttle=.15F,.steer=command},params,dt);
        maximumAcceleration=std::max(maximumAcceleration,length(car.velocity-velocity)/dt);
        maximumSlip=std::max(maximumSlip,std::abs(beta));
        valid=valid && finite(car) && std::abs(car.steer)<=params.maxSteer+.0001F;
    }
    return {car,maximumAcceleration,maximumSlip,valid};
}

/// @brief Countersteer must change yaw while substantial slip and driving speed remain, in both directions.
void checkDriftSteering() {
    constexpr float dt{1.F/120.F};
    const VehicleParams params{};
    for(const float angle:{25.F,30.F}) {
        for(const float side:{1.F,-1.F}) {
            const auto seed=driftSeed(angle,side);
            const auto [counter,ca,cs,cv]=recoverDrift(seed,params,dt,.35F,-side);
            const auto [neutral,na,ns,nv]=recoverDrift(seed,params,dt,.35F,0.F);
            const auto [wrong,wa,ws,wv]=recoverDrift(seed,params,dt,.35F,side);
            const auto name=std::format("drift_countersteer_{}_{}",angle,side);
            check(name,cv && nv && wv && counter.forwardSpeed()>10 && cs>.3F
                && side*counter.yawRate<std::min(side*neutral.yawRate,side*wrong.yawRate)-.15F
                && side*counter.heading<side*neutral.heading-.015F,
                std::format("initial_slip={:.3f} initial_yaw={:.3f} counter_yaw={:.3f} neutral_yaw={:.3f} wrong_yaw={:.3f} heading={:.3f} speed={:.3f}",
                    bodySlip(seed),seed.yawRate,counter.yawRate,neutral.yawRate,wrong.yawRate,counter.heading,counter.forwardSpeed()));
            // Removing resistance isolates tyre acceleration. Extra countersteer lock still obeys the same force budget.
            const VehicleParams isolated{.rolling=0,.drag=0};
            const auto [limited,acceleration,slip,valid]=recoverDrift(seed,isolated,dt,.6F);
            check(std::format("drift_force_budget_{}_{}",angle,side),valid && acceleration<=isolated.grip+.15F,
                std::format("acceleration={:.4f} grip={:.3f} peak_slip={:.3f}",acceleration,isolated.grip,slip));
            // Steering cannot manufacture a yaw response on a completely frictionless road.
            const VehicleParams frictionless{.rolling=0,.drag=0,.surfaceGrip=0};
            const auto [freeCounter,fa,fs,fv]=recoverDrift(seed,frictionless,dt,.35F,-side);
            const auto [freeWrong,ga,gs,gv]=recoverDrift(seed,frictionless,dt,.35F,side);
            check(std::format("drift_no_grip_{}_{}",angle,side),fv && gv && length(freeCounter.velocity-seed.velocity)<.0001F
                && length(freeCounter.position-freeWrong.position)<.0001F && std::abs(freeCounter.heading-freeWrong.heading)<.0001F
                && std::abs(freeCounter.yawRate-seed.yawRate)<.0001F,
                std::format("counter_yaw={:.4f} wrong_yaw={:.4f} velocity_change={:.6f}",freeCounter.yawRate,freeWrong.yawRate,length(freeCounter.velocity-seed.velocity)));
        }
    }
    for(const auto weather:{Weather::clear,Weather::rain}) {
        const VehicleParams road{.surfaceGrip=weatherGrip(weather)};
        for(const float side:{1.F,-1.F}) {
            const auto seed=initiateDrift(side,road,dt);
            const float duration=weather==Weather::rain ? 3.F : 2.F; // Lower adhesion naturally needs more recovery time.
            const auto [recovered,acceleration,peakSlip,valid]=recoverDrift(seed,road,dt,duration);
            check(std::format("handbrake_recovery_{}_{}",weatherNames[static_cast<std::size_t>(weather)],side),
                valid && seed.forwardSpeed()>10 && std::abs(bodySlip(seed))>.15F && seed.slip>2.5F && peakSlip>.2F
                && std::abs(bodySlip(recovered))<.15F && std::abs(recovered.yawRate)<.25F
                && recovered.forwardSpeed()>=.75F*seed.forwardSpeed(),
                std::format("initial_speed={:.3f} initial_beta={:.3f} initial_slip={:.3f} peak_beta={:.3f} final_speed={:.3f} final_beta={:.3f} final_yaw={:.3f} seconds={}",
                    seed.forwardSpeed(),bodySlip(seed),seed.slip,peakSlip,recovered.forwardSpeed(),bodySlip(recovered),recovered.yawRate,duration));
            for(const float frameStep:{1.F/60.F,1.F/240.F}) {
                const auto otherSeed=initiateDrift(side,road,frameStep);
                const auto [other,otherAcceleration,otherSlip,otherValid]=recoverDrift(otherSeed,road,frameStep,duration);
                check(std::format("drift_frame_step_{}_{}_{}",weatherNames[static_cast<std::size_t>(weather)],side,frameStep),
                    otherValid && length(other.position-recovered.position)<.35F && std::abs(other.heading-recovered.heading)<.04F
                    && std::abs(other.forwardSpeed()-recovered.forwardSpeed())<.2F,
                    std::format("position_error={:.4f} heading_error={:.4f} speed_error={:.4f}",length(other.position-recovered.position),
                        std::abs(other.heading-recovered.heading),std::abs(other.forwardSpeed()-recovered.forwardSpeed())));
            }
        }
    }
}

/// @brief Real AI driving must traverse every checkpoint and complete a lap in each weather condition.
void checkLap(const Course &course, Weather weather) {
    const auto track = Track::build(course.control);
    auto cars = startGrid(track, 1, 2026U);
    VehicleParams params{.surfaceGrip = weatherGrip(weather)};
    std::array<Controls, 1> controls{};
    constexpr float dt{1.0F / 120.0F};
    float time{}, minimumClearance{1000}, maximumPostDepth{};
    bool valid{true};
    while (!cars.front().progress.finished && time < 180.0F && valid) {
        controls.front() = driveAi(cars.front().vehicle, cars.front().ai, track, params);
        stepRace(cars, controls, track, params, time, 1, dt);
        time += dt;
        const auto &car = cars.front().vehicle;
        valid = finite(car);
        minimumClearance = std::min(minimumClearance, wallClearance(car, track));
        for (const auto &post : track.posts()) {
            if (const auto contact = overlap(car.box(), post)) { maximumPostDepth = std::max(maximumPostDepth, contact->depth); }
        }
    }
    check(std::format("lap_{}_{}", course.id, weatherNames[static_cast<std::size_t>(weather)]),
        valid && cars.front().progress.finished && minimumClearance >= -.015F && maximumPostDepth <= .015F,
        std::format("seconds={:.2f} laps={} next_checkpoint={} wall_clearance={:.4f} post_depth={:.4f} finite={}",
            time, cars.front().progress.completedLaps, cars.front().progress.nextCheckpoint, minimumClearance, maximumPostDepth, valid));
}
} // namespace

/// @brief Runs physical invariants, weather comparisons, catalogue geometry and all course/weather laps.
int main() {
    constexpr float dt{1.0F / 120.0F};
    const VehicleParams params{};
    Vehicle frozen{.position = {3,4}, .velocity = {15,2}, .heading = .3F, .steer = .2F,
        .wheelAngle = 1, .slip = 2, .impact = 5};
    frozen.yawRate = .5F;
    const auto before = frozen;
    stepVehicle(frozen, Controls{.throttle = 1, .brake = 1, .steer = 1, .handbrake = true}, params, 0);
    check("zero_dt", length(frozen.position-before.position) == 0 && length(frozen.velocity-before.velocity) == 0
        && frozen.heading == before.heading && frozen.yawRate == before.yawRate && frozen.steer == before.steer
        && frozen.wheelAngle == before.wheelAngle && frozen.impact == before.impact && frozen.slip == before.slip
        && frozen.offTrack == before.offTrack && frozen.braking == before.braking,
        std::format("heading={} yaw_rate={} impact={}", frozen.heading, frozen.yawRate, frozen.impact));

    Vehicle stationary{};
    for (int step{}; step < 240; ++step) { stepVehicle(stationary, Controls{.steer = 1}, params, dt); }
    check("stationary_steering", length(stationary.position) < 1.0e-6F && std::abs(stationary.heading) < 1.0e-6F
        && std::abs(stationary.yawRate) < 1.0e-6F, std::format("heading={} yaw_rate={}", stationary.heading, stationary.yawRate));

    Vehicle parked{};
    for (int step{}; step < 240; ++step) { stepVehicle(parked, Controls{.steer = 1, .handbrake = true}, params, dt); }
    check("parked_handbrake", length(parked.position) < 1.0e-6F && length(parked.velocity) < 1.0e-6F
        && std::abs(parked.heading) < 1.0e-6F, std::format("distance={} speed={}", length(parked.position), length(parked.velocity)));

    Vehicle reverse{};
    float fastestReverse{};
    for (int step{}; step < 1200; ++step) {
        stepVehicle(reverse, Controls{.brake = 1}, params, dt);
        fastestReverse = std::min(fastestReverse, reverse.forwardSpeed());
    }
    check("reverse_limit", fastestReverse >= -params.maxReverse-.04F && reverse.forwardSpeed() < -params.maxReverse+.6F,
        std::format("fastest={} final={} limit={}", fastestReverse, reverse.forwardSpeed(), params.maxReverse));

    const auto normal = driveSequence(dt), mirrored = driveSequence(dt, -1);
    check("steering_symmetry", std::abs(normal.position.x-mirrored.position.x) < .001F
        && std::abs(normal.position.y+mirrored.position.y) < .001F && std::abs(normal.heading+mirrored.heading) < .001F,
        std::format("right={:.3f},{:.3f} left={:.3f},{:.3f}", normal.position.x, normal.position.y, mirrored.position.x, mirrored.position.y));
    for (const float callerStep : {1.0F/60.0F, 1.0F/240.0F}) {
        const auto other = driveSequence(callerStep);
        const float positionError = length(other.position-normal.position), headingError = std::abs(other.heading-normal.heading);
        check(std::format("caller_step_{}", callerStep), finite(other) && positionError < .35F && headingError < .025F,
            std::format("position_error={:.4f} heading_error={:.5f}", positionError, headingError));
    }

    Vehicle frictionless{.velocity = {25,0}};
    const VehicleParams noGrip{.surfaceGrip = 0};
    for (int step{}; step < 120; ++step) { stepVehicle(frictionless, Controls{.steer = 1}, noGrip, dt); }
    check("no_grip_no_turn", std::abs(frictionless.velocity.y) < .001F && std::abs(frictionless.heading) < .001F,
        std::format("vy={} heading={}", frictionless.velocity.y, frictionless.heading));

    Vehicle corner{.velocity = {30,0}};
    VehicleParams coast{.rolling = 0, .drag = 0, .surfaceGrip = .72F};
    float maximumAcceleration{};
    for (int step{}; step < 240; ++step) {
        const auto velocity = corner.velocity;
        stepVehicle(corner, Controls{.steer = 1}, coast, dt);
        maximumAcceleration = std::max(maximumAcceleration, length(corner.velocity-velocity)/dt);
    }
    check("tyre_force_budget", finite(corner) && maximumAcceleration <= coast.grip*coast.surfaceGrip+.1F,
        std::format("acceleration={} grip_budget={} slip={}", maximumAcceleration, coast.grip*coast.surfaceGrip, corner.slip));

    Vehicle gripped{.velocity = {18,0}}, sliding = gripped;
    float normalSlip{}, handbrakeSlip{};
    for (int step{}; step < 180; ++step) {
        stepVehicle(gripped, Controls{.steer = .3F}, params, dt);
        stepVehicle(sliding, Controls{.steer = .3F, .handbrake = true}, params, dt);
        normalSlip = std::max(normalSlip, gripped.slip);
        handbrakeSlip = std::max(handbrakeSlip, sliding.slip);
    }
    check("handbrake_rear_slide", finite(sliding) && handbrakeSlip > normalSlip+.15F,
        std::format("coast_slip={} handbrake_slip={} coast_yaw={} handbrake_yaw={}", normalSlip, handbrakeSlip, gripped.yawRate, sliding.yawRate));

    const auto dry = stopping(weatherGrip(Weather::clear)), wet = stopping(weatherGrip(Weather::rain)), snow = stopping(weatherGrip(Weather::snow));
    check("weather_braking", wet.first > dry.first*1.2F && snow.first > wet.first*1.4F
        && dry.second < wet.second && wet.second < snow.second && snow.second < 20,
        std::format("dry_m={:.2f} rain_m={:.2f} snow_m={:.2f} dry_s={:.2f} rain_s={:.2f} snow_s={:.2f}",
            dry.first, wet.first, snow.first, dry.second, wet.second, snow.second));
    for (const auto weather : {Weather::clear, Weather::overcast, Weather::rain, Weather::storm, Weather::snow}) { checkPoweredCorner(weather); }
    checkDriftSteering();

    const auto &catalogue = courses();
    check("course_count", catalogue.size() == 11, std::format("courses={}", catalogue.size()));
    check("invalid_course", !courseIndex("-1") && !courseIndex("11") && !courseIndex("not-a-course"), "out-of-range and unknown IDs rejected");
    std::vector<std::array<Vec2f,64>> shapes{};
    for (std::size_t courseNumber{}; courseNumber < catalogue.size(); ++courseNumber) {
        const auto &course = catalogue[courseNumber];
        const auto track = Track::build(course.control);
        const auto &samples = track.samples();
        const auto byId = courseIndex(course.id), byNumber = courseIndex(std::to_string(courseNumber));
        check(std::format("course_id_{}", course.id), !course.name.empty() && byId && *byId == courseNumber && byNumber && *byNumber == courseNumber,
            std::format("number={} name={}", courseNumber, course.name));
        bool valid = samples.size() >= 100 && track.length() > 350 && track.length() < 2000;
        bool crossing{};
        float separation{10000}, maximumCurvature{};
        for (std::size_t a{}; a < samples.size(); ++a) {
            maximumCurvature = std::max(maximumCurvature, std::abs(samples[a].curvature));
            valid = valid && std::isfinite(samples[a].position.x) && std::isfinite(samples[a].position.y)
                && std::abs(length(samples[a].tangent)-1) < .002F;
            for (std::size_t b{a+1}; b < samples.size(); ++b) {
                const float arc = std::abs(track.delta(samples[a].distance, samples[b].distance));
                if (arc < 50) { continue; } // Nearby points of one ordinary bend share the same road ribbon.
                separation = std::min(separation, length(samples[b].position-samples[a].position));
                crossing = crossing || crosses(samples[a].position, samples[(a+1)%samples.size()].position,
                    samples[b].position, samples[(b+1)%samples.size()].position);
            }
        }
        check(std::format("course_geometry_{}", course.id), valid && !crossing && separation > 2*Track::wallOffset+.5F
            && maximumCurvature*Track::wallOffset < 1.0F && length(samples.back().position-samples.front().position) < 3,
            std::format("length={:.2f} separation={:.2f} max_curvature={:.4f} crossing={}", track.length(), separation, maximumCurvature, crossing));
        const auto outline = shape(track);
        for (std::size_t previous{}; previous < shapes.size(); ++previous) {
            const float difference = shapeDifference(outline, shapes[previous]);
            check(std::format("distinct_{}_{}", catalogue[previous].id, course.id), difference > .0001F,
                std::format("normalised_shape_error={:.6f}", difference));
        }
        shapes.push_back(outline);
        for (const auto weather : {Weather::clear, Weather::overcast, Weather::rain, Weather::storm, Weather::snow}) { checkLap(course, weather); }
    }
    std::println("[RacerDrivingTests] failures={}", failures);
    return failures ? 1 : 0;
}
