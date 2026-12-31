module;
#include <SDL3/SDL_video.h>
#include <webgpu/webgpu.h>
#include "../shaders/webgpu_shared.h"

export module VVEngine.WebGPU.Renderer;
import std;
import VVEngine.WebGPU.Types;
import VVEngine.WebGPU.RenderResources;
import VVEngine.WebGPU.Scene;
export import VVEngine.WebGPU.Gpu;

/**
	* @file
	* @brief ForwardRenderer owns the shared WebGPU device, pipelines and scene buffers; WindowTarget owns one window's images.
	*
	* - RendererResources.cpp: device and window bring-up, pipelines, scene upload (meshes, textures, materials), captures.
	* - RendererShadowPrep.cpp: prepareShadowFrame packs contributing lights and builds matrices only for shadow casters.
	* - RendererDraw.cpp: drawFrame records shadow layers, forward or deferred scene passes, output, GUI and presentation.
	*
	* Matrices keep the engine's Vulkan clip convention, which the WGSL vertex stages convert, so CPU code is shared.
	*/
export namespace vve::webgpu {

	/// @brief Successful frame outcomes; fatal failures use std::unexpected<Error> instead.
	enum class FrameOutcome : std::uint8_t {
		presented, ///< The surface accepted an image.
		skipped,   ///< A temporary condition prevented presentation; retry on the next frame.
	};

	/// @brief Per-light CPU shadow binding metadata prepared by the forward renderer.
	struct ShadowLightMeta {
		std::uint32_t light_index{};								///< Packed light index inside the uniform array for its type.
		std::uint32_t light_type{};								///< Light type tag: 1 spot, 2 point, 3 directional.
		std::uint32_t first_layer{};							///< Layer inside this light type's depth array; one row per face or cascade.
		Mat4 view{identityMat4()};								///< Light view matrix used by the depth pass.
		Mat4 projection{identityMat4()};					///< Light projection matrix used by the depth pass.
		Scalar near_plane{};										///< Near clipping plane for light-space depth.
		Scalar far_plane{};										///< Far clipping plane for light-space depth.
	};

	/// @brief Frame constants; the member order and types mirror FrameUniforms in shaders/common.wgsl.
	struct FrameUniforms {
		Mat4 view{};
		Mat4 projection{};
		std::array<Mat4, kShadowMatrixCount> shadowViewProjs{};                         ///< Spot, point-face, and directional-cascade light matrices.
		Vec4 cascadeSplits{};                                                           ///< View-space far distance of each directional cascade.
		std::array<Vec4, kMaxShadowedPointLights> pointLightPositionRanges{};
		std::array<Vec4, kMaxShadowedPointLights> pointLightColorIntensities{};
		std::array<Vec4, kMaxShadowedSpotLights> spotLightPositionRanges{};
		std::array<Vec4, kMaxShadowedSpotLights> spotLightColorIntensities{};
		std::array<Vec4, kMaxShadowedSpotLights> spotLightDirections{};                 ///< w = 1 skips shadows for ambient-only lights.
		std::array<Vec4, kMaxShadowedSpotLights> spotLightConeAmbients{};               ///< Inner cone cosine, outer cone cosine, unused, ambient.
		std::array<Vec4, kMaxDirectionalLights> directionalLightDirections{};           ///< w = 1 skips shadows for ambient-only lights.
		std::array<Vec4, kMaxDirectionalLights> directionalLightColorIntensities{};
		std::array<Vec4, kMaxDirectionalLights> directionalLightAmbients{};             ///< Ambient term in w.
		std::uint32_t activeDirectionalLightCount{};
		std::uint32_t activeSpotLightCount{};
		float ambient{};
		std::uint32_t activePointLightCount{};
		Vec4 fogColorDensity{};                                                         ///< Linear haze RGB and extinction per world unit.
		Vec4 fogHeightTime{};                                                           ///< Base height, density height falloff, animation seconds, unused.
		Mat4 inverseViewProjection{};                                                   ///< Deferred depth reconstruction.
		Vec4 viewport{};                                                                ///< Width and height in pixels.
		Vec4 environmentLighting{-1, 1, 0, 0};                                          ///< Panorama present (>= 0), strength, GGX enabled, unused.
		Vec4 skySun{};                                                                  ///< Direction towards the sun and its irradiance; w = 0 disables the physical sky.
		Vec4 skyParams{0, 0, -1, 0};                                                    ///< Aerosol amount, sun disk radius, sun's directional light index, unused.
		Vec4 cloudLayer{};                                                              ///< Cloud base, thickness, coverage, extinction per metre.
		Vec4 cloudWind{};                                                               ///< Wind offset of the cloud pattern along x and z.
		Vec4 probeOrigin{};                                                             ///< Unused: the webgpu engine has no probes.
		Vec4 probeControl{};                                                            ///< Unused: the webgpu engine has no probes.
		Vec4 distanceMist{};                                                            ///< Additional mist start/end distances; both zero disable it.
		Vec4 skyRayleigh{}, skyMie{}, skyDiffuse{}, skyZenith{};                        ///< Integrated atmospheric terms for surface lighting.
	};
	static_assert(sizeof(FrameUniforms) == (3U + kShadowMatrixCount) * 64U +
		(1U + 2U * kMaxShadowedPointLights + 4U * kMaxShadowedSpotLights + 3U * kMaxDirectionalLights + 16U) * 16U);

	/// @brief Storage-buffer material matching GpuMaterial in shaders/common.wgsl.
	struct GpuMaterial {
		Vec4 baseColorFactor{one(), one(), one(), one()}; ///< Base-color factor with opacity in w.
		Vec4 emissiveFactor{zero(), zero(), zero(), zero()}; ///< Emissive rgb factor with the AlphaMode in w.
		std::uint32_t baseColorTexture{kNoTexture};       ///< Texture-table index, or kNoTexture.
		std::uint32_t normalTexture{kNoTexture};
		std::uint32_t metalnessTexture{kNoTexture};
		std::uint32_t roughnessTexture{kNoTexture};
		std::uint32_t emissiveTexture{kNoTexture};
		std::uint32_t ambientOcclusionTexture{kNoTexture};
		Scalar roughnessFactor{static_cast<Scalar>(0.5)};
		Scalar metalnessFactor{zero()};
		Scalar alphaCutoff{VVE_ALPHA_CUTOFF};
		std::uint32_t sidedness{VVE_MATERIAL_LEGACY_SIDED};
		Vec2 padding{};
	};
	static_assert(sizeof(GpuMaterial) == 80U);

	/// @brief Per-draw object data in a storage buffer, addressed by the draw's first instance (WebGPU has no push constants).
	struct GpuObject {
		Mat4 model{identityMat4()};
		std::uint32_t materialIndex{};
		std::uint32_t flags{};               ///< Bit 0 unlit, bit 1 sky, bit 2 sprite, bit 3 water.
		float opacity{1.0F};
		std::uint32_t padding{};
		Vec4 waves{};                        ///< Water height, wavelength, angular speed and enabled flag.
	};
	static_assert(sizeof(GpuObject) == 96U);

	/// @brief Bits of GpuObject::flags, mirrored by shaders/common.wgsl.
	namespace objectFlag {
		inline constexpr std::uint32_t unlit{1U};
		inline constexpr std::uint32_t sky{2U};
		inline constexpr std::uint32_t sprite{4U};
		inline constexpr std::uint32_t foliage{32U}; ///< Flexible canopy.
		inline constexpr std::uint32_t grass{64U}; ///< Thin meadow material.
		inline constexpr std::uint32_t water{8U};
	} // namespace objectFlag

	/// @brief One uploaded mesh.
	struct GpuMesh {
		GpuBuffer vertices{};
		GpuBuffer indices{};
		std::uint32_t indexCount{};
		Bounds localBox{}; ///< Object-space bounds for frustum culling; invalid disables culling.
	};

	/// @brief Grow-only depth array shared by every window: one layer per spot light, cascade or cube face.
	struct ShadowArray {
		static constexpr std::uint32_t resolution{VVE_SHADOW_MAP_RESOLUTION};
		GpuImage image{};
		std::vector<GpuTextureView> layers{}; ///< Attachment views, one per layer.
	};

	/// @brief Per-window surface, attachments and camera; the renderer owns the shared device.
	struct WindowTarget {
		WindowHandle handle{};                 ///< Window identity used for capture and close handling.
		SDL_Window *window{nullptr};           ///< Borrowed SDL window.
		bool guiWindow{false};                 ///< Only the first rendered window draws the GUI.
		GpuSurface surface{};
		WGPUTextureFormat format{WGPUTextureFormat_Undefined}; ///< Surface and output format (UNORM; the output pass encodes sRGB).
		WGPUPresentMode presentMode{WGPUPresentMode_Fifo};
		std::uint32_t width{}, height{};       ///< Configured surface size in pixels.
		GpuImage depth{}, hdr{}, msaa{}, msaaDepth{}, ldr{}; ///< Scene depth, linear HDR colour, optional 4x colour/depth, encoded output.
		std::array<GpuImage, 3> gbuffer{};     ///< Base/roughness, normal/metalness, emissive/AO+flags (RGBA16F).
		GpuBindGroup outputGroup{}, copyGroup{}, deferredGroup{};
		std::optional<Camera> camera{};         ///< Explicit window camera; empty uses the renderer's default.
		bool rendered{};                        ///< ldr and hdr hold the last presented frame.
		void cleanup();
	};

	/// @brief Forward and deferred renderer owning the shared WebGPU resources and the per-frame passes.
	struct ForwardRenderer {
		static constexpr std::size_t pointShadowFaceCount{VVE_POINT_SHADOW_FACES};
		static constexpr Scalar shadowNearPlane{VVE_SHADOW_NEAR_PLANE};
		static constexpr float occludedShadowFactor{VVE_SHADOW_OCCLUDED_FACTOR};
		static constexpr float directionalCompareBias{VVE_DIRECTIONAL_SHADOW_BIAS};

		GpuContext gpu{};
		std::list<WindowTarget> targets{};      ///< Targets in window order; stable addresses for borrowed references.
		Scene scene{};                          ///< Renderer lights; geometry, materials and textures are read from the bound RenderScene.
		GiSettings giSettings{};                ///< Retained for the facade; the webgpu engine has no probe GI.
		std::vector<ShadowLightMeta> shadowLightMeta{};
		std::vector<RenderShadowDepthSample> shadowDepthSamples{}; ///< Rebuilt only with GPU readback enabled.

		~ForwardRenderer() { cleanup(); }

		// Device lifetime, scene upload and captures (RendererResources.cpp).
		[[nodiscard]] auto init(SDL_Window *window, WindowHandle handle = {}) -> std::expected<void, Error>;
		[[nodiscard]] auto addTarget(SDL_Window *window, WindowHandle handle) -> std::expected<void, Error>;
		void cleanup();
		void shutdown() { cleanup(); }
		[[nodiscard]] auto waitIdle() -> std::expected<void, Error> { gpu.waitIdle(); return {}; }
		[[nodiscard]] bool initialized() const { return static_cast<bool>(gpu.device); }
		[[nodiscard]] auto captureFrameToPng(WindowTarget &target, const std::filesystem::path &output_path) -> std::expected<void, Error>;
		[[nodiscard]] auto captureFrameLinear(WindowTarget &target) -> std::expected<Vector<Vec4>, Error>;
		[[nodiscard]] WGPUTextureView textureView(std::size_t index) const;
		[[nodiscard]] std::uint64_t uploadedTextureGeneration(std::size_t index) const;
		[[nodiscard]] std::optional<Error> textureUploadError() const { return textureUploadError_; }
		[[nodiscard]] std::size_t gpuTextureCount() const;
		[[nodiscard]] std::size_t gpuMeshCount() const { return meshes_.size(); }
		[[nodiscard]] std::size_t gpuMaterialCount() const { return materials_.size(); }
		[[nodiscard]] std::size_t gpuMeshUploadCount() const { return meshUploadCount_; }
		[[nodiscard]] std::size_t gpuMaterialUploadCount() const { return materialUploadCount_; }

		// CPU shadow preparation (RendererShadowPrep.cpp) and diagnostics.
		void prepareShadowFrame(const Mat4 &cameraView, Scalar cameraVerticalFov, Scalar cameraAspect, Scalar cameraNear, Scalar cameraFar);
		[[nodiscard]] const FrameUniforms &frameUniforms() const { return frameUniforms_; }
		void recordShadowDepthSamples();
		void setGpuDebugReadback(bool enabled) { gpuDebugReadback_ = enabled; }
		[[nodiscard]] std::size_t sceneShadowLightMetaCount() const { return shadowLightMeta.size(); }
		[[nodiscard]] std::optional<ShadowLightMeta> sceneShadowLightMeta(std::size_t index) const {
			return index < shadowLightMeta.size() ? std::optional{shadowLightMeta[index]} : std::nullopt;
		}
		[[nodiscard]] bool validationActive() const { return initialized(); } ///< The uncaptured-error callback is always installed.
		[[nodiscard]] std::uint64_t validationErrorCount() const { return gpu.errorCount; }
		void setGpuTimingReadback(bool) {} ///< Browsers expose no in-encoder timestamps; diagnostics report CPU data only.
		[[nodiscard]] auto renderDiagnostics(WindowHandle window) const -> std::expected<Vector<std::pair<std::string, std::string>>, Error>;

		// Frame recording and presentation (RendererDraw.cpp).
		[[nodiscard]] auto renderFrame(WindowTarget &target) -> std::expected<FrameOutcome, Error>;

		/// @brief Stores GUI preparation, which reports whether the owning window has draw data.
		void setGuiPrepareSink(std::function<bool()> sink) { guiPrepare_ = std::move(sink); }
		/// @brief Stores the GUI recorder invoked inside the GUI pass.
		void setGuiRecordSink(std::function<void(WGPURenderPassEncoder)> sink) { guiRecord_ = std::move(sink); }
		/// @brief Vulkan application geometry cannot be recorded into WebGPU passes.
		[[nodiscard]] auto setNativeDraw(NativeDrawCallback) -> std::expected<void, Error> { return std::unexpected(Error::unsupported_feature); }
		void notifyNativeDrawChanged() {}

		/// @brief Replaces the renderer lights; geometry, materials, and textures come from the bound RenderScene.
		void loadScene(Scene nextScene) { scene = std::move(nextScene); shadowLightMeta.clear(); }
		/// @brief Borrows the CPU scene owned by RenderSystem.
		void bindRenderScene(RenderScene &renderScene) { renderScene_ = std::addressof(renderScene); }
		void markSceneResourcesDirty(bool = true) { sceneResourcesDirty_ = true; }
		void markMaterialsDirty() { sceneMaterialsDirty_ = true; }
		void invalidateProbes(bool = false, bool = false) {} ///< No probe GI in the webgpu engine.
		void markMeshDirty(RenderMeshHandle mesh) { sceneGeometryDirty_.insert(mesh); sceneResourcesDirty_ = true; }
		void clearScene() { loadScene(Scene{}); }

		void setCamera(Camera camera) { camera_ = std::move(camera); }
		[[nodiscard]] const Camera &camera() const { return camera_; }
		void setAtmosphere(AtmosphereSettings settings) { atmosphere_ = settings; }
		[[nodiscard]] AtmosphereSettings atmosphere() const { return atmosphere_; }
		void setDirectionalShadowDistance(Scalar distance) { directionalShadowDistance_ = distance; }
		[[nodiscard]] Scalar directionalShadowDistance() const { return directionalShadowDistance_; }
		void setSky(SkySettings settings) { sky_ = settings; }
		[[nodiscard]] SkySettings sky() const { return sky_; }
		void setAnimationTime(AnimationTime time) { animation_time_ = time; }
		void setBackgroundColor(LinearColor color) { backgroundColor_ = color; }
		[[nodiscard]] LinearColor backgroundColor() const { return backgroundColor_; }
		[[nodiscard]] auto setMaterialLighting(MaterialLighting mode) -> std::expected<void, Error> {
			if (mode != MaterialLighting::classic && mode != MaterialLighting::physically_based) { return std::unexpected(Error::invalid_argument); }
			materialLighting_ = mode;
			return {};
		}
		[[nodiscard]] MaterialLighting materialLighting() const { return materialLighting_; }
		/// @brief Borrows the skybox texture slot; the sky instance owns its lifetime.
		void setEnvironmentTexture(RenderTextureIndex texture) { environmentTexture_ = texture; lightingDirty_ = true; }
		[[nodiscard]] auto setRendererBackend(RendererBackend backend) -> std::expected<void, Error>;
		[[nodiscard]] RendererBackend rendererBackend() const { return backend_; }
		[[nodiscard]] auto setAntialiasing(Antialiasing mode) -> std::expected<void, Error>;
		[[nodiscard]] Antialiasing antialiasing() const { return antialiasing_; }
		[[nodiscard]] auto setToneMapping(ToneMapping settings) -> std::expected<void, Error>;
		[[nodiscard]] ToneMapping toneMapping() const { return toneMapping_; }
		[[nodiscard]] auto setGiSettings(GiSettings settings) -> std::expected<void, Error> { giSettings = settings; return {}; }
		[[nodiscard]] static constexpr bool smaaEnabled() { return false; }
		/// @brief The deferred backend draws its G-buffer with one sample even when 4x MSAA was requested.
		[[nodiscard]] std::uint32_t sampleCount() const { return antialiasing_ == Antialiasing::msaa4 && !usesDeferred() ? 4U : 1U; }

	private:
		/// @brief One resolved visible instance of the current window frame.
		struct DrawItem {
			std::uint32_t blades{}; ///< Number of GPU ribbon copies, zero for an ordinary draw.
			const GpuMesh *mesh{};
			std::uint32_t object{};     ///< Index into this frame's GpuObject buffer, passed as the first instance.
			std::uint32_t material{};   ///< Dense material slot, selecting its texture bind group.
			std::uint32_t culling{};    ///< Pipeline variant: CCW, mirrored CW, or double-sided.
			Bounds worldBounds{};       ///< World AABB; invalid bounds are never culled.
			bool castsShadow{}, sky{}, transparent{};
			Scalar distance{};          ///< Squared camera distance; transparent items draw far to near.
		};
		enum class Pass : std::uint8_t { shadow, forward_opaque, gbuffer, forward_transparent };

		[[nodiscard]] auto createTargetResources(WindowTarget &target) -> std::expected<void, Error>;
		[[nodiscard]] auto createPipelines() -> std::expected<void, Error>;
		[[nodiscard]] auto syncSceneResources() -> std::expected<void, Error>;
		[[nodiscard]] auto uploadSceneTextures() -> std::expected<void, Error>;
		void rebuildSceneMaterials();
		void ensureShadowCapacity();
		void updateLightingGroup();
		[[nodiscard]] GpuImage uploadTexture(const RenderTexture &texture);
		[[nodiscard]] GpuRenderPipeline scenePipeline(WGPUShaderModule module, const char *vertex, const char *fragment,
			std::span<const WGPUTextureFormat> colors, bool depthWrite, bool blended, std::uint32_t samples, WGPUPipelineLayout layout, bool shadow = false,
			bool colorWrites = true, WGPUFrontFace frontFace = WGPUFrontFace_CCW, bool doubleSided = false) const;
		[[nodiscard]] GpuRenderPipeline fullscreenPipeline(WGPUShaderModule module, const char *fragment, WGPUTextureFormat format, WGPUPipelineLayout layout) const;
		[[nodiscard]] GpuBindGroup postGroup(WGPUTextureView source) const;
		void drawItems(WGPURenderPassEncoder pass, std::span<const DrawItem> items, Pass kind, const Mat4 &clip);
		[[nodiscard]] std::vector<DrawItem> collectItems(const WindowTarget &target);
		[[nodiscard]] bool usesDeferred() const { return backend_ == RendererBackend::deferred; }
		[[nodiscard]] std::uint64_t textureGeneration(std::size_t index) const {
			return renderScene_ != nullptr && index < renderScene_->textures().size() ? renderScene_->textures()[index].generation : 0U;
		}

		RendererBackend backend_{RendererBackend::forward};
		FrameUniforms frameUniforms_{};
		Camera camera_{.position = {Vec3{zero(), static_cast<Scalar>(6.0), static_cast<Scalar>(9.0)}},
			.forward = {Vec3{zero(), static_cast<Scalar>(-5.0), static_cast<Scalar>(-9.0)}}};
		LinearColor backgroundColor_{.value = Vec3{static_cast<Scalar>(0.45), static_cast<Scalar>(0.70), one()}};
		MaterialLighting materialLighting_{MaterialLighting::classic};
		RenderTextureIndex environmentTexture_{kNoTexture};
		Antialiasing antialiasing_{Antialiasing::none};
		ToneMapping toneMapping_{};
		AtmosphereSettings atmosphere_{};
		Scalar directionalShadowDistance_{shadowDistance};
		SkySettings sky_{};
		AnimationTime animation_time_{};
		std::function<bool()> guiPrepare_{};
		std::function<void(WGPURenderPassEncoder)> guiRecord_{};
		RenderScene *renderScene_{nullptr};
		std::optional<Error> textureUploadError_{};

		// Shared GPU state.
		GpuBindGroupLayout sceneLayout_{}, lightingLayout_{}, materialLayout_{}, deferredLayout_{}, postLayout_{};
		GpuPipelineLayout shadowPipelineLayout_{}, scenePipelineLayout_{}, deferredPipelineLayout_{}, postPipelineLayout_{};
		std::array<GpuRenderPipeline, 3> forwardPipeline_{}, transparentPipeline_{}, transparentDepthPipeline_{}, gbufferPipeline_{}; ///< CCW, CW and double-sided scene variants.
		GpuRenderPipeline lightingPipeline_{}, shadowPipeline_{}, maskedShadowPipeline_{};
		GpuBindGroupLayout shadowSamplerLayout_{};
		GpuBindGroup shadowSamplerGroup_{};
		std::map<WGPUTextureFormat, std::array<GpuRenderPipeline, 2>> outputPipelines_{}; ///< Output and copy pipelines per surface format.
		std::map<WGPUTextureFormat, GpuRenderPipeline> mipPipelines_{};
		GpuShaderModule sceneShader_{}, deferredShader_{}, postShader_{};
		GpuSampler materialSampler_{}, shadowSampler_{}, linearClampSampler_{};
		GpuBuffer frameBuffer_{}, passBuffer_{}, objectBuffer_{}, materialBuffer_{}, outputSettings_{};
		std::uint64_t objectCapacity_{}, materialCapacity_{};
		GpuBindGroup sceneGroup_{}, lightingGroup_{};
		bool sceneGroupDirty_{true}, lightingDirty_{true};
		ShadowArray spotShadows_{}, directionalShadows_{}, pointShadows_{};
		GpuImage white_{};
		GpuMesh skyMesh_{};
		std::map<RenderMeshHandle, GpuMesh> meshes_{};
		std::vector<GpuImage> textures_{};               ///< Texture table, indexed like RenderScene's.
		std::vector<std::uint64_t> uploadedGenerations_{};
		std::vector<GpuMaterial> materials_{};
		// Material slots borrow groups from the current set of texture combinations.
		std::map<std::array<RenderTextureIndex,6>,GpuBindGroup> textureGroups_{};
		std::vector<WGPUBindGroup> materialGroups_{};
		std::map<RenderMaterialHandle, std::uint32_t> materialSlots_{};
		std::set<RenderMeshHandle> sceneGeometryDirty_{};
		std::vector<GpuObject> objects_{};
		std::size_t meshUploadCount_{}, materialUploadCount_{};
		bool sceneResourcesDirty_{true}, sceneMaterialsDirty_{true}, gpuDebugReadback_{false};
	};

} // namespace vve::webgpu

export namespace vve::webgpu::detail {

	/// @brief Up vector for lookAt that stays valid when the view direction is parallel to world +Y or -Y.
	[[nodiscard]] inline Vec3 stableUp(Vec3 direction) {
		const Scalar directionLength{length(direction)};
		const bool vertical = directionLength > zero() && std::abs(direction.y) > static_cast<Scalar>(0.999) * directionLength;
		return vertical ? Vec3{zero(), zero(), one()} : Vec3{zero(), one(), zero()};
	}

} // namespace vve::webgpu::detail
