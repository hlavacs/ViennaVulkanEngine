module;
#if __has_include(<VVPPL.h>)
#include <VVPPL.h>
#else
namespace vvppl { class PostProcessing; } // Vulkan post-processing; implementations without vvppl ignore its setup.
#endif

export module VVEngine:RenderSystem;
import std;
import :Implementation;
import VVEngine.Error;
import VVEngine.Types;

/**
	* @file
	* @brief Public render-system facade backed by the selected engine implementation.
	*/
export namespace vve {

	template <typename... TSystems> class Engine;

	class RenderSystem {
	public:
		RenderSystem(const RenderSystem &) = default;
		RenderSystem(RenderSystem &&) noexcept = default;
		RenderSystem &operator=(const RenderSystem &) = delete;
		RenderSystem &operator=(RenderSystem &&) noexcept = delete;

		/// @brief Clears the active CPU scene.
		inline auto clearScene() -> void { impl_.clearScene(); }
		/// @brief Loads the standard three-cube sample scene through facade authoring calls.
		[[nodiscard]] inline auto loadSampleScene() -> std::expected<void, Error> {
			clearScene();
			const auto minimum = Vec3{-0.5F, -0.5F, -0.5F};
			const auto maximum = Vec3{0.5F, 0.5F, 0.5F};
			const auto cube_color = LinearColor{.value = Vec3{0.55F, 0.55F, 0.55F}};
			if (auto result = addCuboid(minimum, maximum, cube_color); !result) { return std::unexpected(result.error()); }
			if (auto result = addCuboid(minimum, maximum, cube_color,
													Transform{.translation = Position{.value = Vec3{-1.5F, 0.0F, 0.0F}}});
				 !result) {
				return std::unexpected(result.error());
			}
			if (auto result = addCuboid(minimum, maximum, cube_color,
													Transform{.translation = Position{.value = Vec3{1.5F, 0.0F, 0.0F}}});
				 !result) {
				return std::unexpected(result.error());
			}
			setPointLight(Position{.value = Vec3{2.0F, 3.5F, -2.0F}},
								LinearColor{.value = Vec3{1.0F, 0.96F, 0.82F}},
								LightIntensity{.value = 3.0F}, LightRange{.value = 7.0F},
								LinearColor{.value = Vec3{0.18F, 0.18F, 0.18F}});
			setDirectionalLight(Direction{.value = Vec3{-0.55F, -0.78F, 0.30F}},
										LinearColor{.value = Vec3{0.65F, 0.82F, 1.0F}},
										LightIntensity{.value = 0.75F}, LinearColor{.value = Vec3{0.025F, 0.025F, 0.025F}});
			setSpotLight(Position{.value = Vec3{1.45F, 4.8F, -1.45F}},
							  Direction{.value = Vec3{0.10F, -0.98F, -0.16F}},
							  LinearColor{.value = Vec3{1.0F, 0.58F, 0.38F}},
							  LightIntensity{.value = 2.2F}, LightRange{.value = 5.8F}, SpotConeAngle{.radians = 0.58F},
							  LinearColor{.value = Vec3{0.04F, 0.04F, 0.04F}});
			return {};
		}
		/// @brief Sets the post processing setup
		inline auto setPostProcessSetup(std::function<void(vvppl::PostProcessing &)> setup) -> void { impl_.setPostProcessSetup(std::move(setup)); } /**< @note The callback runs once when the renderer starts.
			The PostProcessing reference and the settings references it hands out stay valid until engine shutdown,
			including across resizes, so they may be kept and changed at any time. */
		/// @brief Sets the default camera used by windows without an explicit camera.
		inline auto setCamera(Camera camera) -> void { impl_.setCamera(std::move(camera)); } ///< Sets the default camera; every window without an override uses it with its own aspect ratio.
		/// @brief Overrides the camera for one window, using its drawable extent for the aspect ratio.
		[[nodiscard]] inline auto setCamera(WindowHandle window, Camera camera) -> std::expected<void, Error> {
			return impl_.setCamera(window, std::move(camera));
		} ///< Overrides one window after engine init, even before its first frame; unknown, closed or opted-out windows return invalid_handle.
		/// @brief Clears one window's override so it follows the current default camera again.
		[[nodiscard]] inline auto clearCamera(WindowHandle window) -> std::expected<void, Error> { return impl_.clearCamera(window); } ///< Restores the current default camera; the same window validation as setCamera applies.
		/// @brief Sets the colour shown where no object or sky is drawn, in every window.
		inline auto setBackgroundColor(LinearColor color) -> void { impl_.setBackgroundColor(color); }
		/// @brief Returns the background colour; the default is a light blue.
		[[nodiscard]] inline auto backgroundColor() const -> LinearColor { return impl_.backgroundColor(); }
		/// @brief Selects GGX direct lighting and approximate panorama lighting; classic remains the default.
		[[nodiscard]] inline auto setMaterialLighting(MaterialLighting mode) -> std::expected<void, Error> { return impl_.setMaterialLighting(mode); }
		/// @brief Returns the shared material response used by every window.
		[[nodiscard]] inline auto materialLighting() const -> MaterialLighting { return impl_.materialLighting(); }
		/// @brief Changes one object's surface factors without changing other objects; rejects nonfinite values or values outside [0,1].
		[[nodiscard]] inline auto setObjectSurface(RenderObjectHandle handle, SurfaceMaterial surface) -> std::expected<void, Error> {
			return impl_.setObjectSurface(handle, surface);
		}
		/// @brief Selects all windows' passes before rendering starts; a different backend after startup returns already_initialized.
		/// hybrid_gi adds visibility-aware approximate diffuse probe GI and optional spatial contact AO on indirect diffuse light.
		[[nodiscard]] inline auto setRendererBackend(RendererBackend backend) -> std::expected<void, Error> { return impl_.setRendererBackend(backend); } /**< Invalid values return invalid_argument;
			unsupported devices return platform_error. Before window initialization, capabilities are checked at the first frame. Failed calls preserve the selection. */
		/// @brief Returns this engine's selected backend; forward is the default.
		[[nodiscard]] inline auto rendererBackend() const -> RendererBackend { return impl_.rendererBackend(); }
		/// @brief Stores runtime GI controls transactionally; invalid strength or quality returns invalid_argument.
		[[nodiscard]] inline auto setGiSettings(GiSettings settings) -> std::expected<void, Error> { return impl_.setGiSettings(settings); }
		/// @brief Returns retained GI controls, independent of the selected backend.
		[[nodiscard]] inline auto giSettings() const -> GiSettings { return impl_.giSettings(); }
		/// @brief Selects none, msaa4, smaa or msaa4_smaa before the first rendered frame; valid late changes return already_initialized.
		/// Unknown values return invalid_argument first; unsupported opt-in formats/coverage return platform_error before submission.
		[[nodiscard]] inline auto setAntialiasing(Antialiasing mode) -> std::expected<void, Error> { return impl_.setAntialiasing(mode); }
		/// @brief Returns the configured mode, retained across renderer shutdown; GUI and shadow maps remain single-sample.
		[[nodiscard]] inline auto antialiasing() const -> Antialiasing { return impl_.antialiasing(); }
		/// @brief Sets the next frame's display transform on the calling thread between frames; HDR capture is unchanged.
		/// Unknown operators or nonpositive/nonfinite exposures return invalid_argument without changing state.
		/// Unsupported output formats/colour spaces return platform_error (at first frame if not initialized).
		/// A vvppl tone mapper followed by Neutral tone-maps twice; effects are never detected or removed.
		[[nodiscard]] inline auto setToneMapping(ToneMapping settings) -> std::expected<void, Error> { return impl_.setToneMapping(settings); }
		/// @brief Returns retained display settings; none and exposure one are the defaults.
		[[nodiscard]] inline auto toneMapping() const -> ToneMapping { return impl_.toneMapping(); }
		/// @brief Shows a 2:1 equirectangular panorama image around every window's camera, replacing an earlier skybox.
		[[nodiscard]] inline auto setSkybox(const std::filesystem::path &panorama) -> std::expected<void, Error> {
			return impl_.setSkybox(panorama);
		} ///< A missing or unreadable image returns io_error; clearScene also removes the skybox.
		/// @brief Removes the skybox; the background colour shows again.
		inline auto clearSkybox() -> void { impl_.clearSkybox(); }
		/// @brief Clears all authored and imported lights, preserving objects, resources, cameras and scene instances.
		inline auto clearLights() -> void { impl_.clearLights(); } ///< Removes all lights; objects, resources, cameras and scene instances stay.
		/// @brief Sets the active directional light.
		inline void setDirectionalLight(Direction direction, LinearColor color,
			LightIntensity intensity, LinearColor ambient) {
			impl_.setDirectionalLight(direction, color, intensity, ambient);
		}
		inline void setDirectionalLight(const DirectionalLight &light) {
			setDirectionalLight(light.direction, light.color, light.intensity, light.ambient);
		}																																		///< Applies a directional light descriptor.
		/// @brief Adds a directional light to the active CPU scene.
		inline void addDirectionalLight(Direction direction, LinearColor color,
			LightIntensity intensity, LinearColor ambient) {
			impl_.addDirectionalLight(direction, color, intensity, ambient);
		}
		inline void addDirectionalLight(const DirectionalLight &light) {
			addDirectionalLight(light.direction, light.color, light.intensity, light.ambient);
		}																																		///< Adds a directional light descriptor.
		/// @brief Sets the active point light.
		inline auto setPointLight(Position position, LinearColor color, LightIntensity intensity, LightRange range) -> void {
			impl_.setPointLight(position, color, intensity, range);
		}
		/// @brief Sets the active point light with ambient lighting.
		inline auto setPointLight(Position position, LinearColor color, LightIntensity intensity,
			LightRange range, LinearColor ambient) -> void {
			impl_.setPointLight(position, color, intensity, range, ambient);
		}
		inline void setPointLight(const PointLight &light) {
			setPointLight(light.position, light.color, light.intensity, light.range, light.ambient);
		}																																		///< Applies a point light descriptor.
		/// @brief Adds a point light to the active CPU scene.
		inline void addPointLight(Position position, LinearColor color, LightIntensity intensity, LightRange range) {
			impl_.addPointLight(position, color, intensity, range);
		}
		/// @brief Adds a point light with ambient lighting to the active CPU scene.
		inline void addPointLight(Position position, LinearColor color, LightIntensity intensity,
			LightRange range, LinearColor ambient) {
			impl_.addPointLight(position, color, intensity, range, ambient);
		}
		inline void addPointLight(const PointLight &light) {
			addPointLight(light.position, light.color, light.intensity, light.range, light.ambient);
		}																																		///< Adds a point light descriptor.
		/// @brief Sets the active spotlight.
		inline void setSpotLight(Position position, Direction direction, LinearColor color,
			LightIntensity intensity, LightRange range, SpotConeAngle cone) {
			impl_.setSpotLight(position, direction, color, intensity, range, cone);
		}
		/// @brief Sets the active spotlight with ambient lighting.
		inline void setSpotLight(Position position, Direction direction, LinearColor color,
			LightIntensity intensity, LightRange range, SpotConeAngle cone, LinearColor ambient) {
			impl_.setSpotLight(position, direction, color, intensity, range, cone, ambient);
		}
		inline void setSpotLight(const SpotLight &light) {
			setSpotLight(light.position, light.direction, light.color, light.intensity, light.range, light.cone, light.ambient);
		}																																		///< Applies a spotlight descriptor.
		/// @brief Adds a spotlight to the active CPU scene.
		inline void addSpotLight(Position position, Direction direction, LinearColor color,
			LightIntensity intensity, LightRange range, SpotConeAngle cone) {
			impl_.addSpotLight(position, direction, color, intensity, range, cone);
		}
		/// @brief Adds a spotlight with ambient lighting to the active CPU scene.
		inline void addSpotLight(Position position, Direction direction, LinearColor color,
			LightIntensity intensity, LightRange range, SpotConeAngle cone, LinearColor ambient) {
			impl_.addSpotLight(position, direction, color, intensity, range, cone, ambient);
		}
		/// @brief Adds a colored plane and returns its public render-object handle.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addPlane(Vec2 half_extent, LinearColor color,
			Transform transform = {}) {
			return impl_.addPlane(half_extent, color, transform);
		}
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addPlane(const PlaneDescriptor &plane) {
			return addPlane(plane.half_extent, plane.color, plane.transform);
		}																																		///< Adds a plane descriptor.
		/// @brief Adds a colored cuboid and returns its public render-object handle.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addCuboid(Vec3 minimum, Vec3 maximum, LinearColor color,
			Transform transform = {}) {
			return impl_.addCuboid(minimum, maximum, color, transform);
		}
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addCuboid(const CuboidDescriptor &cuboid) {
			return addCuboid(cuboid.minimum, cuboid.maximum, cuboid.color, cuboid.transform);
		}																																		///< Adds a cuboid descriptor.
		/// @brief Adds a colored indexed triangle mesh and returns its public render-object handle.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addTriangleMesh(
			Vector<Vec3> positions, Vector<std::uint32_t> indices, LinearColor color,
			Transform transform = {}) {
			return impl_.addTriangleMesh(
				std::move(positions), std::move(indices), color, transform);
		}
		/// @brief Adds a coloured sphere around the origin; spheres of equal radius share their geometry.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addSphere(Scalar radius, LinearColor color, Transform transform = {}) {
			return impl_.addSphere(radius, color, transform);
		} ///< A radius that is not positive and finite returns invalid_argument.
		/// @brief Sets height-dependent haze; invalid or negative density/falloff/colour returns invalid_argument.
		[[nodiscard]] auto setAtmosphere(AtmosphereSettings settings) -> std::expected<void, Error> { return impl_.setAtmosphere(settings); }
		/// @brief Reads the current haze settings; zero density disables the effect.
		[[nodiscard]] auto atmosphere() const -> AtmosphereSettings { return impl_.atmosphere(); }
		/// @brief Sets how far from the camera directional (sun) shadows reach, in world units (default 60).
		/// Large outdoor scenes need hundreds of metres; the four cascades then cover a wider range. Not positive or not finite returns invalid_argument.
		[[nodiscard]] auto setShadowDistance(Scalar distance) -> std::expected<void, Error> { return impl_.setShadowDistance(distance); }
		/// @brief Reads the current directional shadow distance.
		[[nodiscard]] auto shadowDistance() const -> Scalar { return impl_.shadowDistance(); }
		/// @brief Sets the physical sky and its clouds; negative, non-finite or out-of-range values return invalid_argument.
		[[nodiscard]] auto setSky(SkySettings settings) -> std::expected<void, Error> { return impl_.setSky(settings); }
		/// @brief Reads the physical sky settings; disabled by default.
		[[nodiscard]] auto sky() const -> SkySettings { return impl_.sky(); }
		/// @brief Sets nonnegative elapsed animation seconds explicitly; defaults to zero for deterministic frames.
		[[nodiscard]] auto setAnimationTime(AnimationTime time) -> std::expected<void, Error> { return impl_.setAnimationTime(time); }
		/// @brief Creates a finite water patch with analytic waves; bounds include its maximum vertical displacement.
		[[nodiscard]] auto addOcean(OceanDescriptor ocean = {}) -> std::expected<RenderObjectHandle, Error> { return impl_.addOcean(ocean); }
		/// @brief Creates water from game-built geometry (a river or lake surface with real heights, any outline), animated by the
		/// same analytic waves as addOcean. Colour and waves come from `waves`; its extent, position and grid are ignored. The mesh
		/// keeps its own transform; invalid geometry or waves return invalid_argument.
		[[nodiscard]] auto addWater(MeshDescriptor surface, OceanDescriptor waves = {}) -> std::expected<RenderObjectHandle, Error> {
			return impl_.addWater(std::move(surface), waves);
		}
		/// @brief Registers native procedural geometry for all renderer passes; empty clears it with fence-based resource retirement.
		[[nodiscard]] auto setNativeDraw(NativeDrawCallback callback) -> std::expected<void,Error> { return impl_.setNativeDraw(std::move(callback)); }
		/// @brief Marks procedural geometry/material/transform edits stale for bounded probe refresh and cached sun-depth invalidation.
		auto notifyNativeDrawChanged() -> void { impl_.notifyNativeDrawChanged(); }
		/// @brief Opt-in diagnostic copy of the last linear HDR frame, row-major RGBA, before exposure/post-processing; no new frame is drawn.
		[[nodiscard]] auto captureFrameLinear(WindowHandle window) -> std::expected<Vector<Vec4>,Error> { return impl_.captureFrameLinear(window); }
		/// @brief Actual Vulkan validation error callbacks since the current renderer instance was created.
		[[nodiscard]] auto validationErrorCount() const -> std::uint64_t { return impl_.validationErrorCount(); }
		/// @brief Opts into per-window GPU timestamps; reads only retired frame slots, without additional waits.
		void setGpuTimingReadback(bool enabled) { impl_.setGpuTimingReadback(enabled); }
		/// @brief Copies timing/device/surface receipts; gpu.tonemap_ms, gpu.smaa_ms and gpu.frame_ms use completed submissions.
		/// Missing timestamp support/completion yields unavailable; omitted passes yield zero. No waits or pixel reads occur here.
		[[nodiscard]] auto renderDiagnostics(WindowHandle window) const -> std::expected<Vector<std::pair<std::string,std::string>>,Error> {
			return impl_.renderDiagnostics(window);
		}
		/// @brief Whether Vulkan validation has an active messenger (Debug or explicitly requested Release).
		[[nodiscard]] auto validationActive() const -> bool { return impl_.validationActive(); }
		/// @brief Adds a height-grid terrain drawn with distance-based GPU tessellation; a malformed grid returns invalid_argument.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addTerrain(TerrainDescriptor terrain) {
			return impl_.addTerrain(std::move(terrain));
		} ///< Needs the tessellationShader device feature; without it the terrain is skipped with one warning. It casts and receives shadows.
		/// @brief Adds a mesh built by game code: positions and triangle indices, optional normals, UVs and texture.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addMesh(MeshDescriptor mesh) {
			return impl_.addMesh(std::move(mesh));
		} ///< Empty normals give face normals, empty UVs zero; mismatched sizes or bad indices return invalid_argument.
		/// @brief Adds an XZ plane with UVs from zero to uv_scale; values above one repeat the texture.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addTexturedPlane(Vec2 half_extent,
			std::filesystem::path base_color_texture, Vec2 uv_scale = {1.0F, 1.0F}, Transform transform = {}) {
			return impl_.addTexturedPlane(half_extent, std::move(base_color_texture), uv_scale, transform);
		}
		/// @brief Adds a textured cuboid and returns its public render-object handle.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addTexturedCuboid(Vec3 minimum, Vec3 maximum,
			std::filesystem::path base_color_texture,
			Transform transform = {}) {
			return impl_.addTexturedCuboid(minimum, maximum, std::move(base_color_texture), transform);
		}
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addTexturedCuboid(const TexturedCuboidDescriptor &cuboid) {
			return addTexturedCuboid(cuboid.minimum, cuboid.maximum, cuboid.base_color_texture, cuboid.transform);
		}																																		///< Adds a textured cuboid descriptor.
		/// @brief Adds a camera-facing textured quad of the given size; the texture alpha makes it see-through.
		[[nodiscard]] inline std::expected<RenderObjectHandle, Error> addSprite(Vec2 size, std::filesystem::path texture,
			LinearColor color = {.value = Vec3{1.0F, 1.0F, 1.0F}}, Transform transform = {}) {
			return impl_.addSprite(size, std::move(texture), color, transform);
		} ///< Sprites are unlit and cast no shadows; only translation and x/y scale apply. Move many sprites for particles.
		/// @brief Removes one previously added render object.
		[[nodiscard]] inline auto removeObject(RenderObjectHandle handle) -> std::expected<void, Error> {
			return impl_.removeObject(handle);
		}
		/// @brief Sets whether one render object is visible.
		[[nodiscard]] inline auto setObjectVisible(RenderObjectHandle handle, bool visible) -> std::expected<void, Error> {
			return impl_.setObjectVisible(handle, visible);
		}
		/// @brief Sets whether one render object casts shadows.
		[[nodiscard]] inline auto setObjectCastsShadow(RenderObjectHandle handle, bool casts_shadow) -> std::expected<void, Error> {
			return impl_.setObjectCastsShadow(handle, casts_shadow);
		}

		/// @brief Enables wind and thin-leaf light transmission for a canopy mesh rooted at its local origin.
		[[nodiscard]] inline auto setObjectFoliage(RenderObjectHandle handle, bool foliage) -> std::expected<void, Error> {
			return impl_.setObjectFoliage(handle, foliage);
		}
		/// @brief Sets whether one render object is drawn in its flat base color without lighting.
		[[nodiscard]] inline auto setObjectUnlit(RenderObjectHandle handle, bool unlit) -> std::expected<void, Error> {
			return impl_.setObjectUnlit(handle, unlit);
		}
		/// @brief Returns whether one render object is visible.
		[[nodiscard]] inline auto objectVisible(RenderObjectHandle handle) const -> std::expected<bool, Error> {
			return impl_.objectVisible(handle);
		}
		/// @brief Sets one render object's opacity in [0, 1]; below one the object is blended over what lies behind it.
		[[nodiscard]] inline auto setObjectOpacity(RenderObjectHandle handle, Scalar opacity) -> std::expected<void, Error> {
			return impl_.setObjectOpacity(handle, opacity);
		} ///< Values outside [0, 1] return invalid_argument; unknown objects return missing_object.
		/// @brief Returns one render object's opacity.
		[[nodiscard]] inline auto objectOpacity(RenderObjectHandle handle) const -> std::expected<Scalar, Error> {
			return impl_.objectOpacity(handle);
		}
		/// @brief Sets one render object's source transform.
		[[nodiscard]] inline auto setObjectTransform(RenderObjectHandle handle, Transform transform) -> std::expected<void, Error> {
			return impl_.setObjectTransform(handle, transform);
		}
		/// @brief Returns one render object's source transform.
		[[nodiscard]] inline auto objectTransform(RenderObjectHandle handle) const -> std::expected<Transform, Error> {
			return impl_.objectTransform(handle);
		}
		/// @brief Returns one render object's world-space box, computed from its mesh vertices and placement.
		[[nodiscard]] inline auto objectBounds(RenderObjectHandle handle) const -> std::expected<Bounds, Error> {
			return impl_.objectBounds(handle);
		}
		/// @brief Returns the nearest visible render object whose world box the ray enters within max_distance.
		[[nodiscard]] inline auto raycast(Position origin, Direction direction, Scalar max_distance) const -> std::optional<RaycastHit> {
			return impl_.raycast(origin, direction, max_distance);
		} ///< Boxes, not triangles, are tested; the distance is zero when the origin lies inside a box.
		/// @brief Returns the origin and direction of the ray through a window point, (0,0) top left to (1,1) bottom right.
		[[nodiscard]] inline auto screenRay(WindowHandle window, Vec2 normalized_position) const
			-> std::expected<std::pair<Position, Direction>, Error> {
			return impl_.screenRay(window, normalized_position);
		} ///< Uses that window's camera and aspect ratio; pass InputState::mousePosition to pick under the mouse.
		/// @brief Updates vertex positions for a fixed-topology triangle mesh.
		[[nodiscard]] inline auto setObjectMeshPositions(RenderObjectHandle handle, Vector<Vec3> positions)
			-> std::expected<void, Error> {
			return impl_.setObjectMeshPositions(handle, std::move(positions));
		}
		/// @brief Changes one render object's base colour, keeping its texture; imported objects become plain coloured objects.
		[[nodiscard]] inline auto setObjectColor(RenderObjectHandle handle, LinearColor color) -> std::expected<void, Error> {
			return impl_.setObjectColor(handle, color);
		}
		/// @brief Changes one render object's base-colour texture, keeping its colour; a missing image returns io_error.
		[[nodiscard]] inline auto setObjectTexture(RenderObjectHandle handle, std::filesystem::path texture) -> std::expected<void, Error> {
			return impl_.setObjectTexture(handle, std::move(texture));
		}
		/// @brief Returns render objects registered for one scene instance.
		[[nodiscard]] inline auto sceneInstanceObjects(RenderSceneInstanceHandle instance) const -> std::expected<Vector<RenderObjectHandle>, Error> {
			return impl_.sceneInstanceObjects(instance);
		}
		/// @brief Returns the scene instance that created one render object.
		[[nodiscard]] inline auto objectSourceScene(RenderObjectHandle handle) const -> std::expected<RenderSceneInstanceHandle, Error> {
			return impl_.objectSourceScene(handle);
		}
		/// @brief Returns the source asset-scene node that created one render object.
		[[nodiscard]] inline auto objectSourceNode(RenderObjectHandle handle) const -> std::expected<NodeHandle, Error> {
			return impl_.objectSourceNode(handle);
		}
		/// @brief Creates a render-scene instance for a loaded scene.
		[[nodiscard]] inline auto instantiateScene(SceneHandle scene, SceneInstantiationOptions options = {}) -> std::expected<RenderSceneInstanceHandle, Error> {
			return impl_.instantiateScene(scene, options);
		}
		/// @brief Sets one node's local transform in an instance created with keep_hierarchy; every object below the node follows.
		/// @note A world placement made with setObjectTransform holds until the object's node or one of its ancestors is set again.
		[[nodiscard]] inline auto setSceneInstanceNodeTransform(RenderSceneInstanceHandle instance, NodeHandle node, Transform transform)
			-> std::expected<void, Error> {
			return impl_.setSceneInstanceNodeTransform(instance, node, transform);
		}
		/// @brief Returns one node's current local transform in an instance created with keep_hierarchy.
		[[nodiscard]] inline auto sceneInstanceNodeTransform(RenderSceneInstanceHandle instance, NodeHandle node) const
			-> std::expected<Transform, Error> {
			return impl_.sceneInstanceNodeTransform(instance, node);
		}
		/// @brief Returns the fixed world root node of the scene tree.
		[[nodiscard]] inline auto sceneRoot() const -> SceneNodeHandle { return impl_.sceneRoot(); }
		/// @brief Creates an empty node, such as a pivot or a group, below a parent node.
		[[nodiscard]] inline auto createNode(SceneNodeHandle parent, Transform local = {}) -> std::expected<SceneNodeHandle, Error> {
			return impl_.createNode(parent, local);
		}
		/// @brief Removes a node, everything below it, and the render objects hung there; the world root cannot be removed.
		[[nodiscard]] inline auto removeNode(SceneNodeHandle node) -> std::expected<void, Error> { return impl_.removeNode(node); }
		/// @brief Sets a node's transform relative to its parent and moves every object below it.
		[[nodiscard]] inline auto setNodeTransform(SceneNodeHandle node, Transform local) -> std::expected<void, Error> {
			return impl_.setNodeTransform(node, local);
		}
		/// @brief Returns a node's transform relative to its parent.
		[[nodiscard]] inline auto nodeTransform(SceneNodeHandle node) const -> std::expected<Transform, Error> {
			return impl_.nodeTransform(node);
		}
		/// @brief Moves a node with everything below it under another parent; its local transform is kept.
		/// @note Reparenting never transfers instance ownership; cycles are rejected with invalid_argument.
		[[nodiscard]] inline auto setNodeParent(SceneNodeHandle node, SceneNodeHandle parent) -> std::expected<void, Error> {
			return impl_.setNodeParent(node, parent);
		}
		/// @brief Returns a node's parent; the world root has an invalid parent.
		[[nodiscard]] inline auto nodeParent(SceneNodeHandle node) const -> std::expected<SceneNodeHandle, Error> {
			return impl_.nodeParent(node);
		}
		/// @brief Returns a node's children in creation order.
		[[nodiscard]] inline auto nodeChildren(SceneNodeHandle node) const -> std::expected<Vector<SceneNodeHandle>, Error> {
			return impl_.nodeChildren(node);
		}
		/// @brief Returns the node above a model instantiated with keep_hierarchy; move it to place the whole model.
		[[nodiscard]] inline auto sceneInstanceRoot(RenderSceneInstanceHandle instance) const -> std::expected<SceneNodeHandle, Error> {
			return impl_.sceneInstanceRoot(instance);
		}
		/// @brief Returns the tree node copied from one asset node of a model instantiated with keep_hierarchy.
		[[nodiscard]] inline auto sceneInstanceNode(RenderSceneInstanceHandle instance, NodeHandle node) const
			-> std::expected<SceneNodeHandle, Error> {
			return impl_.sceneInstanceNode(instance, node);
		}
		/// @brief Hangs a render object on a node; its current transform becomes its offset. An invalid node takes it off the tree.
		[[nodiscard]] inline auto setObjectParent(RenderObjectHandle object, SceneNodeHandle node) -> std::expected<void, Error> {
			return impl_.setObjectParent(object, node);
		}
		/// @brief Removes one render-scene instance and the objects it created.
		/// @note All copied nodes are removed, even after reparenting. Foreign or independently created child subtrees move
		/// to sceneRoot with their local transforms unchanged; unrelated objects on removed nodes detach in world space.
		[[nodiscard]] inline auto removeSceneInstance(RenderSceneInstanceHandle instance) -> std::expected<void, Error> {
			return impl_.removeSceneInstance(instance);
		}
		/// @brief Removes one loaded scene when no live render object depends on it.
		[[nodiscard]] inline auto removeScene(SceneHandle handle) -> std::expected<void, Error> {
			return impl_.removeScene(handle);
		}
		/// @brief Removes CPU render assets no live render object references.
		[[nodiscard]] inline auto purgeUnusedAssets() -> std::size_t { return impl_.purgeUnusedAssets(); }
		/// @brief Returns mesh count in the active CPU scene.
		[[nodiscard]] inline auto sceneMeshCount() const -> std::size_t { return impl_.sceneMeshCount(); }
		/// @brief Returns material count in the active CPU scene.
		[[nodiscard]] inline auto sceneMaterialCount() const -> std::size_t { return impl_.sceneMaterialCount(); }
		/// @brief Counts distinct live render texture slots shared by object materials.
		[[nodiscard]] inline auto sceneTextureCount() const -> std::size_t { return impl_.sceneTextureCount(); }
		/// @brief Returns directional-light count in the active CPU scene.
		[[nodiscard]] inline auto sceneDirectionalLightCount() const -> std::size_t {
			return impl_.sceneDirectionalLightCount();
		}
		/// @brief Returns point-light count in the active CPU scene.
		[[nodiscard]] inline auto scenePointLightCount() const -> std::size_t { return impl_.scenePointLightCount(); }
		/// @brief Returns spot-light count in the active CPU scene.
		[[nodiscard]] inline auto sceneSpotLightCount() const -> std::size_t { return impl_.sceneSpotLightCount(); }
		/// @brief Returns imported-camera count in the active CPU scene.
		[[nodiscard]] inline auto sceneCameraCount() const -> std::size_t { return impl_.sceneCameraCount(); }
		/// @brief Returns instance count in the active CPU scene.
		[[nodiscard]] inline auto sceneInstanceCount() const -> std::size_t { return impl_.sceneInstanceCount(); }
		/// @brief Returns source vertex count in the active CPU scene.
		[[nodiscard]] inline auto sceneVertexCount() const -> std::size_t { return impl_.sceneVertexCount(); }
		/// @brief Returns source index count in the active CPU scene.
		[[nodiscard]] inline auto sceneIndexCount() const -> std::size_t { return impl_.sceneIndexCount(); }
		/// @brief Reports whether the active CPU scene has a camera.
		[[nodiscard]] inline auto hasSceneCamera() const -> bool { return impl_.hasSceneCamera(); }
		/// @brief Reports whether the active CPU scene has a directional light.
		[[nodiscard]] inline auto hasSceneDirectionalLight() const -> bool { return impl_.hasSceneDirectionalLight(); }
		/// @brief Reports whether the active CPU scene has a point light.
		[[nodiscard]] inline auto hasScenePointLight() const -> bool { return impl_.hasScenePointLight(); }
		/// @brief Reports whether the active CPU scene has a spotlight.
		[[nodiscard]] inline auto hasSceneSpotLight() const -> bool { return impl_.hasSceneSpotLight(); }
		/// @brief Copies the last rendered frame's samples; empty unless setShadowDepthReadback(true) enabled readback.
		[[nodiscard]] inline auto shadowDepthSamples() const -> Vector<RenderShadowDepthSample> {
			const auto samples = impl_.shadowDepthSamples();
			return {samples.begin(), samples.end()};
		} ///< Empty unless setShadowDepthReadback(true) enabled samples for the rendered frame.
		/// @brief Enables reading the rendered shadow-map texel back for every sample; costs a GPU stall per frame.
		inline auto setShadowDepthReadback(bool enabled) -> void { impl_.setGpuDebugReadback(enabled); }
		/// @brief Captures the selected rendered window; unknown, opted-out or closed windows return invalid_handle.
		[[nodiscard]] inline auto captureFrameToPng(WindowHandle window, const std::filesystem::path &output_path) -> std::expected<void, Error> {
			return impl_.captureFrameToPng(window, output_path);
		}
		/// @brief Captures a rendered frame to a PNG file using the selected renderer implementation.
		[[nodiscard]] inline auto captureFrameToPng(const std::filesystem::path &output_path) -> std::expected<void, Error> {
			return impl_.captureFrameToPng(output_path);
		}
		/// @brief Returns the number of frames accepted by the render system.
		[[nodiscard]] inline auto renderedFrameCount() const -> std::uint64_t { return impl_.renderedFrameCount(); }
		/// @brief Returns measured render-frame throughput, not the display refresh estimate.
		[[nodiscard]] inline auto renderingFramesPerSecond() const -> double { return impl_.renderingFramesPerSecond(); }
		/// @brief Returns how many visible windows were considered by the last frame.
		[[nodiscard]] inline auto lastRenderedWindowCount() const -> std::size_t { return impl_.lastRenderedWindowCount(); }

	private:
		template <typename... TSystems> friend class Engine;

		using Impl = detail::RenderSystemImpl;	///< Wrapped implementation class.
		/// @brief Binds the facade wrapper to the implementation object owned by the engine.
		inline explicit RenderSystem(Impl &implementation) noexcept : impl_{implementation} {}

		Impl &impl_;	///< Non-owning reference to the wrapped implementation.
	};	///< Public render-system wrapper.

} // namespace vve
