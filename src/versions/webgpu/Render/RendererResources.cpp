module;
#include <SDL3/SDL_video.h>
#include <webgpu/webgpu.h>
#include "../shaders/webgpu_shared.h"
#include "wgsl_shaders.h" // Build-generated character arrays holding shaders/*.wgsl.

module VVEngine.WebGPU.Renderer;
import std;
import VVEngine.WebGPU.Types;
import VVEngine.WebGPU.RenderResources;
import VVEngine.WebGPU.Scene;

/// @file
/// @brief ForwardRenderer WebGPU resources: device and window bring-up, pipelines, scene upload and teardown.

namespace vve::webgpu {

	namespace {
		constexpr WGPUTextureFormat hdrFormat{WGPUTextureFormat_RGBA16Float};
		constexpr WGPUTextureFormat depthFormat{WGPUTextureFormat_Depth32Float};
		constexpr std::uint64_t passStride{256U}; ///< Dynamic uniform offset alignment; one slot per shadow matrix.

		/// @brief Inward unit cube carrying the physical sky behind all geometry.
		[[nodiscard]] std::pair<std::vector<RenderVertex>, std::vector<std::uint32_t>> skyCube() {
			std::vector<RenderVertex> vertices{};
			for (const auto corner : std::views::iota(0U, 8U)) {
				vertices.push_back({.position = Vec3{corner & 1U ? one() : -one(), corner & 2U ? one() : -one(), corner & 4U ? one() : -one()}});
			}
			return {vertices, {0, 1, 3, 0, 3, 2, 4, 6, 7, 4, 7, 5, 0, 4, 5, 0, 5, 1, 2, 3, 7, 2, 7, 6, 0, 2, 6, 0, 6, 4, 1, 5, 7, 1, 7, 3}};
		}
		[[nodiscard]] bool isSrgb(WGPUTextureFormat format) {
			return format == WGPUTextureFormat_BGRA8UnormSrgb || format == WGPUTextureFormat_RGBA8UnormSrgb;
		}
	} // namespace

	/// @brief Releases this window's images before its surface.
	void WindowTarget::cleanup() {
		outputGroup.reset(); copyGroup.reset(); deferredGroup.reset();
		depth = {}; hdr = {}; msaa = {}; msaaDepth = {}; ldr = {}; gbuffer = {};
		if (surface) { wgpuSurfaceUnconfigure(surface); }
		surface.reset();
		rendered = false;
	}

	/// @brief Selects forward or deferred before startup; hybrid GI needs raster probes the webgpu engine does not have.
	auto ForwardRenderer::setRendererBackend(RendererBackend backend) -> std::expected<void, Error> {
		if (backend != RendererBackend::forward && backend != RendererBackend::deferred && backend != RendererBackend::hybrid_gi) {
			return std::unexpected(Error::invalid_argument);
		}
		if (backend == backend_) { return {}; }
		if (backend == RendererBackend::hybrid_gi) {
			return std::unexpected(Error::unsupported_feature);
		}
		if (initialized()) { return std::unexpected(Error::already_initialized); }
		backend_ = backend;
		return {};
	}

	/// @brief Selects 4x multisampling before startup; only the forward backend uses it, and SMAA is not available.
	auto ForwardRenderer::setAntialiasing(Antialiasing mode) -> std::expected<void, Error> {
		if (mode != Antialiasing::none && mode != Antialiasing::msaa4 && mode != Antialiasing::smaa && mode != Antialiasing::msaa4_smaa) {
			return std::unexpected(Error::invalid_argument);
		}
		if (mode == Antialiasing::smaa || mode == Antialiasing::msaa4_smaa) {
			return std::unexpected(Error::unsupported_feature);
		}
		if (initialized()) { return std::unexpected(Error::already_initialized); }
		antialiasing_ = mode;
		return {};
	}

	/// @brief Validates and stores the display transform for the next frame.
	auto ForwardRenderer::setToneMapping(ToneMapping settings) -> std::expected<void, Error> {
		if ((settings.op != ToneMappingOperator::none && settings.op != ToneMappingOperator::khronos_neutral && settings.op != ToneMappingOperator::agx) ||
			!std::isfinite(settings.exposure) || settings.exposure <= 0 ||
			!std::isfinite(settings.contrast) || settings.contrast < 0 ||
			!std::isfinite(settings.saturation) || settings.saturation < 0) { return std::unexpected(Error::invalid_argument); }
		toneMapping_ = settings;
		return {};
	}

	/// @brief Creates the instance, the first surface, the device, the shared pipelines and the first window target.
	auto ForwardRenderer::init(SDL_Window *window, WindowHandle handle) -> std::expected<void, Error> {
		if (initialized()) { return addTarget(window, handle); }
		gpu.instance.reset(wgpuCreateInstance(nullptr));
		if (!gpu.instance || window == nullptr) { return std::unexpected(Error::platform_error); }
		auto surface = createSurface(gpu.instance, window);
		if (!surface || !gpu.create(surface)) {
			std::cerr << "[vve::webgpu] no WebGPU device\n";
			cleanup();
			return std::unexpected(Error::platform_error);
		}
		if (const auto result = createPipelines(); !result) { cleanup(); return result; }
		constexpr std::array white{std::byte{255U}, std::byte{255U}, std::byte{255U}, std::byte{255U}};
		white_ = uploadTexture(RenderTexture{.rgba8 = {white.begin(), white.end()}, .extent = {.width = 1U, .height = 1U}, .linear = true});
		const auto [skyVertices, skyIndices] = skyCube();
		skyMesh_.vertices = gpu.buffer(WGPUBufferUsage_Vertex, skyVertices.size() * sizeof(RenderVertex), skyVertices.data());
		skyMesh_.indices = gpu.buffer(WGPUBufferUsage_Index, skyIndices.size() * sizeof(std::uint32_t), skyIndices.data());
		skyMesh_.indexCount = static_cast<std::uint32_t>(skyIndices.size());
		std::vector<std::byte> passes(kShadowMatrixCount * passStride);
		for (std::uint32_t index{}; index < kShadowMatrixCount; ++index) { std::memcpy(passes.data() + index * passStride, &index, sizeof(index)); }
		passBuffer_ = gpu.buffer(WGPUBufferUsage_Uniform, passes.size(), passes.data());
		frameBuffer_ = gpu.buffer(WGPUBufferUsage_Uniform, sizeof(FrameUniforms));
		outputSettings_ = gpu.buffer(WGPUBufferUsage_Uniform, 16U);
		ensureShadowCapacity();
		auto &target = targets.emplace_back();
		target.handle = handle;
		target.window = window;
		target.guiWindow = true;
		target.surface = std::move(surface);
		if (const auto result = createTargetResources(target); !result) { cleanup(); return result; }
		std::clog << "[vve::webgpu] adapter=" << gpu.adapterName << " renderer=" << (usesDeferred() ? "deferred" : "forward")
			<< " samples=" << sampleCount() << '\n';
		return {};
	}

	/// @brief Adds a window that shares the device and pipelines.
	auto ForwardRenderer::addTarget(SDL_Window *window, WindowHandle handle) -> std::expected<void, Error> {
		if (!initialized()) { return init(window, handle); }
		auto &target = targets.emplace_back();
		target.handle = handle;
		target.window = window;
		target.surface = createSurface(gpu.instance, window);
		if (!target.surface) { targets.pop_back(); return std::unexpected(Error::platform_error); }
		if (const auto result = createTargetResources(target); !result) { targets.pop_back(); return result; }
		return {};
	}

	/// @brief Configures the surface at the window's pixel size and creates the matching attachments.
	auto ForwardRenderer::createTargetResources(WindowTarget &target) -> std::expected<void, Error> {
		int width{}, height{};
		SDL_GetWindowSizeInPixels(target.window, &width, &height);
		target.width = static_cast<std::uint32_t>(std::max(width, 1));
		target.height = static_cast<std::uint32_t>(std::max(height, 1));
		if (target.format == WGPUTextureFormat_Undefined) {
			WGPUSurfaceCapabilities capabilities = WGPU_SURFACE_CAPABILITIES_INIT;
			if (wgpuSurfaceGetCapabilities(target.surface, gpu.adapter, &capabilities) != WGPUStatus_Success || capabilities.formatCount == 0U) {
				return std::unexpected(Error::platform_error);
			}
			// The output pass encodes sRGB itself, so the GUI's authored sRGB colours stay correct on a UNORM target.
			const auto formats = std::span{capabilities.formats, capabilities.formatCount};
			const auto unorm = std::ranges::find_if(formats, [](WGPUTextureFormat format) {
				return format == WGPUTextureFormat_BGRA8Unorm || format == WGPUTextureFormat_RGBA8Unorm; });
			target.format = unorm != formats.end() ? *unorm : formats.front();
			const auto modes = std::span{capabilities.presentModes, capabilities.presentModeCount};
			target.presentMode = std::ranges::find(modes, WGPUPresentMode_Mailbox) != modes.end() ? WGPUPresentMode_Mailbox : WGPUPresentMode_Fifo;
			wgpuSurfaceCapabilitiesFreeMembers(capabilities);
			if (isSrgb(target.format)) { std::cerr << "[vve::webgpu] only sRGB surfaces: output is encoded twice\n"; }
		}
		WGPUSurfaceConfiguration configuration = WGPU_SURFACE_CONFIGURATION_INIT;
		configuration.device = gpu.device;
		configuration.format = target.format;
		configuration.usage = WGPUTextureUsage_RenderAttachment;
		configuration.width = target.width;
		configuration.height = target.height;
		configuration.presentMode = target.presentMode;
		wgpuSurfaceConfigure(target.surface, &configuration);

		const auto attachment = WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding;
		target.depth = gpu.image(target.width, target.height, depthFormat, attachment);
		target.hdr = gpu.image(target.width, target.height, hdrFormat, attachment | WGPUTextureUsage_CopySrc);
		target.ldr = gpu.image(target.width, target.height, target.format, attachment | WGPUTextureUsage_CopySrc);
		if (sampleCount() > 1U) {
			target.msaa = gpu.image(target.width, target.height, hdrFormat, WGPUTextureUsage_RenderAttachment, 1U, 1U, sampleCount());
			target.msaaDepth = gpu.image(target.width, target.height, depthFormat, WGPUTextureUsage_RenderAttachment, 1U, 1U, sampleCount());
		}
		for (auto &image : target.gbuffer) { image = gpu.image(target.width, target.height, hdrFormat, attachment); }
		target.outputGroup = postGroup(target.hdr.view);
		target.copyGroup = postGroup(target.ldr.view);
		const std::array deferred{bind(0, target.gbuffer[0].view.get()), bind(1, target.gbuffer[1].view.get()),
			bind(2, target.gbuffer[2].view.get()), bind(3, target.depth.view.get())};
		target.deferredGroup = makeGroup(gpu.device, deferredLayout_, deferred);
		target.rendered = false;
		if (!outputPipelines_.contains(target.format)) {
			outputPipelines_[target.format] = {fullscreenPipeline(postShader_, "outputMain", target.format, postPipelineLayout_),
				fullscreenPipeline(postShader_, "copyMain", target.format, postPipelineLayout_)};
		}
		return {};
	}

	/// @brief Sampled source, linear clamp sampler and output settings of one fullscreen pass.
	GpuBindGroup ForwardRenderer::postGroup(WGPUTextureView source) const {
		const std::array entries{bind(0, source), bind(1, linearClampSampler_.get()), bind(2, outputSettings_.get(), 16U)};
		return makeGroup(gpu.device, postLayout_, entries);
	}

	/// @brief Scene geometry pipeline: forward colour, G-buffer or depth-only shadows.
	GpuRenderPipeline ForwardRenderer::scenePipeline(WGPUShaderModule module, const char *vertex, const char *fragment,
		std::span<const WGPUTextureFormat> colors, bool depthWrite, bool blended, std::uint32_t samples, WGPUPipelineLayout layout, bool shadow,
		bool colorWrites, WGPUFrontFace frontFace, bool doubleSided) const {
		const std::array attributes{
			WGPUVertexAttribute{.format = WGPUVertexFormat_Float32x3, .offset = 0U, .shaderLocation = 0U},
			WGPUVertexAttribute{.format = WGPUVertexFormat_Float32x3, .offset = 12U, .shaderLocation = 1U},
			WGPUVertexAttribute{.format = WGPUVertexFormat_Float32x2, .offset = 24U, .shaderLocation = 2U},
			WGPUVertexAttribute{.format = WGPUVertexFormat_Float32x4, .offset = 32U, .shaderLocation = 3U}};
		static_assert(sizeof(RenderVertex) == 48U);
		WGPUVertexBufferLayout vertices = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
		vertices.stepMode = WGPUVertexStepMode_Vertex;
		vertices.arrayStride = sizeof(RenderVertex);
		vertices.attributeCount = attributes.size();
		vertices.attributes = attributes.data();
		WGPUBlendState blend{.color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_SrcAlpha, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
			.alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha}};
		std::array<WGPUColorTargetState, 3> targetStates{};
		for (std::size_t index{}; index < colors.size(); ++index) {
			targetStates[index] = WGPU_COLOR_TARGET_STATE_INIT;
			targetStates[index].format = colors[index];
			targetStates[index].blend = blended ? &blend : nullptr;
			targetStates[index].writeMask = colorWrites ? WGPUColorWriteMask_All : WGPUColorWriteMask_None;
		}
		WGPUFragmentState fragmentState = WGPU_FRAGMENT_STATE_INIT;
		fragmentState.module = module;
		fragmentState.entryPoint = gpuString(fragment == nullptr ? "" : fragment);
		fragmentState.targetCount = colors.size();
		fragmentState.targets = targetStates.data();
		WGPUDepthStencilState depthState = WGPU_DEPTH_STENCIL_STATE_INIT;
		depthState.format = depthFormat;
		depthState.depthWriteEnabled = depthWrite ? WGPUOptionalBool_True : WGPUOptionalBool_False;
		depthState.depthCompare = blended ? WGPUCompareFunction_LessEqual : WGPUCompareFunction_Less; // Blending passes the depth its own pre-pass wrote.
		if (shadow) { depthState.depthBias = 1; depthState.depthBiasSlopeScale = 1.75F; } // Raster bias against shadow acne.
		WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
		descriptor.layout = layout;
		descriptor.vertex.module = module;
		descriptor.vertex.entryPoint = gpuString(vertex);
		descriptor.vertex.bufferCount = 1U;
		descriptor.vertex.buffers = &vertices;
		descriptor.primitive.topology = WGPUPrimitiveTopology_TriangleList;
		descriptor.primitive.frontFace = frontFace;
		descriptor.primitive.cullMode = shadow || doubleSided ? WGPUCullMode_None : WGPUCullMode_Back;
		descriptor.depthStencil = &depthState;
		descriptor.multisample.count = samples;
		descriptor.fragment = fragment == nullptr ? nullptr : &fragmentState;
		return GpuRenderPipeline{wgpuDeviceCreateRenderPipeline(gpu.device, &descriptor)};
	}

	/// @brief Vertex-buffer-free triangle covering a single-sample target.
	GpuRenderPipeline ForwardRenderer::fullscreenPipeline(WGPUShaderModule module, const char *fragment, WGPUTextureFormat format, WGPUPipelineLayout layout) const {
		WGPUColorTargetState colorTarget = WGPU_COLOR_TARGET_STATE_INIT;
		colorTarget.format = format;
		WGPUFragmentState fragmentState = WGPU_FRAGMENT_STATE_INIT;
		fragmentState.module = module;
		fragmentState.entryPoint = gpuString(fragment);
		fragmentState.targetCount = 1U;
		fragmentState.targets = &colorTarget;
		WGPURenderPipelineDescriptor descriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
		descriptor.layout = layout;
		descriptor.vertex.module = module;
		descriptor.vertex.entryPoint = gpuString("fullscreenVertex");
		descriptor.fragment = &fragmentState;
		return GpuRenderPipeline{wgpuDeviceCreateRenderPipeline(gpu.device, &descriptor)};
	}

	/// @brief Compiles the WGSL modules and creates the shared layouts, samplers and pipelines of both backends.
	auto ForwardRenderer::createPipelines() -> std::expected<void, Error> {
		const auto vertexFragment = WGPUShaderStage_Vertex | WGPUShaderStage_Fragment;
		const std::array sceneEntries{bufferEntry(0, vertexFragment, WGPUBufferBindingType_Uniform),
			bufferEntry(1, vertexFragment, WGPUBufferBindingType_ReadOnlyStorage), bufferEntry(2, vertexFragment, WGPUBufferBindingType_ReadOnlyStorage),
			bufferEntry(3, WGPUShaderStage_Vertex, WGPUBufferBindingType_Uniform, true)};
		const std::array lightingEntries{textureEntry(0, WGPUTextureSampleType_Depth, WGPUTextureViewDimension_2DArray),
			textureEntry(1, WGPUTextureSampleType_Depth, WGPUTextureViewDimension_2DArray), textureEntry(2, WGPUTextureSampleType_Depth, WGPUTextureViewDimension_2DArray),
			samplerEntry(3, WGPUSamplerBindingType_Comparison), textureEntry(4, WGPUTextureSampleType_Float), samplerEntry(5, WGPUSamplerBindingType_Filtering)};
		std::array<WGPUBindGroupLayoutEntry, 6> materialEntries{};
		for (std::uint32_t index{}; index < materialEntries.size(); ++index) { materialEntries[index] = textureEntry(index, WGPUTextureSampleType_Float); }
		const std::array deferredEntries{textureEntry(0, WGPUTextureSampleType_Float), textureEntry(1, WGPUTextureSampleType_Float),
			textureEntry(2, WGPUTextureSampleType_Float), textureEntry(3, WGPUTextureSampleType_Depth)};
		const std::array postEntries{textureEntry(0, WGPUTextureSampleType_Float), samplerEntry(1, WGPUSamplerBindingType_Filtering),
			bufferEntry(2, WGPUShaderStage_Fragment, WGPUBufferBindingType_Uniform)};
		sceneLayout_ = makeLayout(gpu.device, sceneEntries);
		lightingLayout_ = makeLayout(gpu.device, lightingEntries);
		materialLayout_ = makeLayout(gpu.device, materialEntries);
		deferredLayout_ = makeLayout(gpu.device, deferredEntries);
		postLayout_ = makeLayout(gpu.device, postEntries);
		// A shadow pass cannot bind its own depth textures. Only the filtering
		// sampler is needed from group 1 when cutting holes through leaf cards.
		shadowSamplerLayout_ = makeLayout(gpu.device, std::array{samplerEntry(5, WGPUSamplerBindingType_Filtering)});
		const std::array<WGPUBindGroupLayout, 3> shadowGroups{sceneLayout_, shadowSamplerLayout_, materialLayout_};
		const std::array<WGPUBindGroupLayout, 3> sceneGroups{sceneLayout_, lightingLayout_, materialLayout_};
		const std::array<WGPUBindGroupLayout, 3> deferredGroups{sceneLayout_, lightingLayout_, deferredLayout_};
		const std::array<WGPUBindGroupLayout, 1> postGroups{postLayout_};
		shadowPipelineLayout_ = makePipelineLayout(gpu.device, shadowGroups);
		scenePipelineLayout_ = makePipelineLayout(gpu.device, sceneGroups);
		deferredPipelineLayout_ = makePipelineLayout(gpu.device, deferredGroups);
		postPipelineLayout_ = makePipelineLayout(gpu.device, postGroups);

		materialSampler_ = makeSampler(gpu.device, WGPUAddressMode_Repeat, WGPUFilterMode_Linear);
		linearClampSampler_ = makeSampler(gpu.device, WGPUAddressMode_ClampToEdge, WGPUFilterMode_Linear);
		shadowSampler_ = makeSampler(gpu.device, WGPUAddressMode_ClampToEdge, WGPUFilterMode_Linear, WGPUCompareFunction_LessEqual);

		const std::string common{commonWgsl}, lighting{lightingWgsl};
		sceneShader_ = gpu.shader(common + lighting + materialWgsl, "VVE scene");
		deferredShader_ = gpu.shader(common + lighting + deferredWgsl, "VVE deferred lighting");
		postShader_ = gpu.shader(postWgsl, "VVE output");
		if (!sceneShader_ || !deferredShader_ || !postShader_) { return std::unexpected(Error::platform_error); }

		const std::array hdr{hdrFormat};
		const std::array gbuffer{hdrFormat, hdrFormat, hdrFormat};
		// Material sidedness and composed model handedness select matching variants in every colour/depth pass.
		for (const auto variant : std::views::iota(0U, 3U)) {
			const auto frontFace = variant == 1U ? WGPUFrontFace_CW : WGPUFrontFace_CCW;
			const bool doubleSided = variant == 2U;
			forwardPipeline_[variant] = scenePipeline(sceneShader_, "vertexMain", "fragmentMain", hdr, true, false, sampleCount(), scenePipelineLayout_, false, true, frontFace, doubleSided);
			transparentPipeline_[variant] = scenePipeline(sceneShader_, "vertexMain", "fragmentMain", hdr, false, true, sampleCount(), scenePipelineLayout_, false, true, frontFace, doubleSided);
			transparentDepthPipeline_[variant] = scenePipeline(sceneShader_, "vertexMain", "opaqueDepthMain", hdr, true, false, sampleCount(), scenePipelineLayout_, false, false, frontFace, doubleSided);
			gbufferPipeline_[variant] = scenePipeline(sceneShader_, "vertexMain", "gbufferMain", gbuffer, true, false, 1U, scenePipelineLayout_, false, true, frontFace, doubleSided);
		}
		shadowSamplerGroup_ = makeGroup(gpu.device, shadowSamplerLayout_, std::array{bind(5,materialSampler_.get())});
		shadowPipeline_ = scenePipeline(sceneShader_, "shadowVertexMain", nullptr, {}, true, false, 1U, shadowPipelineLayout_, true);
		maskedShadowPipeline_ = scenePipeline(sceneShader_, "maskedShadowVertex", "maskedShadowFragment", {}, true, false, 1U, shadowPipelineLayout_, true);
		lightingPipeline_ = fullscreenPipeline(deferredShader_, "lightingMain", hdrFormat, deferredPipelineLayout_);
		for (const auto format : {WGPUTextureFormat_RGBA8Unorm, WGPUTextureFormat_RGBA8UnormSrgb}) {
			mipPipelines_[format] = fullscreenPipeline(postShader_, "downsampleMain", format, postPipelineLayout_);
		}
		for (const auto *variants : {&forwardPipeline_, &transparentPipeline_, &transparentDepthPipeline_, &gbufferPipeline_}) {
			if (std::ranges::any_of(*variants, [](const auto &pipeline) { return !pipeline; })) { return std::unexpected(Error::platform_error); }
		}
		if (!shadowPipeline_ || !maskedShadowPipeline_ || !lightingPipeline_) {
			return std::unexpected(Error::platform_error);
		}
		return {};
	}

	/// @brief Uploads RGBA8 pixels (sRGB colour or linear data) and renders the mip chain from level zero.
	GpuImage ForwardRenderer::uploadTexture(const RenderTexture &texture) {
		const auto width = std::max(texture.extent.width, 1U), height = std::max(texture.extent.height, 1U);
		const auto levels = static_cast<std::uint32_t>(std::bit_width(std::max(width, height)));
		const auto format = texture.linear ? WGPUTextureFormat_RGBA8Unorm : WGPUTextureFormat_RGBA8UnormSrgb;
		auto image = gpu.image(width, height, format, WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst |
			(levels > 1U ? WGPUTextureUsage_RenderAttachment : WGPUTextureUsage_None), 1U, levels);
		WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
		destination.texture = image.texture;
		WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
		layout.bytesPerRow = 4U * width;
		layout.rowsPerImage = height;
		const WGPUExtent3D extent{.width = width, .height = height, .depthOrArrayLayers = 1U};
		wgpuQueueWriteTexture(gpu.queue, &destination, texture.rgba8.data(), texture.rgba8.size(), &layout, &extent);
		if (levels == 1U) { return image; }
		GpuCommandEncoder encoder{wgpuDeviceCreateCommandEncoder(gpu.device, nullptr)};
		for (std::uint32_t level = 1U; level < levels; ++level) {
			const auto source = GpuContext::view(image.texture, WGPUTextureViewDimension_2D, 0U, 1U, level - 1U, 1U);
			const auto destinationView = GpuContext::view(image.texture, WGPUTextureViewDimension_2D, 0U, 1U, level, 1U);
			const auto group = postGroup(source);
			WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
			color.view = destinationView;
			color.loadOp = WGPULoadOp_Clear;
			color.storeOp = WGPUStoreOp_Store;
			WGPURenderPassDescriptor passDescriptor = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
			passDescriptor.colorAttachmentCount = 1U;
			passDescriptor.colorAttachments = &color;
			GpuRenderPass pass{wgpuCommandEncoderBeginRenderPass(encoder, &passDescriptor)};
			wgpuRenderPassEncoderSetPipeline(pass, mipPipelines_.at(format));
			wgpuRenderPassEncoderSetBindGroup(pass, 0U, group, 0U, nullptr);
			wgpuRenderPassEncoderDraw(pass, 3U, 1U, 0U, 0U);
			wgpuRenderPassEncoderEnd(pass);
		}
		GpuCommandBuffer commands{wgpuCommandEncoderFinish(encoder, nullptr)};
		const WGPUCommandBuffer submitted = commands;
		wgpuQueueSubmit(gpu.queue, 1U, &submitted);
		return image;
	}

	/// @brief Uploads changed texture slots; WebGPU keeps replaced textures alive until submitted work no longer uses them.
	auto ForwardRenderer::uploadSceneTextures() -> std::expected<void, Error> {
		if (renderScene_ == nullptr) { return {}; }
		const auto count = renderScene_->textures().size();
		textures_.resize(std::max(textures_.size(), count));
		uploadedGenerations_.resize(textures_.size());
		for (std::size_t index{}; index < textures_.size(); ++index) {
			const auto generation = textureGeneration(index);
			if (uploadedGenerations_[index] == generation) { continue; }
			textures_[index] = {};
			if (generation != 0U) {
				const auto source = renderScene_->textureForUpload(static_cast<RenderTextureIndex>(index));
				if (!source) { textureUploadError_ = source.error(); return std::unexpected(source.error()); }
				textures_[index] = uploadTexture(**source);
			}
			uploadedGenerations_[index] = generation;
			// A slot may now name a different view. Drop cached combinations
			// before rebuilding the material slots that borrow their handles.
			textureGroups_.clear();
			sceneMaterialsDirty_ = lightingDirty_ = true;
		}
		return {};
	}

	/// @brief Rebuilds dense slots while sharing unchanged texture bindings across materials and frames.
	void ForwardRenderer::rebuildSceneMaterials() {
		materials_.clear();
		materialGroups_.clear();
		materialSlots_.clear();
		const auto view = [this](RenderTextureIndex index) {
			return index < textures_.size() && textures_[index].view ? textures_[index].view.get() : white_.view.get();
		};
		const auto present = [this](RenderTextureIndex index) { return index < textures_.size() && textures_[index].view ? index : kNoTexture; };
		auto previous = std::move(textureGroups_);
		textureGroups_.clear();
		const auto addGroup = [&](const std::array<RenderTextureIndex, 6> &maps) {
			auto [it, fresh] = textureGroups_.try_emplace(maps);
			if (fresh) {
				if (auto cached = previous.find(maps); cached != previous.end()) {
					it->second = std::move(cached->second);
				} else {
					std::array<WGPUBindGroupEntry, 6> entries{};
					for (std::uint32_t binding{}; binding < entries.size(); ++binding) { entries[binding] = bind(binding, view(maps[binding])); }
					it->second = makeGroup(gpu.device, materialLayout_, entries);
				}
			}
			materialGroups_.push_back(it->second.get());
		};
		if (renderScene_ != nullptr) {
			for (const RenderMaterial &material : renderScene_->materials()) {
				materialSlots_.emplace(material.handle, static_cast<std::uint32_t>(materials_.size()));
				const std::array maps{material.base_color_texture_index, material.normal_texture_index, material.metalness_texture_index,
					material.roughness_texture_index, material.emissive_texture_index, material.ambient_occlusion_texture_index};
				materials_.push_back(GpuMaterial{
					.baseColorFactor = Vec4{material.base_color.value.x, material.base_color.value.y, material.base_color.value.z, material.opacity},
					.emissiveFactor = Vec4{material.emissive.value.x, material.emissive.value.y, material.emissive.value.z, static_cast<Scalar>(material.alpha_mode)},
					.baseColorTexture = present(maps[0]), .normalTexture = present(maps[1]), .metalnessTexture = present(maps[2]),
					.roughnessTexture = present(maps[3]), .emissiveTexture = present(maps[4]), .ambientOcclusionTexture = present(maps[5]),
					.roughnessFactor = material.roughness, .metalnessFactor = material.metalness, .alphaCutoff = material.alpha_cutoff,
					.sidedness = material.double_sided ? (*material.double_sided ? VVE_MATERIAL_DOUBLE_SIDED : VVE_MATERIAL_SINGLE_SIDED) : VVE_MATERIAL_LEGACY_SIDED});
				addGroup(maps);
			}
		}
		addGroup({kNoTexture, kNoTexture, kNoTexture, kNoTexture, kNoTexture, kNoTexture}); // Last group: the physical sky's.
		if (materialCapacity_ < std::max<std::size_t>(materials_.size(), 1U)) {
			materialCapacity_ = std::bit_ceil(std::max<std::uint64_t>(materials_.size(), 16U));
			materialBuffer_ = gpu.buffer(WGPUBufferUsage_Storage, materialCapacity_ * sizeof(GpuMaterial));
			sceneGroupDirty_ = true;
		}
		if (!materials_.empty()) { gpu.write(materialBuffer_, 0U, materials_.data(), materials_.size() * sizeof(GpuMaterial)); }
		++materialUploadCount_;
	}

	/// @brief Brings GPU meshes, textures and materials in line with the CPU scene.
	auto ForwardRenderer::syncSceneResources() -> std::expected<void, Error> {
		const bool texturesChanged = renderScene_ != nullptr && (renderScene_->textures().size() > textures_.size() ||
			std::ranges::any_of(std::views::iota(std::size_t{}, textures_.size()), [this](std::size_t index) {
				return uploadedGenerations_[index] != textureGeneration(index); }));
		if (texturesChanged) {
			if (const auto result = uploadSceneTextures(); !result) { return result; }
		}
		if (sceneMaterialsDirty_) { rebuildSceneMaterials(); sceneMaterialsDirty_ = false; }
		if (!sceneResourcesDirty_ || renderScene_ == nullptr) { return {}; }
		std::set<RenderMeshHandle> live{};
		for (const RenderInstance &instance : renderScene_->instances()) { live.insert(instance.mesh); }
		std::erase_if(meshes_, [&live](const auto &entry) { return !live.contains(entry.first); });
		for (const RenderMeshHandle handle : live) {
			const bool uploaded = meshes_.contains(handle);
			if (uploaded && !sceneGeometryDirty_.contains(handle)) { continue; }
			const RenderMesh *mesh = renderScene_->findMesh(handle);
			if (mesh == nullptr || !mesh->vertices) { continue; }
			auto &gpuMesh = meshes_[handle];
			const auto &vertices = *mesh->vertices;
			// Edited positions keep their buffer when the size matches; queue order protects frames already submitted.
			if (uploaded && wgpuBufferGetSize(gpuMesh.vertices) >= vertices.size() * sizeof(RenderVertex)) {
				gpu.write(gpuMesh.vertices, 0U, vertices.data(), vertices.size() * sizeof(RenderVertex));
			} else {
				gpuMesh.vertices = gpu.buffer(WGPUBufferUsage_Vertex, vertices.size() * sizeof(RenderVertex), vertices.data());
			}
			if (!uploaded) {
				gpuMesh.indices = gpu.buffer(WGPUBufferUsage_Index, mesh->indices.size() * sizeof(std::uint32_t), mesh->indices.data());
				gpuMesh.indexCount = static_cast<std::uint32_t>(mesh->indices.size());
			}
			gpuMesh.localBox = {};
			for (const auto &vertex : vertices) {
				const auto &p = vertex.position;
				if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) { gpuMesh.localBox = {}; break; }
				gpuMesh.localBox.minimum.value = gpuMesh.localBox.valid ? min(gpuMesh.localBox.minimum.value, p) : p;
				gpuMesh.localBox.maximum.value = gpuMesh.localBox.valid ? max(gpuMesh.localBox.maximum.value, p) : p;
				gpuMesh.localBox.valid = true;
			}
			++meshUploadCount_;
		}
		sceneGeometryDirty_.clear();
		sceneResourcesDirty_ = false;
		return {};
	}

	/// @brief Grows each shadow array to the packed light count (at least one layer, so the bind group is always valid).
	void ForwardRenderer::ensureShadowCapacity() {
		const auto grow = [this](ShadowArray &shadows, std::uint32_t layers) {
			layers = std::max(layers, 1U);
			if (shadows.layers.size() >= layers) { return; }
			shadows.image = gpu.image(ShadowArray::resolution, ShadowArray::resolution, depthFormat,
				WGPUTextureUsage_RenderAttachment | WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopySrc, layers, 1U, 1U, true);
			shadows.layers.clear();
			for (std::uint32_t layer{}; layer < layers; ++layer) {
				shadows.layers.push_back(GpuContext::view(shadows.image.texture, WGPUTextureViewDimension_2D, layer, 1U));
			}
			lightingDirty_ = true;
		};
		grow(spotShadows_, frameUniforms_.activeSpotLightCount);
		grow(directionalShadows_, frameUniforms_.activeDirectionalLightCount * static_cast<std::uint32_t>(kNumShadowCascades));
		grow(pointShadows_, frameUniforms_.activePointLightCount * static_cast<std::uint32_t>(pointShadowFaceCount));
	}

	/// @brief Rebinds shadow arrays, the sky panorama and samplers after any of them changed.
	void ForwardRenderer::updateLightingGroup() {
		if (!lightingDirty_) { return; }
		const bool panorama = environmentTexture_ < textures_.size() && textures_[environmentTexture_].view;
		const std::array entries{bind(0, spotShadows_.image.view.get()), bind(1, directionalShadows_.image.view.get()), bind(2, pointShadows_.image.view.get()),
			bind(3, shadowSampler_.get()), bind(4, panorama ? textures_[environmentTexture_].view.get() : white_.view.get()), bind(5, materialSampler_.get())};
		lightingGroup_ = makeGroup(gpu.device, lightingLayout_, entries);
		lightingDirty_ = false;
	}

	/// @brief Returns a texture slot's view once its current pixels are on the GPU, else null.
	WGPUTextureView ForwardRenderer::textureView(std::size_t index) const {
		return index < textures_.size() && uploadedGenerations_[index] == textureGeneration(index) ? textures_[index].view.get() : nullptr;
	}
	std::uint64_t ForwardRenderer::uploadedTextureGeneration(std::size_t index) const {
		return index < uploadedGenerations_.size() ? uploadedGenerations_[index] : 0U;
	}
	std::size_t ForwardRenderer::gpuTextureCount() const {
		return static_cast<std::size_t>(std::ranges::count_if(textures_, [](const GpuImage &image) { return static_cast<bool>(image.view); }));
	}

	/// @brief Releases windows, scene resources and the device; renderer settings survive for a later start.
	void ForwardRenderer::cleanup() {
		if (gpu.device) { gpu.waitIdle(); }
		targets.clear();
		meshes_.clear(); textures_.clear(); uploadedGenerations_.clear(); materials_.clear(); materialGroups_.clear(); textureGroups_.clear(); materialSlots_.clear();
		skyMesh_ = {}; white_ = {}; spotShadows_ = {}; directionalShadows_ = {}; pointShadows_ = {};
		sceneGroup_.reset(); lightingGroup_.reset();
		frameBuffer_.reset(); passBuffer_.reset(); objectBuffer_.reset(); materialBuffer_.reset(); outputSettings_.reset();
		objectCapacity_ = materialCapacity_ = 0U;
		outputPipelines_.clear(); mipPipelines_.clear();
		for (auto *variants : {&forwardPipeline_, &transparentPipeline_, &transparentDepthPipeline_, &gbufferPipeline_}) {
			for (auto &pipeline : *variants) { pipeline.reset(); }
		}
		lightingPipeline_.reset(); shadowPipeline_.reset(); maskedShadowPipeline_.reset();
		shadowSamplerGroup_.reset(); shadowSamplerLayout_.reset();
		sceneShader_.reset(); deferredShader_.reset(); postShader_.reset();
		materialSampler_.reset(); shadowSampler_.reset(); linearClampSampler_.reset();
		shadowPipelineLayout_.reset(); scenePipelineLayout_.reset(); deferredPipelineLayout_.reset(); postPipelineLayout_.reset();
		sceneLayout_.reset(); lightingLayout_.reset(); materialLayout_.reset(); deferredLayout_.reset(); postLayout_.reset();
		gpu.queue.reset(); gpu.device.reset(); gpu.adapter.reset(); gpu.instance.reset();
		sceneResourcesDirty_ = sceneMaterialsDirty_ = sceneGroupDirty_ = lightingDirty_ = true;
	}

} // namespace vve::webgpu
