module;
#include <imgui.h>
#if __has_include(<VVPPL.h>)
#include <VVPPL.h>
#endif

/** @file @brief ECS flight, cameras, cockpit instruments and delivery HUD using only VVE's public facade. */
export module Island.Game;
import std;
import VVEngine;
export import Island.Logic;
import Island.Scene;
import Island.Sound;
import Island.Map;
import Island.Airport;

export namespace island {

/** @brief One user system binds the aircraft component to VVE rendering, input, GUI and positional sound. */
struct GameSystem {
	std::filesystem::path assetRoot{}; ///< CMake's downloaded asset directory.
	int frameLimit{}; ///< Zero selects interactive, real-time play.
	int stepsPerFrame{2}; ///< Bounded runs advance this many 120 Hz physics steps per rendered frame.
	unsigned deliveryGoal{1}; ///< Number of completed jobs required by a bounded demonstration.
	bool automatic{}; ///< Fly through the same physics using the built-in pilot.
	bool muted{}; ///< Skip opening an audio device when explicitly requested.
	bool antialias{true}; ///< Four-sample coverage at the default Full HD resolution.
	int cameraMode{}; ///< Chase, cockpit, aircraft showcase or the optional airport inspection view.
	std::size_t weather{}; ///< Index into weatherNames.
	bool paused{}, quit{}, fullscreen{}; ///< Interactive session state.
	bool mapOpen{}, openMapOnStart{}; ///< Optional chart opens only on M or an explicit capture request.
	float mapZoom{1.0F}; ///< Retained map magnification.
	vve::Vec2 mapPan{}; ///< Retained map displacement in world metres.
	float commandedThrottle{}, accumulator{}; ///< Persistent engine lever and unsimulated real time.
	vve::Entity aircraft{}; ///< The ECS entity carrying the authoritative Flight component.
	vve::SceneNodeHandle aircraftNode{}; ///< Scene root of the aircraft's exterior parts.
	vve::WindowHandle window{}; ///< The example's only window.
	vve::ECS *ecs{}; ///< Engine-owned component container.
	vve::WindowSystem *windows{}; ///< Public keyboard and fullscreen controls.
	vve::RenderSystem *render{}; ///< Public Vulkan-backed renderer.
	vve::AssetSystem *assets{}; ///< Imported aircraft, airport people and service vehicles.
	Soundscape sound{}; ///< Layered recordings and per-voice mixing state.
	Flight displayed{}; ///< Interpolated render pose with the current authoritative mission state.
	Flight previousTick{}; ///< Previous physics pose for smooth rendering between fixed simulation steps.
	vve::Camera camera{}; ///< Render camera, also used as the sound listener.
	vve::Vec3 eye{0, 10, 265}; ///< Camera position following the rendered aircraft and its smoothed view offset.
	vve::Vec3 cameraOffset{0, 7, 24}; ///< Smoothed view offset; aircraft translation is followed without delay.
	std::map<std::size_t, vve::Vector<vve::RenderObjectHandle>> residentIslands{}; ///< Only nearby islands own render resources.
	vve::Vector<vve::RenderObjectHandle> water{}; ///< Fixed pool of ocean tiles following the aircraft.
	std::map<std::size_t,vve::Vector<vve::RenderSceneInstanceHandle>> airportTraffic{}; ///< Actors owned by detailed resident airports.
	std::map<std::string,vve::SceneHandle> airportModels{}; ///< Six shared Kenney models; instances never reload their geometry.
	std::size_t peakResidentIslands{}; ///< High-water mark for automated streaming verification.

	/** @brief Builds nearby scenery and the aircraft, creates its ECS component and starts the downloaded recordings. */
	template <typename TWorld> std::expected<void, vve::Error> init(TWorld &world) {
		ecs = &world.template get<vve::ECS>();
		windows = &world.template get<vve::WindowSystem>();
		render = &world.template get<vve::RenderSystem>();
		assets = &world.template get<vve::AssetSystem>();
		const auto found = windows->findWindow("main");
		if (!found) { return std::unexpected(vve::Error::invalid_handle); }
		window = found->handle();
		if (antialias) {
			if (auto result = render->setAntialiasing(vve::Antialiasing::msaa4); !result) { return result; }
		}
		if (auto result = buildEnvironment(*render, world.template get<vve::AssetSystem>(), assetRoot); !result) {
			std::cerr << "[island] scenery initialization failed\n"; return result;
		}
		if (auto result = setWeather(*render, weather); !result) { return result; }
		displayed.position = vve::math::add(islandCenter(displayed.originIsland), vve::Vec3{0, aircraftGroundHeight, 240});
		previousTick = displayed;
		eye = vve::math::add(displayed.position, vve::Vec3{0, 5, 25});
		mapOpen = openMapOnStart;
		if (auto result = updateEnvironment(*render, assetRoot, displayed.position, residentIslands, water); !result) { return result; }
		if (auto result = updateAirportActivity(*render,*assets,assetRoot,residentIslands,airportTraffic,airportModels,displayed.elapsed); !result) { return result; }
		peakResidentIslands = residentIslands.size();
		const auto node = render->createNode(render->sceneRoot());
		if (!node) { return std::unexpected(node.error()); }
		aircraftNode = *node;
		if (auto result = buildAircraft(*render, world.template get<vve::AssetSystem>(), aircraftNode, assetRoot); !result) {
			std::cerr << "[island] aircraft import failed\n"; return result;
		}
		aircraft = ecs->create();
		if (auto result = ecs->add(aircraft, displayed); !result) { return result; }
		if (auto result = sound.init(world.template get<vve::AudioSystem>(), assetRoot, muted); !result) { return result; }
		if (sound.deviceUnavailable) { std::cerr << "[island] audio output unavailable: " << world.template get<vve::AudioSystem>().lastError() << '\n'; }
		// A restrained exposure curve preserves photographed surface detail and highlights.
#if __has_include(<VVPPL.h>)
		render->setPostProcessSetup([](vvppl::PostProcessing &pp) {
			pp.addTonemap().exposure = 0.85F;
			auto &vignette = pp.addVignette();
			vignette.intensity = 0.16F;
			vignette.radius = 0.8F;
		});
#else // Engines without the Vulkan post-processing library tone-map the same exposure, without the vignette.
		if (auto result = render->setToneMapping({.op = vve::ToneMappingOperator::khronos_neutral, .exposure = 0.85F}); !result) { return result; }
#endif
		auto &gui=world.template get<vve::GuiSystem>();
		// Rasterize a larger atlas instead of magnifying the tiny default bitmap font.
		if (auto result=gui.configureFonts([] {
			ImFontConfig config{}; config.SizePixels=24.0F;
			ImGui::GetIO().Fonts->AddFontDefault(&config);
		}); !result) { return result; }
		gui.draw([this] { drawHud(); });
		std::println("[island] assignment origin={} target={} cargo=\"{}\"", displayed.originIsland, displayed.targetIsland, cargoName(displayed));
		setCamera(0.0F);
		return updateAircraft(*render, aircraftNode, displayed);
	}

	/** @brief Collects the next airport assignment after unloading, preserving aircraft position, heading and flight history. */
	bool collectNextCargo(Flight &flight) {
		if (flight.phase != Phase::delivered || (frameLimit > 0 && flight.deliveries >= deliveryGoal)) { return false; }
		if (!acceptCargo(flight, suggestedTarget(flight))) { return false; }
		commandedThrottle = accumulator = 0.0F;
		previousTick = flight;
		std::println("[island] assignment origin={} target={} cargo=\"{}\"", flight.originIsland, flight.targetIsland, cargoName(flight));
		return true;
	}

	/** @brief Advances authoritative physics at 120 Hz and presents a smooth pose shared by aircraft, camera, map and sound. */
	void advanceFlight(Flight &flight, Controls controls, float dt) {
		constexpr float tick = 1.0F / 120.0F;
		if (!std::isfinite(dt) || dt < 0.0F) { dt = 0.0F; }
		// Keep the two adjacent physics poses; frames without a tick still advance continuously between them.
		if (!paused && !mapOpen) {
			accumulator += dt;
			while (accumulator + 0.000001F >= tick) {
				previousTick = flight;
				step(flight, automatic ? autopilot(flight) : controls, tick);
				accumulator -= tick;
			}
		}
		displayed = flight;
		if (flight.phase == Phase::crashed || flight.phase == Phase::delivered) { return; }
		const float alpha = std::clamp(accumulator / tick, 0.0F, 1.0F);
		const auto interpolate = [alpha](vve::Vec3 before, vve::Vec3 after) {
			return vve::math::add(before, vve::math::scale(vve::math::subtract(after, before), alpha));
		};
		displayed.position = interpolate(previousTick.position, flight.position);
		displayed.velocity = interpolate(previousTick.velocity, flight.velocity);
		// Heading follows the shorter arc when the simulation wraps across +/-pi.
		const float turn = 2.0F * std::numbers::pi_v<float>;
		displayed.heading = std::remainder(previousTick.heading + std::remainder(flight.heading - previousTick.heading, turn) * alpha, turn);
		displayed.pitch = std::lerp(previousTick.pitch, flight.pitch, alpha);
		displayed.bank = std::lerp(previousTick.bank, flight.bank, alpha);
		displayed.throttle = std::lerp(previousTick.throttle, flight.throttle, alpha);
		displayed.elapsed = std::lerp(previousTick.elapsed, flight.elapsed, alpha);
	}

	/** @brief Reads held controls; the throttle lever remains at its setting after the key is released. */
	Controls keyboard(const vve::InputState &input, float dt) {
		const auto down = [&input](vve::Key key) { return input.isKeyDown(key) ? 1.0F : 0.0F; };
		commandedThrottle = std::clamp(commandedThrottle + dt * 0.4F * (down(vve::Key::w) - down(vve::Key::s)), 0.0F, 1.0F);
		return {.throttle = commandedThrottle, .pitch = down(vve::Key::down) - down(vve::Key::up),
			.roll = down(vve::Key::right) - down(vve::Key::left), .yaw = down(vve::Key::d) - down(vve::Key::a),
			.brake = down(vve::Key::space)};
	}

	/** @brief Advances the ECS aircraft at 120 Hz, then updates its scene hierarchy, camera and audio listener. */
	template <typename TWorld> std::expected<void, vve::Error> update(TWorld &, const vve::FrameContext &frame) {
		const auto input = windows->input();
		if (input.wasKeyPressed(vve::Key::escape)) { if (mapOpen) { mapOpen = false; } else { paused = !paused; } }
		if (input.wasKeyPressed(vve::key('m'))) { mapOpen = !mapOpen; }
		if (input.wasKeyPressed(vve::key('c'))) { cameraMode = (cameraMode + 1) % 3; }
		if (input.wasKeyPressed(vve::key('v'))) {
			weather = (weather + 1) % weatherNames.size();
			if (auto result = setWeather(*render, weather); !result) { return result; }
		}
		if (input.wasKeyPressed(vve::key('p')) && !mapOpen) { automatic = !automatic; commandedThrottle = displayed.throttle; }
		if (input.wasKeyPressed(vve::Key::f11)) {
			if (auto result = windows->setFullscreen(window, !fullscreen); !result) { return result; }
			fullscreen = !fullscreen;
		}
		auto component = ecs->get<Flight>(aircraft);
		if (!component) { return std::unexpected(component.error()); }
		if (input.wasKeyPressed(vve::key('r'))) {
			const auto origin = component->originIsland, target = component->targetIsland;
			const auto completed = component->deliveries;
			*component = Flight{};
			component->originIsland = origin; component->targetIsland = target; component->deliveries = completed;
			component->position = vve::math::add(islandCenter(origin), vve::Vec3{0, aircraftGroundHeight, 240});
			commandedThrottle = accumulator = 0.0F;
			previousTick = displayed = *component;
			paused = mapOpen = false;
			eye = vve::math::add(component->position, vve::Vec3{0, 5, 25});
			setCamera(0.0F);
		}
		// The destination airport supplies the next cargo automatically in both manual and demonstration flights.
		if (!mapOpen && !paused) { (void)collectNextCargo(*component); }
		const float dt = frameLimit > 0 ? static_cast<float>(stepsPerFrame) / 120.0F
			: std::clamp(static_cast<float>(frame.delta_time.seconds), 0.0F, 0.1F);
		const auto controls = keyboard(input, paused || mapOpen ? 0.0F : dt);
		advanceFlight(*component, controls, dt);
		if (auto result = ecs->put(aircraft, *component); !result) { return result; }
		if (auto result = updateEnvironment(*render, assetRoot, displayed.position, residentIslands, water); !result) { return result; }
		peakResidentIslands = std::max(peakResidentIslands, residentIslands.size());
		if (auto result = updateAirportActivity(*render,*assets,assetRoot,residentIslands,airportTraffic,airportModels,displayed.elapsed); !result) { return result; }
		if (auto result = updateAircraft(*render, aircraftNode, displayed); !result) { return result; }
		setCamera(dt);
		return sound.update(displayed, camera, cameraMode == 1, paused);
	}

	/** @brief Places the chase, pilot-eye or orbit camera with a common kilometre-scale clipping range. */
	void setCamera(float dt) {
		const auto ahead = forward(displayed);
		const vve::Vec3 right{std::cos(displayed.heading), 0, std::sin(displayed.heading)};
		auto target = vve::math::add(displayed.position, vve::math::scale(ahead, 35.0F));
		if (cameraMode == 1) {
			eye = vve::math::add(displayed.position, vve::Vec3{0, 1.15F, 0});
			eye = vve::math::add(eye, vve::math::scale(ahead, 0.25F));
		} else {
			const auto offset = cameraMode == 2 ? vve::math::add(vve::math::scale(right, 20.0F), vve::math::scale(ahead, -12.0F))
				: vve::math::scale(ahead, -24.0F);
			auto desired = vve::math::add(offset, vve::Vec3{0, 7, 0});
			desired.y = std::max(desired.y, terrainHeight(displayed.position.x + desired.x, displayed.position.z + desired.z)
				+ 3.0F - displayed.position.y);
			const float blend = dt <= 0 ? 1.0F : 1.0F - std::exp(-6.0F * dt);
			// Damp changes in the viewing offset, never the aircraft's translation relative to its own camera.
			cameraOffset = vve::math::add(cameraOffset, vve::math::scale(vve::math::subtract(desired, cameraOffset), blend));
			eye = vve::math::add(displayed.position, cameraOffset);
			if (cameraMode == 2) { target = displayed.position; }
		}
		// A bounded airport inspection view also makes service activity easy to capture in automated runs.
		if (cameraMode == 3) {
			const auto centre=islandCenter(displayed.originIsland);
			eye=vve::math::add(centre,{-8,runwayHeight+20,-190});
			target=vve::math::add(centre,{48,runwayHeight+1,-190});
		}
		camera = vve::Camera::lookAt(vve::Position{eye}, vve::Position{target}, {}, vve::FovY{cameraMode==3?1.05F:0.93F},
			vve::ClipPlanes{.near_plane = 0.1F, .far_plane = 10000.0F});
		render->setCamera(camera);
	}

	/** @brief Draws a readable flight panel, route, airport guidance and an optional pilot instrument panel. */
	void drawHud() {
		const auto &io = ImGui::GetIO();
		const ImVec2 screen = io.DisplaySize;
		const float uiScale = std::clamp(screen.y / 1080.0F, 0.75F, 1.5F);
		const bool compact = screen.x < 1100.0F; ///< Keep the navigation inset beside the main panel on smaller displays.
		const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_AlwaysAutoResize
			| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing;
		ImGui::SetNextWindowPos(ImVec2{20 * uiScale, 20 * uiScale});
		ImGui::SetNextWindowBgAlpha(0.85F);
		ImGui::SetNextWindowSize(ImVec2{compact ? screen.x*0.53F-24.0F : 680.0F*uiScale,0});
		ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4{0.025F, 0.055F, 0.075F, 1});
		ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2{16 * uiScale, 12 * uiScale});
		ImGui::Begin("Island Air", nullptr, flags);
		ImGui::SetWindowFontScale(uiScale);
		ImGui::TextColored(ImVec4{0.95F, 0.73F, 0.32F, 1}, "I S L A N D   A I R");
		ImGui::TextWrapped("%s -> %s", islandName(displayed.originIsland).c_str(), islandName(displayed.targetIsland).c_str());
		ImGui::Separator();
		const float speed = vve::math::length(displayed.velocity);
		ImGui::TextWrapped("AIRSPEED %3.0f kt    ALTITUDE %4.0f ft", speed * 1.94384F, std::max(0.0F, displayed.position.y) * 3.28084F);
		if (!compact) {
			ImGui::Text("THROTTLE %3.0f %%    DESTINATION %.2f km", displayed.throttle * 100.0F, remainingDistance(displayed) / 1000.0F);
			ImGui::Text("VERTICAL %+.0f ft/min   %s", displayed.velocity.y * 196.8504F, automatic ? "AUTOPILOT" : "MANUAL");
			ImGui::Text("CARGO: %s   |   %s", cargoName(displayed).data(), phaseName(displayed.phase).data());
			ImGui::Text("DELIVERIES %u   |   M: route map   |   %zu islands", displayed.deliveries, islandCount);
			ImGui::Text("WEATHER %s   |   V: change", weatherNames[weather].data());
		} else { ImGui::TextWrapped("%s | %s | M: map", automatic ? "AUTOPILOT" : "MANUAL", phaseName(displayed.phase).data()); }
		ImGui::End();
		// The destination marker identifies a real apron; flying through it never awards a delivery.
		ImGui::SetNextWindowPos(ImVec2{20 * uiScale, screen.y - 16 * uiScale},ImGuiCond_Always,ImVec2{0,1});
		ImGui::SetNextWindowSize(ImVec2{std::min(screen.x-40*uiScale,1280*uiScale),0});
		ImGui::SetNextWindowBgAlpha(0.8F);
		ImGui::Begin("Flight controls", nullptr, flags);
		ImGui::SetWindowFontScale(uiScale);
		ImGui::TextWrapped("W/S throttle | Arrows pitch / bank | A/D rudder | Space brakes");
		ImGui::TextWrapped("M map | C camera | V weather | P autopilot | R retry | Esc pause | F11 fullscreen");
		ImGui::TextWrapped("%s",displayed.phase == Phase::delivered ? "DELIVERY COMPLETE - the airport will supply your next assignment."
			: displayed.phase == Phase::crashed ? "AIRCRAFT LOST - press R to restart."
			: displayed.phase == Phase::ready ? "CARGO ABOARD - follow the gold direction arrow to your assigned island."
			: displayed.grounded ? "Taxi into the marked unloading area and hold still for two seconds."
			: "Follow the gold arrow. Land at your assigned island, taxi to the yellow unloading area and stop.");
		ImGui::End();
		if (cameraMode == 1) {
			ImGui::SetNextWindowPos(ImVec2{screen.x * 0.5F, screen.y - (compact?190.0F:170.0F) * uiScale}, ImGuiCond_Always, ImVec2{0.5F, 1});
			ImGui::SetNextWindowBgAlpha(0.95F);
			ImGui::Begin("Cockpit instruments", nullptr, flags);
			ImGui::SetWindowFontScale(uiScale);
			ImGui::Text("     IAS            ALT            VSI            HDG");
			ImGui::Text("    %03.0f kt       %04.0f ft       %+05.0f         %03.0f deg", speed * 1.94384F,
				displayed.position.y * 3.28084F, displayed.velocity.y * 196.8504F,
				std::fmod(displayed.heading * 180.0F / std::numbers::pi_v<float> + 360.0F, 360.0F));
			ImGui::End();
		}
		if (paused) {
			ImGui::SetNextWindowPos(ImVec2{screen.x * 0.5F, screen.y * 0.5F}, ImGuiCond_Always, ImVec2{0.5F, 0.5F});
			ImGui::Begin("Paused", nullptr, flags);
			ImGui::SetWindowFontScale(uiScale);
			ImGui::TextUnformatted("FLIGHT PAUSED");
			if (ImGui::Button("Resume flight")) { paused = false; }
			ImGui::SameLine();
			if (ImGui::Button("Quit")) { quit = true; }
			ImGui::SliderFloat("Sound", &sound.volume, 0.0F, 1.0F);
			ImGui::End();
		}
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();
		if (!mapOpen) { drawNavigation(displayed); }
		if (mapOpen) { drawMap(displayed, mapOpen, mapZoom, mapPan); }
	}
};

} // namespace island
