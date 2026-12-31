module;
#include <SDL3/SDL_video.h>
#include <webgpu/webgpu.h>
#include <stb_image_write.h>
#include "../shaders/webgpu_shared.h"

module VVEngine.WebGPU.Renderer;
import std;
import VVEngine.WebGPU.Types;
import VVEngine.WebGPU.RenderResources;
import VVEngine.WebGPU.Scene;

/// @file
/// @brief ForwardRenderer frame: shadow layers, forward or deferred scene passes, output transform, GUI, presentation and captures.

namespace vve::webgpu {

	namespace {
		// Factor the six-step surface sky integral in lighting.wgsl into
		// direction-independent RGB weights. Recompute for each camera so that
		// altitude, weather and light changes never use another view's cache.
		// The sky dome still integrates its actual ray in the fragment shader.
		void prepareSkyLight(FrameUniforms &frame, float height) {
			constexpr float radius = 6.36e6F, pi = std::numbers::pi_v<float>;
			constexpr std::array coefficients{5.8e-6F, 13.6e-6F, 33.1e-6F};
			const auto path = [](float h, float mu) {
				return radius * (std::sqrt(mu * mu + 2.F * (60000.F - h) / radius) - mu);
			};
			const auto along = [](float h, float mu, float t) { return h + t * mu + .5F * t * t / radius; };
			const auto sun = frame.skySun;
			const auto layer = frame.cloudLayer;
			const float up = std::max(sun.y, 0.F);
			const float haze = 1.2e-5F * frame.skyParams.x;
			const float diffuse = std::clamp(sun.y + .1F, 0.F, 1.F) / (pi * (1.F + .25F * layer.w * layer.y));
			const float h = std::max(height, 0.F);
			for (float mu : {1.e-4F, 1.F}) {
				std::array<float, 3> depth{}, ray{}, mie{}, ambient{};
				float previous = 0;
				for (int i = 1; i <= 6; ++i) {
					const float t = path(h, mu) * float(i * i) / 36.F;
					const float y = along(h, mu, .5F * (previous + t));
					const float dt = t - previous;
					previous = t;
					float sunRay = 0, sunMie = 0, last = 0;
					for (int j = 1; j <= 4; ++j) {
						const float end = path(y, up) * float(j * j) / 16.F;
						const float altitude = along(y, up, .5F * (last + end));
						sunRay += std::exp(-altitude / 8000.F) * (end - last);
						sunMie += std::exp(-altitude / 1200.F) * (end - last);
						last = end;
					}
					const float cover = y <= layer.x + layer.y ? layer.z * layer.z : 0.F;
					const float aerosol = haze * std::exp(-y / 1200.F);
					const float density = std::exp(-y / 8000.F);
					for (unsigned k = 0; k < 3; ++k) {
						const float r = coefficients[k] * density;
						const float energy = sun.w * dt * std::exp(-depth[k] - coefficients[k] * sunRay - haze * sunMie / .9F);
						ray[k] += energy * r * (1.F - cover);
						mie[k] += energy * aerosol * (1.F - cover);
						ambient[k] += energy * (r + aerosol) * cover * diffuse;
						depth[k] += (r + aerosol / .9F) * dt;
					}
				}
				if (mu < 1.F) {
					frame.skyRayleigh = {ray[0], ray[1], ray[2], 0};
					frame.skyMie = {mie[0], mie[1], mie[2], 0};
					frame.skyDiffuse = {ambient[0], ambient[1], ambient[2], 0};
				} else {
					const float r = 3.F / (16.F * pi) * (1.F + sun.y * sun.y) + .05F;
					const float m = .36F / (4.F * pi * std::pow(1.64F - 1.6F * sun.y, 1.5F)) + .05F;
					const auto zenith = [&](unsigned k) { return ray[k] * r + mie[k] * m + ambient[k]; };
					frame.skyZenith = {zenith(0), zenith(1), zenith(2), 0};
				}
			}
		}

		/// Allow for ribbon rotation and a gust at the tip of a metre-scale blade.
		[[nodiscard]] Bounds meadowBounds(Bounds box) {
			const Vec3 margin{.65F, .25F, .65F};
			box.minimum.value = subtract(box.minimum.value, margin);
			box.maximum.value = add(box.maximum.value, margin);
			return box;
		}

		constexpr std::uint32_t passStride{256U}; ///< Dynamic offset of one shadow matrix index in the pass buffer.

		/// @brief Encloses an affine-transformed mesh, including rotations and negative/nonuniform scales.
		[[nodiscard]] Bounds worldBounds(const Bounds &box, const Mat4 &model) {
			if (!box.valid) { return {}; }
			Bounds result{};
			for (const auto corner : std::views::iota(0U, 8U)) {
				const Vec4 local{corner & 1U ? box.maximum.value.x : box.minimum.value.x, corner & 2U ? box.maximum.value.y : box.minimum.value.y,
					corner & 4U ? box.maximum.value.z : box.minimum.value.z, one()};
				const auto position = multiply(model, local);
				const Vec3 point{position.x, position.y, position.z};
				if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) { return {}; }
				result.minimum.value = result.valid ? min(result.minimum.value, point) : point;
				result.maximum.value = result.valid ? max(result.maximum.value, point) : point;
				result.valid = true;
			}
			return result;
		}

		/// @brief Encloses a camera-facing sprite in every orientation.
		[[nodiscard]] Bounds spriteBounds(const Bounds &box, const Mat4 &model) {
			if (!box.valid) { return {}; }
			const Scalar scale = std::max(length(Vec3{model[0][0], model[0][1], model[0][2]}), length(Vec3{model[1][0], model[1][1], model[1][2]}));
			const Scalar radius = scale * std::max(length(box.minimum.value), length(box.maximum.value));
			const Vec3 centre{model[3][0], model[3][1], model[3][2]};
			return {.minimum = {subtract(centre, Vec3{radius, radius, radius})}, .maximum = {add(centre, Vec3{radius, radius, radius})}, .valid = true};
		}

		/// @brief Inward planes from Vulkan clip inequalities: -w <= x,y <= w and 0 <= z <= w.
		[[nodiscard]] std::array<Vec4, 6U> frustumPlanes(const Mat4 &matrix) {
			std::array<Vec4, 4U> rows{};
			for (const auto row : std::views::iota(0, 4)) { rows[row] = {matrix[0][row], matrix[1][row], matrix[2][row], matrix[3][row]}; }
			return {add(rows[3], rows[0]), subtract(rows[3], rows[0]), add(rows[3], rows[1]), subtract(rows[3], rows[1]), rows[2], subtract(rows[3], rows[2])};
		}

		/// @brief Rejects only boxes strictly outside a plane; unknown boxes stay drawable.
		[[nodiscard]] bool intersectsFrustum(const Bounds &box, const std::array<Vec4, 6U> &planes) {
			if (!box.valid) { return true; }
			for (const auto &plane : planes) {
				const Scalar x = plane.x * (plane.x >= zero() ? box.maximum.value.x : box.minimum.value.x);
				const Scalar y = plane.y * (plane.y >= zero() ? box.maximum.value.y : box.minimum.value.y);
				const Scalar z = plane.z * (plane.z >= zero() ? box.maximum.value.z : box.minimum.value.z);
				const Scalar tolerance = 32 * std::numeric_limits<Scalar>::epsilon() * (std::abs(x) + std::abs(y) + std::abs(z) + std::abs(plane.w) + one());
				if (x + y + z + plane.w < -tolerance) { return false; }
			}
			return true;
		}

		/// @brief Colour attachment that clears to a colour, or keeps (loads) the previous contents.
		[[nodiscard]] WGPURenderPassColorAttachment colorAttachment(WGPUTextureView view, std::optional<WGPUColor> clear, WGPUTextureView resolve = nullptr) {
			WGPURenderPassColorAttachment attachment = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
			attachment.view = view;
			attachment.resolveTarget = resolve;
			attachment.loadOp = clear ? WGPULoadOp_Clear : WGPULoadOp_Load;
			attachment.storeOp = resolve != nullptr ? WGPUStoreOp_Discard : WGPUStoreOp_Store;
			attachment.clearValue = clear.value_or(WGPUColor{});
			return attachment;
		}

		/// @brief Begins a render pass on colour attachments and an optional depth attachment.
		[[nodiscard]] GpuRenderPass beginPass(WGPUCommandEncoder encoder, std::span<const WGPURenderPassColorAttachment> colors,
			WGPUTextureView depth = nullptr, bool clearDepth = true, bool storeDepth = true) {
			WGPURenderPassDepthStencilAttachment depthAttachment = WGPU_RENDER_PASS_DEPTH_STENCIL_ATTACHMENT_INIT;
			depthAttachment.view = depth;
			depthAttachment.depthLoadOp = clearDepth ? WGPULoadOp_Clear : WGPULoadOp_Load;
			depthAttachment.depthStoreOp = storeDepth ? WGPUStoreOp_Store : WGPUStoreOp_Discard;
			depthAttachment.depthClearValue = 1.0F;
			WGPURenderPassDescriptor descriptor = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
			descriptor.colorAttachmentCount = colors.size();
			descriptor.colorAttachments = colors.data();
			descriptor.depthStencilAttachment = depth != nullptr ? &depthAttachment : nullptr;
			return GpuRenderPass{wgpuCommandEncoderBeginRenderPass(encoder, &descriptor)};
		}
	} // namespace

	/// @brief Resolves visible instances once per window frame and fills this frame's object buffer.
	auto ForwardRenderer::collectItems(const WindowTarget &target) -> std::vector<DrawItem> {
		std::vector<DrawItem> items{};
		objects_.clear();
		const Vec3 eye{(target.camera ? *target.camera : camera_).position.value};
		const auto add = [&](const GpuMesh &mesh, GpuObject object, std::uint32_t material, DrawItem item) {
			item.mesh = &mesh;
			item.object = static_cast<std::uint32_t>(objects_.size());
			item.material = material;
			objects_.push_back(object);
			items.push_back(item);
		};
		if (renderScene_ != nullptr) {
			for (const RenderInstance &instance : renderScene_->instances()) {
				if (!instance.visible || instance.terrain || (instance.sky && sky_.enabled)) { continue; } // The physical sky replaces a panorama.
				const auto mesh = meshes_.find(instance.mesh);
				const auto material = materialSlots_.find(instance.material);
				if (mesh == meshes_.end() || material == materialSlots_.end()) { continue; }
				const bool blended = materials_[material->second].emissiveFactor.w == static_cast<Scalar>(AlphaMode::blend);
				const auto &model = instance.world_transform;
				// Sprite vertices use camera-facing positive lengths, so model reflection does not reverse their quad.
				const bool mirrored = !instance.sprite && dot(cross(Vec3{model[0]}, Vec3{model[1]}), Vec3{model[2]}) < zero();
				const auto culling = materials_[material->second].sidedness == VVE_MATERIAL_DOUBLE_SIDED ? 2U : mirrored ? 1U : 0U;
				const bool transparent = blended || instance.opacity < one() || instance.sprite;
				const std::uint32_t flags{(instance.unlit ? objectFlag::unlit : 0U) | (instance.sky ? objectFlag::sky : 0U) |
					(instance.foliage ? objectFlag::foliage : 0U) | (instance.grass_blades ? objectFlag::grass : 0U) |
					(instance.sprite ? objectFlag::sprite : 0U) | (instance.waves.w != zero() ? objectFlag::water : 0U)};
				const Vec3 position{instance.world_transform[3][0], instance.world_transform[3][1], instance.world_transform[3][2]};
				DrawItem item{.blades = instance.grass_blades, .culling = culling, .worldBounds = instance.sky ? Bounds{} : instance.sprite ? spriteBounds(mesh->second.localBox, instance.world_transform)
						: worldBounds((instance.grass_blades || instance.foliage) ? meadowBounds(mesh->second.localBox) : mesh->second.localBox, instance.world_transform),
					.castsShadow = instance.casts_shadow && !transparent && !instance.sky, .sky = instance.sky, .transparent = transparent,
					.distance = lengthSquared(subtract(position, eye))};
				if (instance.waves.w != zero() && item.worldBounds.valid) {
					item.worldBounds.minimum.value.y -= instance.waves.x;
					item.worldBounds.maximum.value.y += instance.waves.x;
				}
				add(mesh->second, GpuObject{.model = instance.world_transform, .materialIndex = material->second, .flags = flags,
					.opacity = instance.opacity, .waves = instance.waves}, material->second, item);
			}
		}
		if (sky_.enabled) {
			add(skyMesh_, GpuObject{.flags = objectFlag::sky}, static_cast<std::uint32_t>(materialGroups_.size() - 1U), DrawItem{.sky = true});
		}
		// Solid by mesh, then sky, then transparent far to near.
		const auto group = [](const DrawItem &item) { return item.transparent ? 2 : item.sky ? 1 : 0; };
		std::ranges::sort(items, [&group](const DrawItem &left, const DrawItem &right) {
			if (group(left) != group(right)) { return group(left) < group(right); }
			return left.transparent ? left.distance > right.distance : std::less<const GpuMesh *>{}(left.mesh, right.mesh);
		});
		if (objectCapacity_ < std::max<std::size_t>(objects_.size(), 1U)) {
			objectCapacity_ = std::bit_ceil(std::max<std::uint64_t>(objects_.size(), 64U));
			objectBuffer_ = gpu.buffer(WGPUBufferUsage_Storage, objectCapacity_ * sizeof(GpuObject));
			sceneGroupDirty_ = true;
		}
		if (!objects_.empty()) { gpu.write(objectBuffer_, 0U, objects_.data(), objects_.size() * sizeof(GpuObject)); }
		return items;
	}

	/// @brief Records the items of one pass with frustum culling; the caller binds the pass's pipeline and bind groups 0 and 1.
	void ForwardRenderer::drawItems(WGPURenderPassEncoder pass, std::span<const DrawItem> items, Pass kind, const Mat4 &clip) {
		const auto planes = frustumPlanes(clip);
		const GpuMesh *boundMesh{};
		WGPURenderPipeline boundPipeline{};
		WGPUBindGroup boundGroup{};
		const auto skipped = [&](const DrawItem &item) {
			const bool opaque = !item.sky && !item.transparent;
			return (kind == Pass::shadow && !item.castsShadow) || (kind == Pass::gbuffer && !opaque) ||
				(kind == Pass::forward_transparent && opaque) || !intersectsFrustum(item.worldBounds, planes);
		};
		const auto draw = [&](const DrawItem &item, bool depthOnly = false) {
			if (kind == Pass::shadow) {
				const bool masked = materials_[item.material].emissiveFactor.w == static_cast<Scalar>(AlphaMode::mask);
				const WGPURenderPipeline pipeline = masked ? maskedShadowPipeline_.get() : shadowPipeline_.get();
				if (boundPipeline != pipeline) {
					wgpuRenderPassEncoderSetPipeline(pass, pipeline);
					boundPipeline = pipeline;
				}
			} else {
				const auto &variants = depthOnly ? transparentDepthPipeline_ : item.transparent ? transparentPipeline_
					: kind == Pass::gbuffer ? gbufferPipeline_ : forwardPipeline_;
				const WGPURenderPipeline pipeline = variants[item.culling];
				if (boundPipeline != pipeline) {
					wgpuRenderPassEncoderSetPipeline(pass, pipeline);
					boundPipeline = pipeline;
				}
			}
			if (boundGroup != materialGroups_[item.material]) {
				boundGroup = materialGroups_[item.material];
				wgpuRenderPassEncoderSetBindGroup(pass, 2U, boundGroup, 0U, nullptr);
			}
			if (boundMesh != item.mesh) {
				wgpuRenderPassEncoderSetVertexBuffer(pass, 0U, item.mesh->vertices, 0U, WGPU_WHOLE_SIZE);
				wgpuRenderPassEncoderSetIndexBuffer(pass, item.mesh->indices, WGPUIndexFormat_Uint32, 0U, WGPU_WHOLE_SIZE);
				boundMesh = item.mesh;
			}
			wgpuRenderPassEncoderDrawIndexed(pass, item.mesh->indexCount, item.blades ? item.blades : 1U, 0U, 0,
				16U * item.object + (item.blades ? 1U : 0U)); // Low nibble is the blade, zero for regular objects.
		};
		bool blending{};
		for (const auto &item : items) {
			if (skipped(item)) { continue; }
			if (kind != Pass::shadow && item.transparent && !blending) {
				// Opaque texels of blended surfaces write depth first, so sorting whole objects by their origins
				// cannot let a translucent surface cover what lies in front of it.
				for (const auto &blended : items) { if (blended.transparent && !skipped(blended)) { draw(blended, true); } }
				blending = true;
			}
			draw(item);
		}
	}

	/// @brief Renders and presents one window; a minimized, resized or busy surface skips the frame.
	auto ForwardRenderer::renderFrame(WindowTarget &target) -> std::expected<FrameOutcome, Error> {
		int width{}, height{};
		SDL_GetWindowSizeInPixels(target.window, &width, &height);
		if (width <= 0 || height <= 0) { return FrameOutcome::skipped; }
		if (static_cast<std::uint32_t>(width) != target.width || static_cast<std::uint32_t>(height) != target.height) {
			if (const auto result = createTargetResources(target); !result) { return std::unexpected(result.error()); }
		}
		textureUploadError_.reset();
		if (const auto result = syncSceneResources(); !result) { return std::unexpected(result.error()); }

		const Camera &camera = target.camera ? *target.camera : camera_;
		const Mat4 cameraView{lookAt(camera.position.value, add(camera.position.value, camera.forward.value), detail::stableUp(camera.forward.value))};
		prepareShadowFrame(cameraView, camera.fov_y.radians, static_cast<Scalar>(target.width) / static_cast<Scalar>(target.height),
			camera.clip.near_plane, camera.clip.far_plane);
		ensureShadowCapacity();
		if (gpuDebugReadback_) { recordShadowDepthSamples(); } else { shadowDepthSamples.clear(); }
		frameUniforms_.inverseViewProjection = inverse(multiply(frameUniforms_.projection, frameUniforms_.view));
		frameUniforms_.viewport = {static_cast<float>(target.width), static_cast<float>(target.height), 0, 0};
		const auto haze = atmosphere_.color.value;
		frameUniforms_.fogColorDensity = {haze.x, haze.y, haze.z, atmosphere_.density};
		frameUniforms_.fogHeightTime = {atmosphere_.base_height, atmosphere_.height_falloff, static_cast<float>(animation_time_.seconds), 0};
		frameUniforms_.distanceMist = {atmosphere_.distance_mist_start, atmosphere_.distance_mist_end, 0, 0};
		frameUniforms_.environmentLighting.x = environmentTexture_ < textures_.size() && textures_[environmentTexture_].view ? zero() : -one();
		if (sky_.enabled) {
			// The first lit directional light is the sun; without one the sky is lit from straight above and shows no disk.
			const auto lights = std::span{frameUniforms_.directionalLightDirections}.first(frameUniforms_.activeDirectionalLightCount);
			const auto sun = std::ranges::find_if(lights, [](const Vec4 &light) { return light.w == zero(); });
			const Vec3 towardsSun = sun == lights.end() ? Vec3{zero(), one(), zero()} : normalize(Vec3{-sun->x, -sun->y, -sun->z});
			const auto drift = [this](Scalar wind) { return static_cast<float>(std::fmod(-wind * animation_time_.seconds, 1.5e6)); };
			frameUniforms_.skySun = {towardsSun.x, towardsSun.y, towardsSun.z, sky_.intensity * 15.0F};
			frameUniforms_.skyParams = {sky_.haze, sun == lights.end() ? zero() : sky_.sun_size * 0.00465F, static_cast<float>(sun - lights.begin()), 0};
			frameUniforms_.cloudLayer = {sky_.cloud_base, sky_.cloud_thickness, sky_.cloud_coverage, sky_.cloud_density * 0.04F};
			frameUniforms_.cloudWind = {drift(sky_.wind.x), drift(sky_.wind.y), sky_.cloud_shadow_strength, sky_.sun_shadow_floor};
			prepareSkyLight(frameUniforms_, camera.position.value.y);
		}
		gpu.write(frameBuffer_, 0U, &frameUniforms_, sizeof(FrameUniforms));
		const std::array<std::uint32_t, 4> output{std::bit_cast<std::uint32_t>(static_cast<float>(toneMapping_.exposure)),
			static_cast<std::uint32_t>(toneMapping_.op),
			std::bit_cast<std::uint32_t>(float(toneMapping_.contrast)), std::bit_cast<std::uint32_t>(float(toneMapping_.saturation))};
		gpu.write(outputSettings_, 0U, output.data(), sizeof(output));
		const auto items = collectItems(target);
		updateLightingGroup();
		if (sceneGroupDirty_) {
			const std::array entries{bind(0, frameBuffer_.get(), sizeof(FrameUniforms)), bind(1, objectBuffer_.get()), bind(2, materialBuffer_.get()),
				bind(3, passBuffer_.get(), sizeof(std::uint32_t) * 4U)};
			sceneGroup_ = makeGroup(gpu.device, sceneLayout_, entries);
			sceneGroupDirty_ = false;
		}
		const bool drawGui = target.guiWindow && guiPrepare_ && guiRecord_ && guiPrepare_();

		WGPUSurfaceTexture surfaceTexture = WGPU_SURFACE_TEXTURE_INIT;
		wgpuSurfaceGetCurrentTexture(target.surface, &surfaceTexture);
		GpuTexture presented{surfaceTexture.texture};
		if (surfaceTexture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
			surfaceTexture.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
			if (surfaceTexture.status == WGPUSurfaceGetCurrentTextureStatus_Error) { return std::unexpected(Error::platform_error); }
			target.width = 0U; // Outdated, lost or busy: reconfigure on the next frame.
			return FrameOutcome::skipped;
		}
		const auto surfaceView = GpuContext::view(presented, WGPUTextureViewDimension_2D);

		GpuCommandEncoder encoder{wgpuDeviceCreateCommandEncoder(gpu.device, nullptr)};
		// Shadow layers: one depth pass per spot light, cascade and cube face, shared by every window.
		const auto shadowLayers = [&](ShadowArray &shadows, std::uint32_t lights, std::uint32_t layersPerLight, std::size_t matrixBase, std::span<const Vec4> directions) {
			for (std::uint32_t light{}; light < lights; ++light) {
				if (!directions.empty() && directions[light].w != zero()) { continue; }
				for (std::uint32_t face{}; face < layersPerLight; ++face) {
					const std::uint32_t layer{light * layersPerLight + face};
					const auto matrix = static_cast<std::uint32_t>(matrixBase + layer);
					auto pass = beginPass(encoder, {}, shadows.layers[layer]);
					wgpuRenderPassEncoderSetBindGroup(pass, 1U, shadowSamplerGroup_, 0U, nullptr);
					const std::uint32_t offset{matrix * passStride};
					wgpuRenderPassEncoderSetBindGroup(pass, 0U, sceneGroup_, 1U, &offset);
					drawItems(pass, items, Pass::shadow, frameUniforms_.shadowViewProjs[matrix]);
					wgpuRenderPassEncoderEnd(pass);
				}
			}
		};
		shadowLayers(directionalShadows_, frameUniforms_.activeDirectionalLightCount, kNumShadowCascades, kShadowMatrixDirBase, frameUniforms_.directionalLightDirections);
		shadowLayers(spotShadows_, frameUniforms_.activeSpotLightCount, 1U, kShadowMatrixSpotBase, frameUniforms_.spotLightDirections);
		shadowLayers(pointShadows_, frameUniforms_.activePointLightCount, pointShadowFaceCount, kShadowMatrixPointBase, {});

		const Mat4 viewProjection = multiply(frameUniforms_.projection, frameUniforms_.view);
		const WGPUColor background{backgroundColor_.value.x, backgroundColor_.value.y, backgroundColor_.value.z, 1.0};
		const std::uint32_t zeroOffset{};
		const auto bindScene = [&](WGPURenderPassEncoder pass) {
			wgpuRenderPassEncoderSetBindGroup(pass, 0U, sceneGroup_, 1U, &zeroOffset);
			wgpuRenderPassEncoderSetBindGroup(pass, 1U, lightingGroup_, 0U, nullptr);
		};
		if (usesDeferred()) {
			{ // Opaque attributes and depth.
				const std::array colors{colorAttachment(target.gbuffer[0].view, WGPUColor{}), colorAttachment(target.gbuffer[1].view, WGPUColor{}),
					colorAttachment(target.gbuffer[2].view, WGPUColor{})};
				auto pass = beginPass(encoder, colors, target.depth.view);
				bindScene(pass);
				drawItems(pass, items, Pass::gbuffer, viewProjection);
				wgpuRenderPassEncoderEnd(pass);
			}
			{ // Fullscreen lighting; empty pixels keep the background.
				const std::array colors{colorAttachment(target.hdr.view, background)};
				auto pass = beginPass(encoder, colors);
				wgpuRenderPassEncoderSetPipeline(pass, lightingPipeline_);
				bindScene(pass);
				wgpuRenderPassEncoderSetBindGroup(pass, 2U, target.deferredGroup, 0U, nullptr);
				wgpuRenderPassEncoderDraw(pass, 3U, 1U, 0U, 0U);
				wgpuRenderPassEncoderEnd(pass);
			}
			{ // Sky and transparent surfaces over the lit image, tested against the G-buffer depth.
				const std::array colors{colorAttachment(target.hdr.view, std::nullopt)};
				auto pass = beginPass(encoder, colors, target.depth.view, false, false);
				bindScene(pass);
				drawItems(pass, items, Pass::forward_transparent, viewProjection);
				wgpuRenderPassEncoderEnd(pass);
			}
		} else {
			const bool multisampled = sampleCount() > 1U;
			const std::array colors{multisampled ? colorAttachment(target.msaa.view, background, target.hdr.view) : colorAttachment(target.hdr.view, background)};
			auto pass = beginPass(encoder, colors, multisampled ? target.msaaDepth.view : target.depth.view, true, false);
			bindScene(pass);
			drawItems(pass, items, Pass::forward_opaque, viewProjection);
			wgpuRenderPassEncoderEnd(pass);
		}
		const auto &[outputPipeline, copyPipeline] = outputPipelines_.at(target.format);
		{ // Display transform into the output image, then the GUI on top of it.
			const std::array colors{colorAttachment(target.ldr.view, WGPUColor{0.0, 0.0, 0.0, 1.0})};
			auto pass = beginPass(encoder, colors);
			wgpuRenderPassEncoderSetPipeline(pass, outputPipeline);
			wgpuRenderPassEncoderSetBindGroup(pass, 0U, target.outputGroup, 0U, nullptr);
			wgpuRenderPassEncoderDraw(pass, 3U, 1U, 0U, 0U);
			if (drawGui) { guiRecord_(pass); }
			wgpuRenderPassEncoderEnd(pass);
		}
		{ // The kept output image serves captures; the window gets a copy.
			const std::array colors{colorAttachment(surfaceView, WGPUColor{})};
			auto pass = beginPass(encoder, colors);
			wgpuRenderPassEncoderSetPipeline(pass, copyPipeline);
			wgpuRenderPassEncoderSetBindGroup(pass, 0U, target.copyGroup, 0U, nullptr);
			wgpuRenderPassEncoderDraw(pass, 3U, 1U, 0U, 0U);
			wgpuRenderPassEncoderEnd(pass);
		}
		GpuCommandBuffer commands{wgpuCommandEncoderFinish(encoder, nullptr)};
		const WGPUCommandBuffer submitted = commands;
		wgpuQueueSubmit(gpu.queue, 1U, &submitted);
#ifndef __EMSCRIPTEN__
		wgpuSurfacePresent(target.surface); // The browser presents the canvas when control returns to it.
#endif
		target.rendered = true;
		if (gpuDebugReadback_) {
			for (auto &sample : shadowDepthSamples) {
				const ShadowArray &shadows = sample.light_type == 1U ? spotShadows_ : sample.light_type == 2U ? pointShadows_ : directionalShadows_;
				if (sample.layer >= shadows.layers.size()) { continue; }
				const auto depth = gpu.readTexture(shadows.image.texture, ShadowArray::resolution, ShadowArray::resolution, 4U, sample.layer);
				if (depth.empty()) { continue; }
				const auto texel = [](float ndc) {
					return static_cast<std::uint32_t>(std::clamp(static_cast<int>((ndc * 0.5F + 0.5F) * ShadowArray::resolution), 0, static_cast<int>(ShadowArray::resolution) - 1));
				};
				sample.pixel_x = texel(sample.light_ndc.x);
				sample.pixel_y = texel(sample.light_ndc.y);
				std::memcpy(&sample.gpu_depth, depth.data() + (std::size_t{sample.pixel_y} * ShadowArray::resolution + sample.pixel_x) * 4U, 4U);
				sample.has_gpu = true;
				sample.error = std::abs(sample.expected_depth - sample.gpu_depth);
				sample.shadow_factor = sample.light_ndc.z - sample.bias > sample.gpu_depth ? occludedShadowFactor : 1.0F;
			}
		}
		return FrameOutcome::presented;
	}

	/// @brief Writes the last presented frame (output encoding, GUI included) as an opaque RGBA PNG.
	auto ForwardRenderer::captureFrameToPng(WindowTarget &target, const std::filesystem::path &output_path) -> std::expected<void, Error> {
		if (!target.rendered) { return std::unexpected(Error::missing_object); }
		if (const auto parent = output_path.parent_path(); !parent.empty()) {
			auto error = std::error_code{};
			std::filesystem::create_directories(parent, error);
			if (error) { return std::unexpected(Error::io_error); }
		}
		auto pixels = gpu.readTexture(target.ldr.texture, target.width, target.height, 4U);
		if (pixels.empty()) { return std::unexpected(Error::platform_error); }
		const bool bgra = target.format == WGPUTextureFormat_BGRA8Unorm || target.format == WGPUTextureFormat_BGRA8UnormSrgb;
		for (std::size_t offset{}; offset < pixels.size(); offset += 4U) {
			if (bgra) { std::swap(pixels[offset], pixels[offset + 2U]); }
			pixels[offset + 3U] = std::byte{255U};
		}
		const auto path = output_path.string();
		return stbi_write_png(path.c_str(), static_cast<int>(target.width), static_cast<int>(target.height), 4, pixels.data(),
			static_cast<int>(target.width * 4U)) != 0 ? std::expected<void, Error>{} : std::unexpected(Error::io_error);
	}

	/// @brief Reads the last frame's linear HDR colour, before tone mapping and GUI.
	auto ForwardRenderer::captureFrameLinear(WindowTarget &target) -> std::expected<Vector<Vec4>, Error> {
		if (!target.rendered) { return std::unexpected(Error::missing_object); }
		const auto bytes = gpu.readTexture(target.hdr.texture, target.width, target.height, 8U);
		if (bytes.empty()) { return std::unexpected(Error::platform_error); }
		const auto half = [](std::uint16_t bits) {
			const auto exponent = (bits >> 10U) & 31U, mantissa = bits & 1023U;
			const float value = exponent == 0U ? std::ldexp(float(mantissa), -24) : exponent == 31U ? std::numeric_limits<float>::infinity()
				: std::ldexp(1.F + float(mantissa) / 1024.F, int(exponent) - 15);
			return (bits & 32768U) != 0U ? -value : value;
		};
		Vector<Vec4> pixels(std::size_t{target.width} * target.height);
		for (std::size_t index{}; index < pixels.size(); ++index) {
			std::array<std::uint16_t, 4> texel{};
			std::memcpy(texel.data(), bytes.data() + index * 8U, 8U);
			pixels[index] = Vec4{half(texel[0]), half(texel[1]), half(texel[2]), half(texel[3])};
		}
		return pixels;
	}

	/// @brief Adapter, backend and sample count of a rendered window.
	auto ForwardRenderer::renderDiagnostics(WindowHandle window) const -> std::expected<Vector<std::pair<std::string, std::string>>, Error> {
		if (std::ranges::find(targets, window, &WindowTarget::handle) == targets.end()) { return std::unexpected(Error::invalid_handle); }
		return Vector<std::pair<std::string, std::string>>{{"api", "webgpu"}, {"adapter", gpu.adapterName},
			{"renderer", usesDeferred() ? "deferred" : "forward"}, {"samples", std::to_string(sampleCount())}};
	}

} // namespace vve::webgpu
