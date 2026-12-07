module;
#include <SDL3/SDL.h>
#include <webgpu/webgpu.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

module VVEngine.WebGPU.Gpu;
import std;

/// @file
/// @brief WebGPU device bring-up, resource helpers, blocking waits and window surfaces.

namespace vve::webgpu {

	/// @brief Lets pending callbacks run until done() holds: the browser needs a yield (ASYNCIFY), native backends a poll.
	void gpuWait(WGPUInstance instance, const std::function<bool()> &done) {
		while (!done()) {
#ifdef __EMSCRIPTEN__
			emscripten_sleep(1);
#else
			wgpuInstanceProcessEvents(instance);
			if (!done()) { std::this_thread::yield(); }
#endif
		}
	}

	bool GpuContext::create(WGPUSurface compatibleSurface) {
		if (!instance) { return false; }
		WGPURequestAdapterOptions options = WGPU_REQUEST_ADAPTER_OPTIONS_INIT;
		options.powerPreference = WGPUPowerPreference_HighPerformance;
		options.compatibleSurface = compatibleSurface;
		bool done{};
		WGPURequestAdapterCallbackInfo adapterCallback = WGPU_REQUEST_ADAPTER_CALLBACK_INFO_INIT;
		adapterCallback.mode = WGPUCallbackMode_AllowSpontaneous;
		adapterCallback.callback = [](WGPURequestAdapterStatus status, WGPUAdapter result, WGPUStringView message, void *self, void *flag) {
			if (status == WGPURequestAdapterStatus_Success) { static_cast<GpuContext *>(self)->adapter.reset(result); }
			else { std::cerr << "[vve::webgpu] no adapter: " << gpuString(message) << '\n'; }
			*static_cast<bool *>(flag) = true;
		};
		adapterCallback.userdata1 = this;
		adapterCallback.userdata2 = &done;
		wgpuInstanceRequestAdapter(instance, &options, adapterCallback);
		gpuWait(instance, [&done] { return done; });
		if (!adapter) { return false; }

		WGPUAdapterInfo info = WGPU_ADAPTER_INFO_INIT;
		if (wgpuAdapterGetInfo(adapter, &info) == WGPUStatus_Success) {
			adapterName = gpuString(info.device);
			wgpuAdapterInfoFreeMembers(info);
		}
		WGPULimits supported = WGPU_LIMITS_INIT;
		if (wgpuAdapterGetLimits(adapter, &supported) != WGPUStatus_Success) { return false; }
		// The frame uniforms and the shared shadow-layer passes need more than the default limits on some backends.
		WGPULimits required = WGPU_LIMITS_INIT;
		required.maxTextureArrayLayers = supported.maxTextureArrayLayers;
		required.maxUniformBufferBindingSize = supported.maxUniformBufferBindingSize;
		required.maxStorageBufferBindingSize = supported.maxStorageBufferBindingSize;
		required.maxBufferSize = supported.maxBufferSize;
		required.maxTextureDimension2D = supported.maxTextureDimension2D;
		required.maxInterStageShaderVariables = supported.maxInterStageShaderVariables;
		WGPUDeviceDescriptor descriptor = WGPU_DEVICE_DESCRIPTOR_INIT;
		descriptor.label = gpuString("VVE WebGPU device");
		descriptor.requiredLimits = &required;
		descriptor.uncapturedErrorCallbackInfo.callback = [](WGPUDevice const *, WGPUErrorType type, WGPUStringView message, void *self, void *) {
			auto &context = *static_cast<GpuContext *>(self);
			if (context.errorCount++ < 20U) {
				std::cerr << "[vve::webgpu] device error " << static_cast<int>(type) << ": "
					<< gpuString(message) << '\n';
			}
		};
		descriptor.uncapturedErrorCallbackInfo.userdata1 = this;
		done = false;
		WGPURequestDeviceCallbackInfo deviceCallback = WGPU_REQUEST_DEVICE_CALLBACK_INFO_INIT;
		deviceCallback.mode = WGPUCallbackMode_AllowSpontaneous;
		deviceCallback.callback = [](WGPURequestDeviceStatus status, WGPUDevice result, WGPUStringView, void *self, void *flag) {
			if (status == WGPURequestDeviceStatus_Success) { static_cast<GpuContext *>(self)->device.reset(result); }
			*static_cast<bool *>(flag) = true;
		};
		deviceCallback.userdata1 = this;
		deviceCallback.userdata2 = &done;
		wgpuAdapterRequestDevice(adapter, &descriptor, deviceCallback);
		gpuWait(instance, [&done] { return done; });
		if (!device) { return false; }
		queue.reset(wgpuDeviceGetQueue(device));
		return true;
	}

	void GpuContext::waitIdle() const {
		if (!device) { return; }
		bool done{};
		WGPUQueueWorkDoneCallbackInfo callback = WGPU_QUEUE_WORK_DONE_CALLBACK_INFO_INIT;
		callback.mode = WGPUCallbackMode_AllowSpontaneous;
		callback.callback = [](WGPUQueueWorkDoneStatus, WGPUStringView, void *flag, void *) { *static_cast<bool *>(flag) = true; };
		callback.userdata1 = &done;
		wgpuQueueOnSubmittedWorkDone(queue, callback);
		gpuWait(instance, [&done] { return done; });
	}

	GpuBuffer GpuContext::buffer(WGPUBufferUsage usage, std::uint64_t size, const void *data) const {
		WGPUBufferDescriptor descriptor = WGPU_BUFFER_DESCRIPTOR_INIT;
		descriptor.usage = usage | WGPUBufferUsage_CopyDst;
		descriptor.size = (std::max<std::uint64_t>(size, 4U) + 3U) & ~std::uint64_t{3U};
		GpuBuffer result{wgpuDeviceCreateBuffer(device, &descriptor)};
		if (data != nullptr && size != 0U) { write(result, 0U, data, size); }
		return result;
	}

	void GpuContext::write(WGPUBuffer target, std::uint64_t offset, const void *data, std::uint64_t size) const {
		if ((size & 3U) == 0U) { wgpuQueueWriteBuffer(queue, target, offset, data, size); return; }
		std::vector<std::byte> padded((size + 3U) & ~std::uint64_t{3U});
		std::memcpy(padded.data(), data, size);
		wgpuQueueWriteBuffer(queue, target, offset, padded.data(), padded.size());
	}

	GpuImage GpuContext::image(std::uint32_t width, std::uint32_t height, WGPUTextureFormat format, WGPUTextureUsage usage,
			std::uint32_t layers, std::uint32_t levels, std::uint32_t samples, bool arrayView) const {
		WGPUTextureDescriptor descriptor = WGPU_TEXTURE_DESCRIPTOR_INIT;
		descriptor.usage = usage;
		descriptor.size = WGPUExtent3D{.width = width, .height = height, .depthOrArrayLayers = layers};
		descriptor.format = format;
		descriptor.mipLevelCount = levels;
		descriptor.sampleCount = samples;
		GpuImage result{.texture = GpuTexture{wgpuDeviceCreateTexture(device, &descriptor)}};
		result.view = view(result.texture, arrayView || layers > 1U ? WGPUTextureViewDimension_2DArray : WGPUTextureViewDimension_2D);
		return result;
	}

	GpuTextureView GpuContext::view(WGPUTexture texture, WGPUTextureViewDimension dimension, std::uint32_t layer,
			std::uint32_t layerCount, std::uint32_t level, std::uint32_t levelCount) {
		WGPUTextureViewDescriptor descriptor = WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
		descriptor.dimension = dimension;
		descriptor.baseArrayLayer = layer;
		descriptor.arrayLayerCount = layerCount;
		descriptor.baseMipLevel = level;
		descriptor.mipLevelCount = levelCount;
		return GpuTextureView{wgpuTextureCreateView(texture, &descriptor)};
	}

	GpuShaderModule GpuContext::shader(std::string_view code, std::string_view label) const {
		WGPUShaderSourceWGSL source = WGPU_SHADER_SOURCE_WGSL_INIT;
		source.code = gpuString(code);
		WGPUShaderModuleDescriptor descriptor = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
		descriptor.nextInChain = &source.chain;
		descriptor.label = gpuString(label);
		return GpuShaderModule{wgpuDeviceCreateShaderModule(device, &descriptor)};
	}

	std::vector<std::byte> GpuContext::readTexture(WGPUTexture texture, std::uint32_t width, std::uint32_t height, std::uint32_t texelBytes,
			std::uint32_t layer) const {
		const std::uint32_t rowBytes = width * texelBytes;
		const std::uint32_t paddedRow = (rowBytes + 255U) & ~255U;
		WGPUBufferDescriptor descriptor = WGPU_BUFFER_DESCRIPTOR_INIT;
		descriptor.usage = WGPUBufferUsage_CopyDst | WGPUBufferUsage_MapRead;
		descriptor.size = std::uint64_t{paddedRow} * height;
		GpuBuffer staging{wgpuDeviceCreateBuffer(device, &descriptor)};
		GpuCommandEncoder encoder{wgpuDeviceCreateCommandEncoder(device, nullptr)};
		WGPUTexelCopyTextureInfo sourceInfo = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
		sourceInfo.texture = texture;
		sourceInfo.origin.z = layer;
		WGPUTexelCopyBufferInfo destination = WGPU_TEXEL_COPY_BUFFER_INFO_INIT;
		destination.buffer = staging;
		destination.layout.bytesPerRow = paddedRow;
		destination.layout.rowsPerImage = height;
		const WGPUExtent3D extent{.width = width, .height = height, .depthOrArrayLayers = 1U};
		wgpuCommandEncoderCopyTextureToBuffer(encoder, &sourceInfo, &destination, &extent);
		GpuCommandBuffer commands{wgpuCommandEncoderFinish(encoder, nullptr)};
		const WGPUCommandBuffer submitted = commands;
		wgpuQueueSubmit(queue, 1U, &submitted);
		bool done{}, mapped{};
		WGPUBufferMapCallbackInfo callback = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
		callback.mode = WGPUCallbackMode_AllowSpontaneous;
		callback.callback = [](WGPUMapAsyncStatus status, WGPUStringView, void *flag, void *ok) {
			*static_cast<bool *>(ok) = status == WGPUMapAsyncStatus_Success;
			*static_cast<bool *>(flag) = true;
		};
		callback.userdata1 = &done;
		callback.userdata2 = &mapped;
		wgpuBufferMapAsync(staging, WGPUMapMode_Read, 0U, descriptor.size, callback);
		gpuWait(instance, [&done] { return done; });
		if (!mapped) { return {}; }
		const auto *bytes = static_cast<const std::byte *>(wgpuBufferGetConstMappedRange(staging, 0U, descriptor.size));
		std::vector<std::byte> pixels(std::size_t{rowBytes} * height);
		for (std::uint32_t row{}; bytes != nullptr && row < height; ++row) {
			std::memcpy(pixels.data() + std::size_t{row} * rowBytes, bytes + std::size_t{row} * paddedRow, rowBytes);
		}
		wgpuBufferUnmap(staging);
		return pixels;
	}

	WGPUBindGroupLayoutEntry bufferEntry(std::uint32_t binding, WGPUShaderStage stages, WGPUBufferBindingType type, bool dynamic) {
		WGPUBindGroupLayoutEntry entry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
		entry.binding = binding;
		entry.visibility = stages;
		entry.buffer.type = type;
		entry.buffer.hasDynamicOffset = dynamic;
		return entry;
	}
	WGPUBindGroupLayoutEntry textureEntry(std::uint32_t binding, WGPUTextureSampleType type, WGPUTextureViewDimension dimension) {
		WGPUBindGroupLayoutEntry entry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
		entry.binding = binding;
		entry.visibility = WGPUShaderStage_Fragment;
		entry.texture.sampleType = type;
		entry.texture.viewDimension = dimension;
		return entry;
	}
	WGPUBindGroupLayoutEntry samplerEntry(std::uint32_t binding, WGPUSamplerBindingType type) {
		WGPUBindGroupLayoutEntry entry = WGPU_BIND_GROUP_LAYOUT_ENTRY_INIT;
		entry.binding = binding;
		entry.visibility = WGPUShaderStage_Fragment;
		entry.sampler.type = type;
		return entry;
	}
	GpuBindGroupLayout makeLayout(WGPUDevice device, std::span<const WGPUBindGroupLayoutEntry> entries) {
		WGPUBindGroupLayoutDescriptor descriptor = WGPU_BIND_GROUP_LAYOUT_DESCRIPTOR_INIT;
		descriptor.entryCount = entries.size();
		descriptor.entries = entries.data();
		return GpuBindGroupLayout{wgpuDeviceCreateBindGroupLayout(device, &descriptor)};
	}
	GpuPipelineLayout makePipelineLayout(WGPUDevice device, std::span<const WGPUBindGroupLayout> groups) {
		WGPUPipelineLayoutDescriptor descriptor = WGPU_PIPELINE_LAYOUT_DESCRIPTOR_INIT;
		descriptor.bindGroupLayoutCount = groups.size();
		descriptor.bindGroupLayouts = groups.data();
		return GpuPipelineLayout{wgpuDeviceCreatePipelineLayout(device, &descriptor)};
	}
	WGPUBindGroupEntry bind(std::uint32_t binding, WGPUBuffer buffer, std::uint64_t size) {
		WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
		entry.binding = binding;
		entry.buffer = buffer;
		entry.size = size;
		return entry;
	}
	WGPUBindGroupEntry bind(std::uint32_t binding, WGPUTextureView view) {
		WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
		entry.binding = binding;
		entry.textureView = view;
		return entry;
	}
	WGPUBindGroupEntry bind(std::uint32_t binding, WGPUSampler sampler) {
		WGPUBindGroupEntry entry = WGPU_BIND_GROUP_ENTRY_INIT;
		entry.binding = binding;
		entry.sampler = sampler;
		return entry;
	}
	GpuBindGroup makeGroup(WGPUDevice device, WGPUBindGroupLayout layout, std::span<const WGPUBindGroupEntry> entries) {
		WGPUBindGroupDescriptor descriptor = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
		descriptor.layout = layout;
		descriptor.entryCount = entries.size();
		descriptor.entries = entries.data();
		return GpuBindGroup{wgpuDeviceCreateBindGroup(device, &descriptor)};
	}
	GpuSampler makeSampler(WGPUDevice device, WGPUAddressMode address, WGPUFilterMode filter, WGPUCompareFunction compare) {
		WGPUSamplerDescriptor descriptor = WGPU_SAMPLER_DESCRIPTOR_INIT;
		descriptor.addressModeU = descriptor.addressModeV = descriptor.addressModeW = address;
		descriptor.magFilter = descriptor.minFilter = filter;
		descriptor.mipmapFilter = filter == WGPUFilterMode_Linear ? WGPUMipmapFilterMode_Linear : WGPUMipmapFilterMode_Nearest;
		descriptor.compare = compare;
		return GpuSampler{wgpuDeviceCreateSampler(device, &descriptor)};
	}

	/// @brief Creates the WebGPU surface of an SDL window: the page canvas in the browser, otherwise the native window.
	GpuSurface createSurface(WGPUInstance instance, SDL_Window *window) {
		WGPUSurfaceDescriptor descriptor = WGPU_SURFACE_DESCRIPTOR_INIT;
#if defined(__EMSCRIPTEN__)
		WGPUEmscriptenSurfaceSourceCanvasHTMLSelector canvas = WGPU_EMSCRIPTEN_SURFACE_SOURCE_CANVAS_HTML_SELECTOR_INIT;
		canvas.selector = gpuString("#canvas");
		descriptor.nextInChain = &canvas.chain;
		(void)window;
#elif defined(SDL_PLATFORM_WIN32)
		WGPUSurfaceSourceWindowsHWND hwnd = WGPU_SURFACE_SOURCE_WINDOWS_HWND_INIT;
		const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
		hwnd.hwnd = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
		hwnd.hinstance = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER, nullptr);
		descriptor.nextInChain = &hwnd.chain;
#elif defined(SDL_PLATFORM_APPLE)
		WGPUSurfaceSourceMetalLayer metal = WGPU_SURFACE_SOURCE_METAL_LAYER_INIT;
		metal.layer = SDL_Metal_GetLayer(SDL_Metal_CreateView(window)); // Window teardown destroys the view.
		descriptor.nextInChain = &metal.chain;
#else
		const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
		WGPUSurfaceSourceWaylandSurface wayland = WGPU_SURFACE_SOURCE_WAYLAND_SURFACE_INIT;
		WGPUSurfaceSourceXlibWindow xlib = WGPU_SURFACE_SOURCE_XLIB_WINDOW_INIT;
		if (std::string_view{SDL_GetCurrentVideoDriver()} == "wayland") {
			wayland.display = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
			wayland.surface = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
			descriptor.nextInChain = &wayland.chain;
		} else {
			xlib.display = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
			xlib.window = static_cast<std::uint64_t>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
			descriptor.nextInChain = &xlib.chain;
		}
#endif
		return GpuSurface{wgpuInstanceCreateSurface(instance, &descriptor)};
	}

} // namespace vve::webgpu
