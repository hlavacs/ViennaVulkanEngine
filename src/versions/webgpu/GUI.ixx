module;
#include <cstdio>
#include <SDL3/SDL.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <webgpu/webgpu.h>
#if __has_include(<backends/imgui_impl_sdl3.h>)
#include <backends/imgui_impl_sdl3.h>
#else
#include <imgui_impl_sdl3.h>
#endif

export module VVEngine.WebGPU:Gui;
import std;
export import VVEngine.WebGPU.Types;

/// @file
/// @brief Dear ImGui wrapper: one context, the SDL3 backend, a small WebGPU renderer (GUI.cpp), one frame callback and HUD images.

export namespace vve::webgpu {

	/// @brief Owns the Dear ImGui context and backend lifecycles for the webgpu engine.
	class GuiSystem {
	public:
		GuiSystem();
		~GuiSystem();
		GuiSystem(const GuiSystem &) = delete;
		GuiSystem &operator=(const GuiSystem &) = delete;
		auto draw(std::function<void()> frame)											-> void;
		[[nodiscard]] auto configureFonts(std::function<void()> setup) -> std::expected<void, Error>;
		auto initContext()																		-> void;
		auto initSDL(SDL_Window *window)													-> std::expected<void, Error>;
		auto processEvent(const SDL_Event &event)								-> bool;
		auto shutdownSDL()																		-> void;
		/// @brief Creates the GUI pipeline for the window's output format and uploads the font atlas (GUI.cpp).
		auto initWebGpu(WGPUDevice device, WGPUQueue queue, WGPUTextureFormat format) -> std::expected<void, Error>;
		auto shutdownWebGpu()																-> void;
		[[nodiscard]] auto prepareFrame() -> bool;
		auto record(WGPURenderPassEncoder pass) -> void;
		auto shutdownContext()																	-> void;
		[[nodiscard]] auto hasFrameCallback() const									-> bool;
		[[nodiscard]] bool ready() const;
		[[nodiscard]] bool takeFrameCallbackError();
		/// @brief Engine-supplied image access: load into a texture slot, and the slot's view once uploaded.
		using ImageLoader = std::function<std::expected<std::uint32_t, Error>(const std::filesystem::path &)>;
		using ImageView = std::function<WGPUTextureView(std::uint32_t)>;
		auto setImageSource(ImageLoader load, ImageView view)						-> void;
		[[nodiscard]] auto loadImage(const std::filesystem::path &path)		-> std::expected<GuiImageHandle, Error>;
		[[nodiscard]] auto imageId(GuiImageHandle image) const					-> std::uint64_t;
		[[nodiscard]] auto loadFont(std::filesystem::path file, float pixelHeight, std::string glyphs) -> std::expected<GuiFontHandle, Error>;
		auto drawText(GuiFontHandle font, std::string_view text, Vec2 baseline, float pixelHeight, LinearColor colour, Scalar opacity) -> void;
		auto fillPolygon(std::span<const Vec2> corners, LinearColor colour, Scalar opacity) -> void;
		auto drawLines(std::span<const Vec2> points, float width, LinearColor colour, Scalar opacity) -> void;

	private:
		struct Renderer; ///< WebGPU pipeline, buffers and texture bind groups (GUI.cpp).
		auto registerImages()																-> void;
		/// @brief One registered font: its file, size and glyph list, the ranges Dear ImGui reads while it bakes, and the baked font.
		struct Font {
			std::filesystem::path file{};	///< Font file on disk.
			float pixels{};					///< Height it is baked at.
			std::string glyphs{};			///< UTF-8 characters to bake besides Latin.
			ImVector<ImWchar> ranges{};		///< Glyph ranges; must outlive the atlas build.
			ImFont *baked{nullptr};			///< Null until the context bakes the atlas.
		};
		auto bakeFonts()																		-> void;
		[[nodiscard]] static auto packed(LinearColor colour, Scalar opacity)		-> ImU32;
		[[nodiscard]] static auto corners(std::span<const Vec2> points)				-> std::vector<ImVec2>;

		ImageLoader loadImage_{};											///< Loads a HUD image into a renderer texture slot.
		ImageView imageView_{};												///< Looks up an uploaded slot's view.
		std::map<GuiImageHandle, std::pair<std::uint32_t, WGPUTextureView>> images_{}; ///< Texture slot and its view, null until uploaded.
		std::function<void()> frameCallback_{};						///< User frame callback.
		std::function<void()> fontSetup_{}; ///< User font atlas setup, invoked once per new context before upload.
		std::map<GuiFontHandle, Font> fonts_{};						///< Fonts registered with loadFont, baked with every new context.
		std::unique_ptr<Renderer> renderer_{};							///< WebGPU state; empty until initWebGpu.
		ImGuiContext *context_{nullptr};									///< Owned Dear ImGui context for this GUI system.
		bool sdlBackendReady_{false};										///< SDL backend lifecycle state.
		bool frameCallbackFailed_{false};									///< Callback error pending the next engine step.
	};

} // namespace vve::webgpu

export namespace vve::webgpu {

	/// @brief Stores the user callback that will build one immediate-mode GUI frame.
	inline auto GuiSystem::draw(std::function<void()> frame) -> void { frameCallback_ = std::move(frame); }

	/// @brief Stores optional font setup while no context exists; an initialized atlas cannot be changed safely.
	inline auto GuiSystem::configureFonts(std::function<void()> setup) -> std::expected<void, Error> {
		if (context_) { return std::unexpected(Error::already_initialized); }
		fontSetup_ = std::move(setup);
		return {};
	}

	/// @brief Creates the context once; the UNORM output target keeps the theme's authored sRGB colours.
	inline auto GuiSystem::initContext() -> void {
		if (!context_) {
			context_ = ImGui::CreateContext();
			ImGui::GetIO().IniFilename = nullptr; // Keep GUI layouts out of the working directory.
			if (fontSetup_) { fontSetup_(); } // The atlas exists, but neither NewFrame nor GPU font upload has run.
			bakeFonts();
		}
	}

	/// @brief Initializes the SDL3 backend once; rejects null windows and reports backend failure.
	inline auto GuiSystem::initSDL(SDL_Window *window) -> std::expected<void, Error> {
		if (!window) { return std::unexpected(Error::invalid_argument); }
		if (sdlBackendReady_) { return {}; }
		if (!context_) { initContext(); }
		if (!ImGui_ImplSDL3_InitForOther(window)) { return std::unexpected(Error::platform_error); }
		sdlBackendReady_ = true;
		return {};
	}

	/// @brief Forwards one SDL event to Dear ImGui and reports whether the GUI claims it.
	///
	/// Keyboard events are claimed while an ImGui widget wants the keyboard (a focused text field), mouse events
	/// while the pointer is over a GUI window. The flags come from the previous ImGui frame, as ImGui intends.
	inline auto GuiSystem::processEvent(const SDL_Event &event) -> bool {
		if (!sdlBackendReady_) { return false; }
		ImGui_ImplSDL3_ProcessEvent(&event);
		const ImGuiIO &io = ImGui::GetIO();
		switch (event.type) {
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_TEXT_INPUT: return io.WantCaptureKeyboard;
		case SDL_EVENT_MOUSE_MOTION:
		case SDL_EVENT_MOUSE_BUTTON_DOWN:
		case SDL_EVENT_MOUSE_WHEEL: return io.WantCaptureMouse;
		default: return false;
		}
	}

	/// @brief Shuts down the Dear ImGui SDL3 backend when it was initialized.
	inline auto GuiSystem::shutdownSDL() -> void {
		if (!sdlBackendReady_) { return; }
		ImGui_ImplSDL3_Shutdown();
		sdlBackendReady_ = false;
	}

	/// @brief Builds GUI draw data, recovering callback exceptions; reports whether any vertices need recording.
	inline auto GuiSystem::prepareFrame() -> bool {
		if (!ready()) { return false; }
		registerImages();
		ImGui_ImplSDL3_NewFrame();
		ImGui::NewFrame();
		// Preserve the GUI stacks so a callback exception can leave the frame safe to render.
		if (frameCallback_) {
			ImGuiErrorRecoveryState state{};
			ImGui::ErrorRecoveryStoreState(&state);
			try { frameCallback_(); }
			catch (const std::exception &error) {
				if (!frameCallbackFailed_) { std::println(stderr, "[vve::webgpu] GUI callback failed: {}", error.what()); }
				frameCallbackFailed_ = true;
				// Missing End/Pop calls are expected here; restore normal assertions after recovery.
				auto &io = ImGui::GetIO();
				const bool recovery_assert = std::exchange(io.ConfigErrorRecoveryEnableAssert, false);
				ImGui::ErrorRecoveryTryToRecoverState(&state);
				io.ConfigErrorRecoveryEnableAssert = recovery_assert;
			}
		}
		ImGui::Render();
		return ImGui::GetDrawData()->TotalVtxCount > 0;
	}

	/// @brief Destroys the owned Dear ImGui context when it exists.
	inline auto GuiSystem::shutdownContext() -> void {
		if (context_) {
			ImGui::DestroyContext(context_);
			context_ = nullptr;
		}
	}

	/// @brief Returns whether a frame callback is currently stored.
	inline bool GuiSystem::hasFrameCallback() const { return static_cast<bool>(frameCallback_); }

	/// @brief Reports whether the context, the SDL backend and the WebGPU renderer can record GUI frames.
	inline bool GuiSystem::ready() const { return context_ && sdlBackendReady_ && renderer_; }

	/// @brief Consumes a recovered callback error so the engine reports it exactly once.
	inline bool GuiSystem::takeFrameCallbackError() { return std::exchange(frameCallbackFailed_, false); }

	/// @brief Stores how HUD images reach the renderer's texture table; the engine sets it once.
	inline auto GuiSystem::setImageSource(ImageLoader load, ImageView view) -> void {
		loadImage_ = std::move(load);
		imageView_ = std::move(view);
	}

	/// @brief Loads one HUD image; without an engine image source it reports not_initialized.
	inline auto GuiSystem::loadImage(const std::filesystem::path &path) -> std::expected<GuiImageHandle, Error> {
		if (!loadImage_) { return std::unexpected(Error::not_initialized); }
		const auto slot = loadImage_(path);
		if (!slot) { return std::unexpected(slot.error()); }
		const auto handle = makeCounterHandle<GuiImageHandle>();
		images_.emplace(handle, std::pair{*slot, WGPUTextureView{}});
		return handle;
	}

	/// @brief Returns the image's texture view as ImTextureID, or 0 while it is not uploaded.
	inline auto GuiSystem::imageId(GuiImageHandle image) const -> std::uint64_t {
		const auto found = images_.find(image);
		return found == images_.end() ? 0U : reinterpret_cast<std::uint64_t>(found->second.second);
	}

	/// @brief Looks up the view of every uploaded, not yet registered image before the frame callback runs.
	inline auto GuiSystem::registerImages() -> void {
		for (auto &[handle, image] : images_) {
			if (image.second == nullptr && imageView_) { image.second = imageView_(image.first); }
		}
	}

	/// @brief Registers one font file while no context exists; the atlas of a running GUI cannot grow.
	inline auto GuiSystem::loadFont(std::filesystem::path file, float pixelHeight, std::string glyphs) -> std::expected<GuiFontHandle, Error> {
		if (context_) { return std::unexpected(Error::already_initialized); }
		if (!(pixelHeight > 0.0F)) { return std::unexpected(Error::invalid_argument); }
		if (std::error_code ignored; !std::filesystem::is_regular_file(file, ignored)) { return std::unexpected(Error::io_error); }
		const auto handle = makeCounterHandle<GuiFontHandle>();
		fonts_.emplace(handle, Font{std::move(file), pixelHeight, std::move(glyphs)});
		return handle;
	}

	/// @brief Adds every registered font to the new atlas, after the user font setup and behind a default font.
	inline auto GuiSystem::bakeFonts() -> void {
		ImFontAtlas *atlas = ImGui::GetIO().Fonts;
		if (!fonts_.empty() && atlas->Fonts.empty()) { atlas->AddFontDefault(); } // The first font is the GUI default; registered fonts must not replace it.
		for (auto &font : fonts_ | std::views::values) {
			ImFontGlyphRangesBuilder builder;
			builder.AddRanges(atlas->GetGlyphRangesDefault());
			builder.AddText(font.glyphs.c_str());
			font.ranges.clear();
			builder.BuildRanges(&font.ranges);
			const auto name = font.file.u8string();
			font.baked = atlas->AddFontFromFileTTF(reinterpret_cast<const char *>(name.c_str()), font.pixels, nullptr, font.ranges.Data);
		}
	}

	/// @brief Encodes a linear colour and an opacity as the authored sRGB value Dear ImGui draws with.
	inline auto GuiSystem::packed(LinearColor colour, Scalar opacity) -> ImU32 {
		const auto encode = [](auto value) {
			const float linear = std::clamp(static_cast<float>(value), 0.0F, 1.0F);
			return linear <= 0.0031308F ? linear * 12.92F : 1.055F * std::pow(linear, 1.0F / 2.4F) - 0.055F;
		};
		return ImGui::ColorConvertFloat4ToU32(ImVec4(encode(colour.value.x), encode(colour.value.y), encode(colour.value.z), std::clamp(static_cast<float>(opacity), 0.0F, 1.0F)));
	}

	/// @brief Converts facade points in window pixels to Dear ImGui points.
	inline auto GuiSystem::corners(std::span<const Vec2> points) -> std::vector<ImVec2> {
		std::vector<ImVec2> out;
		out.reserve(points.size());
		for (const auto &point : points) { out.emplace_back(static_cast<float>(point.x), static_cast<float>(point.y)); }
		return out;
	}

	/// @brief Draws one text line on the background list, its baseline at the given point; needs a running frame.
	inline auto GuiSystem::drawText(GuiFontHandle font, std::string_view text, Vec2 baseline, float pixelHeight, LinearColor colour, Scalar opacity) -> void {
		const auto found = fonts_.find(font);
		if (!context_ || found == fonts_.end() || !found->second.baked || !(pixelHeight > 0.0F)) { return; }
		ImFont *face = found->second.baked;
		const float top = static_cast<float>(baseline.y) - face->Ascent * pixelHeight / face->FontSize; // Dear ImGui places text by its top edge.
		ImGui::GetBackgroundDrawList()->AddText(face, pixelHeight, ImVec2(static_cast<float>(baseline.x), top), packed(colour, opacity), text.data(), text.data() + text.size());
	}

	/// @brief Fills one simple polygon on the background list; fewer than three corners draw nothing.
	inline auto GuiSystem::fillPolygon(std::span<const Vec2> points, LinearColor colour, Scalar opacity) -> void {
		if (!context_ || points.size() < 3U) { return; }
		const auto path = corners(points);
		ImGui::GetBackgroundDrawList()->AddConcavePolyFilled(path.data(), static_cast<int>(path.size()), packed(colour, opacity));
	}

	/// @brief Strokes one open line strip on the background list; fewer than two points draw nothing.
	inline auto GuiSystem::drawLines(std::span<const Vec2> points, float width, LinearColor colour, Scalar opacity) -> void {
		if (!context_ || points.size() < 2U) { return; }
		const auto path = corners(points);
		ImGui::GetBackgroundDrawList()->AddPolyline(path.data(), static_cast<int>(path.size()), packed(colour, opacity), ImDrawFlags_None, width);
	}

} // namespace vve::webgpu
