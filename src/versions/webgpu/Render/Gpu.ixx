module;
#include <SDL3/SDL.h>
#include <webgpu/webgpu.h>

export module VVEngine.WebGPU.Gpu;
import std;

/**
	* @file
	* @brief Owning WebGPU handles, device bring-up, SDL window surfaces and waits for asynchronous WebGPU calls.
	*
	* Only the standard C API (webgpu.h) is used, so wgpu-native, Dawn and emdawnwebgpu compile the same code.
	*/
export namespace vve::webgpu {

	/// @brief Unique owner of one reference-counted WebGPU object.
	template <typename Handle, void (*Release)(Handle)>
	class GpuHandle {
	public:
		GpuHandle() = default;
		explicit GpuHandle(Handle handle) : handle_{handle} {}
		GpuHandle(GpuHandle &&other) noexcept : handle_{std::exchange(other.handle_, nullptr)} {}
		GpuHandle &operator=(GpuHandle &&other) noexcept { if (this != &other) { reset(std::exchange(other.handle_, nullptr)); } return *this; }
		~GpuHandle() { reset(); }
		void reset(Handle handle = nullptr) { if (handle_ != nullptr) { Release(handle_); } handle_ = handle; }
		[[nodiscard]] Handle get() const { return handle_; }
		operator Handle() const { return handle_; } // NOLINT: C API calls take the raw handle.
		explicit operator bool() const { return handle_ != nullptr; }
	private:
		Handle handle_{};
	};

	using GpuInstance = GpuHandle<WGPUInstance, wgpuInstanceRelease>;
	using GpuAdapter = GpuHandle<WGPUAdapter, wgpuAdapterRelease>;
	using GpuDevice = GpuHandle<WGPUDevice, wgpuDeviceRelease>;
	using GpuQueue = GpuHandle<WGPUQueue, wgpuQueueRelease>;
	using GpuSurface = GpuHandle<WGPUSurface, wgpuSurfaceRelease>;
	using GpuBuffer = GpuHandle<WGPUBuffer, wgpuBufferRelease>;
	using GpuTexture = GpuHandle<WGPUTexture, wgpuTextureRelease>;
	using GpuTextureView = GpuHandle<WGPUTextureView, wgpuTextureViewRelease>;
	using GpuSampler = GpuHandle<WGPUSampler, wgpuSamplerRelease>;
	using GpuBindGroupLayout = GpuHandle<WGPUBindGroupLayout, wgpuBindGroupLayoutRelease>;
	using GpuBindGroup = GpuHandle<WGPUBindGroup, wgpuBindGroupRelease>;
	using GpuPipelineLayout = GpuHandle<WGPUPipelineLayout, wgpuPipelineLayoutRelease>;
	using GpuRenderPipeline = GpuHandle<WGPURenderPipeline, wgpuRenderPipelineRelease>;
	using GpuShaderModule = GpuHandle<WGPUShaderModule, wgpuShaderModuleRelease>;
	using GpuCommandEncoder = GpuHandle<WGPUCommandEncoder, wgpuCommandEncoderRelease>;
	using GpuCommandBuffer = GpuHandle<WGPUCommandBuffer, wgpuCommandBufferRelease>;
	using GpuRenderPass = GpuHandle<WGPURenderPassEncoder, wgpuRenderPassEncoderRelease>;

	/// @brief Texture with its default view.
	struct GpuImage {
		GpuTexture texture{};
		GpuTextureView view{};
	};

	/// @brief Borrowed string as a WebGPU string view.
	[[nodiscard]] inline WGPUStringView gpuString(std::string_view text) { return WGPUStringView{.data = text.data(), .length = text.size()}; }
	/// @brief WebGPU string view as a borrowed string; WGPU_STRLEN marks a null-terminated string.
	[[nodiscard]] inline std::string_view gpuString(WGPUStringView text) {
		return text.data == nullptr ? std::string_view{} : text.length == WGPU_STRLEN ? std::string_view{text.data} : std::string_view{text.data, text.length};
	}

	/// @brief Lets pending callbacks run until done() holds: the browser needs a yield (ASYNCIFY), native backends a poll.
	void gpuWait(WGPUInstance instance, const std::function<bool()> &done);

	/// @brief Instance, adapter, device and queue shared by every window, plus the device's error count.
	struct GpuContext {
		GpuInstance instance{};
		GpuAdapter adapter{};
		GpuDevice device{};
		GpuQueue queue{};
		std::string adapterName{};
		std::uint64_t errorCount{};	///< Uncaptured device errors (validation and out of memory) since creation.

		/// @brief Requests an adapter able to present to the first window's surface, then a device with raised limits.
		[[nodiscard]] bool create(WGPUSurface compatibleSurface);
		/// @brief Blocks until all submitted work has completed.
		void waitIdle() const;
		/// @brief Creates a buffer (always a copy destination), optionally filled through the queue.
		[[nodiscard]] GpuBuffer buffer(WGPUBufferUsage usage, std::uint64_t size, const void *data = nullptr) const;
		/// @brief Queue-ordered upload; sizes are padded to the four-byte copy granularity.
		void write(WGPUBuffer target, std::uint64_t offset, const void *data, std::uint64_t size) const;
		/// @brief Creates a 2D texture with a view of all its levels; several layers, or arrayView, give an array view.
		[[nodiscard]] GpuImage image(std::uint32_t width, std::uint32_t height, WGPUTextureFormat format, WGPUTextureUsage usage,
			std::uint32_t layers = 1U, std::uint32_t levels = 1U, std::uint32_t samples = 1U, bool arrayView = false) const;
		/// @brief Creates a view of a texture; a single layer and level can be selected.
		[[nodiscard]] static GpuTextureView view(WGPUTexture texture, WGPUTextureViewDimension dimension, std::uint32_t layer = 0U,
			std::uint32_t layerCount = WGPU_ARRAY_LAYER_COUNT_UNDEFINED, std::uint32_t level = 0U, std::uint32_t levelCount = WGPU_MIP_LEVEL_COUNT_UNDEFINED);
		/// @brief Compiles WGSL; errors reach the uncaptured-error callback.
		[[nodiscard]] GpuShaderModule shader(std::string_view code, std::string_view label) const;
		/// @brief Copies one layer of a texture's level zero to host memory with tightly packed rows; blocks until done.
		[[nodiscard]] std::vector<std::byte> readTexture(WGPUTexture texture, std::uint32_t width, std::uint32_t height, std::uint32_t texelBytes,
			std::uint32_t layer = 0U) const;
	};

	/// @brief Bind group layout entries; the unset binding kinds stay "not used". Textures and samplers are fragment-stage.
	[[nodiscard]] WGPUBindGroupLayoutEntry bufferEntry(std::uint32_t binding, WGPUShaderStage stages, WGPUBufferBindingType type, bool dynamic = false);
	[[nodiscard]] WGPUBindGroupLayoutEntry textureEntry(std::uint32_t binding, WGPUTextureSampleType type,
		WGPUTextureViewDimension dimension = WGPUTextureViewDimension_2D);
	[[nodiscard]] WGPUBindGroupLayoutEntry samplerEntry(std::uint32_t binding, WGPUSamplerBindingType type);
	/// @brief Bind group entries for a buffer range, a texture view or a sampler.
	[[nodiscard]] WGPUBindGroupEntry bind(std::uint32_t binding, WGPUBuffer buffer, std::uint64_t size = WGPU_WHOLE_SIZE);
	[[nodiscard]] WGPUBindGroupEntry bind(std::uint32_t binding, WGPUTextureView view);
	[[nodiscard]] WGPUBindGroupEntry bind(std::uint32_t binding, WGPUSampler sampler);
	[[nodiscard]] GpuBindGroupLayout makeLayout(WGPUDevice device, std::span<const WGPUBindGroupLayoutEntry> entries);
	[[nodiscard]] GpuPipelineLayout makePipelineLayout(WGPUDevice device, std::span<const WGPUBindGroupLayout> groups);
	[[nodiscard]] GpuBindGroup makeGroup(WGPUDevice device, WGPUBindGroupLayout layout, std::span<const WGPUBindGroupEntry> entries);
	[[nodiscard]] GpuSampler makeSampler(WGPUDevice device, WGPUAddressMode address, WGPUFilterMode filter,
		WGPUCompareFunction compare = WGPUCompareFunction_Undefined);

	/// @brief Creates the WebGPU surface of an SDL window: the page canvas in the browser, otherwise the native window.
	[[nodiscard]] GpuSurface createSurface(WGPUInstance instance, SDL_Window *window);

} // namespace vve::webgpu
