module;
#include <SDL3/SDL.h>
#include <imgui.h>
#include <webgpu/webgpu.h>
#include "wgsl_shaders.h"

module VVEngine.WebGPU;
import std;
import :Gui;
import VVEngine.WebGPU.Gpu;

/// @file
/// @brief Dear ImGui renderer for WebGPU: draw lists in growing buffers, one bind group per texture view, scissored draws.

namespace vve::webgpu {

	/// @brief Device objects of the GUI pass; texture bind groups are cached per view.
	struct GuiSystem::Renderer {
		WGPUDevice device{};
		WGPUQueue queue{};
		GpuBindGroupLayout commonLayout{}, textureLayout{};
		GpuPipelineLayout pipelineLayout{};
		GpuRenderPipeline pipeline{};
		GpuSampler sampler{};
		GpuBuffer uniforms{}, vertices{}, indices{};
		std::uint64_t vertexCapacity{}, indexCapacity{};
		GpuBindGroup common{};
		GpuImage font{};
		std::map<WGPUTextureView, GpuBindGroup> textures{};

		/// @brief Queue-ordered upload into a buffer grown to a power of two; copies need four-byte sizes.
		void upload(GpuBuffer &buffer, std::uint64_t &capacity, WGPUBufferUsage usage, const std::vector<std::byte> &bytes) {
			if (capacity < bytes.size()) {
				capacity = std::bit_ceil(std::max<std::uint64_t>(bytes.size(), 4096U));
				WGPUBufferDescriptor descriptor = WGPU_BUFFER_DESCRIPTOR_INIT;
				descriptor.usage = usage | WGPUBufferUsage_CopyDst;
				descriptor.size = capacity;
				buffer.reset(wgpuDeviceCreateBuffer(device, &descriptor));
			}
			wgpuQueueWriteBuffer(queue, buffer, 0U, bytes.data(), bytes.size());
		}

		/// @brief Bind group of one texture view, created on first use.
		WGPUBindGroup texture(WGPUTextureView view) {
			auto &group = textures[view];
			if (!group) {
				const std::array entries{bind(0, view)};
				group = makeGroup(device, textureLayout, entries);
			}
			return group;
		}
	};

	GuiSystem::GuiSystem() = default;
	GuiSystem::~GuiSystem() = default;

	/// @brief Creates the pipeline for the output format and uploads the font atlas; needs the SDL backend first.
	auto GuiSystem::initWebGpu(WGPUDevice device, WGPUQueue queue, WGPUTextureFormat format) -> std::expected<void, Error> {
		if (device == nullptr || queue == nullptr) { return std::unexpected(Error::invalid_argument); }
		if (!sdlBackendReady_) { return std::unexpected(Error::not_initialized); }
		if (renderer_) { return {}; }
		auto state = std::make_unique<Renderer>();
		state->device = device;
		state->queue = queue;
		const std::array commonEntries{bufferEntry(0, WGPUShaderStage_Vertex, WGPUBufferBindingType_Uniform),
			samplerEntry(1, WGPUSamplerBindingType_Filtering)};
		const std::array textureEntries{textureEntry(0, WGPUTextureSampleType_Float)};
		state->commonLayout = makeLayout(device, commonEntries);
		state->textureLayout = makeLayout(device, textureEntries);
		const std::array<WGPUBindGroupLayout, 2> groups{state->commonLayout, state->textureLayout};
		state->pipelineLayout = makePipelineLayout(device, groups);

		WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
		source.code = gpuString(guiWgsl);
		WGPUShaderModuleDescriptor shaderDescriptor = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
		shaderDescriptor.nextInChain = &source.chain;
		const GpuShaderModule shader{wgpuDeviceCreateShaderModule(device, &shaderDescriptor)};
		const std::array attributes{
			WGPUVertexAttribute{.format = WGPUVertexFormat_Float32x2, .offset = offsetof(ImDrawVert, pos), .shaderLocation = 0U},
			WGPUVertexAttribute{.format = WGPUVertexFormat_Float32x2, .offset = offsetof(ImDrawVert, uv), .shaderLocation = 1U},
			WGPUVertexAttribute{.format = WGPUVertexFormat_Unorm8x4, .offset = offsetof(ImDrawVert, col), .shaderLocation = 2U}};
		WGPUVertexBufferLayout vertexLayout = WGPU_VERTEX_BUFFER_LAYOUT_INIT;
		vertexLayout.stepMode = WGPUVertexStepMode_Vertex;
		vertexLayout.arrayStride = sizeof(ImDrawVert);
		vertexLayout.attributeCount = attributes.size();
		vertexLayout.attributes = attributes.data();
		WGPUBlendState blend{.color = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_SrcAlpha, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha},
			.alpha = {.operation = WGPUBlendOperation_Add, .srcFactor = WGPUBlendFactor_One, .dstFactor = WGPUBlendFactor_OneMinusSrcAlpha}};
		WGPUColorTargetState colorTarget = WGPU_COLOR_TARGET_STATE_INIT;
		colorTarget.format = format;
		colorTarget.blend = &blend;
		WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
		fragment.module = shader;
		fragment.entryPoint = gpuString("guiFragment");
		fragment.targetCount = 1U;
		fragment.targets = &colorTarget;
		WGPURenderPipelineDescriptor pipelineDescriptor = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
		pipelineDescriptor.layout = state->pipelineLayout;
		pipelineDescriptor.vertex.module = shader;
		pipelineDescriptor.vertex.entryPoint = gpuString("guiVertex");
		pipelineDescriptor.vertex.bufferCount = 1U;
		pipelineDescriptor.vertex.buffers = &vertexLayout;
		pipelineDescriptor.fragment = &fragment;
		state->pipeline.reset(wgpuDeviceCreateRenderPipeline(device, &pipelineDescriptor));

		state->sampler = makeSampler(device, WGPUAddressMode_ClampToEdge, WGPUFilterMode_Linear);
		WGPUBufferDescriptor uniformDescriptor = WGPU_BUFFER_DESCRIPTOR_INIT;
		uniformDescriptor.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
		uniformDescriptor.size = 16U;
		state->uniforms.reset(wgpuDeviceCreateBuffer(device, &uniformDescriptor));
		const std::array commonGroup{bind(0, state->uniforms.get(), 16U), bind(1, state->sampler.get())};
		state->common = makeGroup(device, state->commonLayout, commonGroup);

		// Font atlas: authored sRGB bytes on a UNORM texture reach the UNORM output unchanged.
		unsigned char *pixels{};
		int width{}, height{};
		ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
		WGPUTextureDescriptor textureDescriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
		textureDescriptor.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
		textureDescriptor.size = {.width = static_cast<std::uint32_t>(width), .height = static_cast<std::uint32_t>(height), .depthOrArrayLayers = 1U};
		textureDescriptor.format = WGPUTextureFormat_RGBA8Unorm;
		state->font.texture.reset(wgpuDeviceCreateTexture(device, &textureDescriptor));
		state->font.view.reset(wgpuTextureCreateView(state->font.texture, nullptr));
		WGPUTexelCopyTextureInfo destination = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
		destination.texture = state->font.texture;
		WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
		layout.bytesPerRow = static_cast<std::uint32_t>(width) * 4U;
		layout.rowsPerImage = static_cast<std::uint32_t>(height);
		wgpuQueueWriteTexture(queue, &destination, pixels, static_cast<std::size_t>(width) * height * 4U, &layout, &textureDescriptor.size);
		ImGui::GetIO().Fonts->SetTexID(reinterpret_cast<ImTextureID>(state->font.view.get()));
		if (!state->pipeline || !state->font.view) { return std::unexpected(Error::platform_error); }
		renderer_ = std::move(state);
		return {};
	}

	/// @brief Releases the GUI's device objects; HUD views belong to the renderer's texture table.
	auto GuiSystem::shutdownWebGpu() -> void {
		renderer_.reset();
		for (auto &image : images_) { image.second.second = nullptr; }
	}

	/// @brief Records prepared draw data into the output pass without invoking the callback again.
	auto GuiSystem::record(WGPURenderPassEncoder pass) -> void {
		const ImDrawData *data = ready() ? ImGui::GetDrawData() : nullptr;
		if (data == nullptr || data->TotalVtxCount == 0 || data->DisplaySize.x <= 0.0F || data->DisplaySize.y <= 0.0F) { return; }
		auto &state = *renderer_;
		std::vector<std::byte> vertices{}, indices{};
		for (const ImDrawList *list : data->CmdLists) {
			const auto *vertexBytes = reinterpret_cast<const std::byte *>(list->VtxBuffer.Data);
			const auto *indexBytes = reinterpret_cast<const std::byte *>(list->IdxBuffer.Data);
			vertices.insert(vertices.end(), vertexBytes, vertexBytes + list->VtxBuffer.Size * sizeof(ImDrawVert));
			indices.insert(indices.end(), indexBytes, indexBytes + list->IdxBuffer.Size * sizeof(ImDrawIdx));
		}
		indices.resize((indices.size() + 3U) & ~std::size_t{3U});
		state.upload(state.vertices, state.vertexCapacity, WGPUBufferUsage_Vertex, vertices);
		state.upload(state.indices, state.indexCapacity, WGPUBufferUsage_Index, indices);
		const float left = data->DisplayPos.x, right = left + data->DisplaySize.x, top = data->DisplayPos.y, bottom = top + data->DisplaySize.y;
		const std::array<float, 4> projection{2.0F / (right - left), 2.0F / (top - bottom), (right + left) / (left - right), (top + bottom) / (bottom - top)};
		wgpuQueueWriteBuffer(state.queue, state.uniforms, 0U, projection.data(), sizeof(projection));

		wgpuRenderPassEncoderSetPipeline(pass, state.pipeline);
		wgpuRenderPassEncoderSetBindGroup(pass, 0U, state.common, 0U, nullptr);
		wgpuRenderPassEncoderSetVertexBuffer(pass, 0U, state.vertices, 0U, vertices.size());
		wgpuRenderPassEncoderSetIndexBuffer(pass, state.indices, sizeof(ImDrawIdx) == 2U ? WGPUIndexFormat_Uint16 : WGPUIndexFormat_Uint32, 0U, indices.size());
		const ImVec2 scale = data->FramebufferScale;
		const float width = data->DisplaySize.x * scale.x, height = data->DisplaySize.y * scale.y;
		std::uint32_t firstVertex{}, firstIndex{};
		for (const ImDrawList *list : data->CmdLists) {
			for (const ImDrawCmd &command : list->CmdBuffer) {
				if (command.UserCallback != nullptr) { continue; } // The engine's GUI uses no custom draw callbacks.
				const float x0 = std::max((command.ClipRect.x - data->DisplayPos.x) * scale.x, 0.0F);
				const float y0 = std::max((command.ClipRect.y - data->DisplayPos.y) * scale.y, 0.0F);
				const float x1 = std::min((command.ClipRect.z - data->DisplayPos.x) * scale.x, width);
				const float y1 = std::min((command.ClipRect.w - data->DisplayPos.y) * scale.y, height);
				if (x1 <= x0 || y1 <= y0) { continue; }
				wgpuRenderPassEncoderSetScissorRect(pass, static_cast<std::uint32_t>(x0), static_cast<std::uint32_t>(y0),
					static_cast<std::uint32_t>(x1 - x0), static_cast<std::uint32_t>(y1 - y0));
				const auto view = reinterpret_cast<WGPUTextureView>(command.GetTexID());
				wgpuRenderPassEncoderSetBindGroup(pass, 1U, state.texture(view != nullptr ? view : state.font.view.get()), 0U, nullptr);
				wgpuRenderPassEncoderDrawIndexed(pass, command.ElemCount, 1U, firstIndex + command.IdxOffset,
					static_cast<std::int32_t>(firstVertex + command.VtxOffset), 0U);
			}
			firstVertex += static_cast<std::uint32_t>(list->VtxBuffer.Size);
			firstIndex += static_cast<std::uint32_t>(list->IdxBuffer.Size);
		}
		wgpuRenderPassEncoderSetScissorRect(pass, 0U, 0U, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height));
	}

} // namespace vve::webgpu
