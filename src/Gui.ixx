export module VVEngine:Gui;
import std;
import :Implementation;
import VVEngine.Error;
import VVEngine.Types;

/**
	* @file
	* @brief Public GUI facade backed by the selected engine implementation.
	*/
export namespace vve {

	class GuiSystem {
	public:
		GuiSystem(const GuiSystem &) = default;
		GuiSystem(GuiSystem &&) noexcept = default;
		GuiSystem &operator=(const GuiSystem &) = delete;
		GuiSystem &operator=(GuiSystem &&) noexcept = delete;

		/// @brief Stores the user callback that builds one GUI frame in the selected implementation.
		inline auto draw(std::function<void()> frame) -> void { impl_.draw(std::move(frame)); }
		/// @brief Registers font atlas setup before the first rendered frame; rejects changes once its context exists.
		[[nodiscard]] inline auto configureFonts(std::function<void()> setup) -> std::expected<void, Error> {
			return impl_.configureFonts(std::move(setup));
		}
		/// @brief Loads an image file for the HUD; it stays loaded for the engine's lifetime.
		[[nodiscard]] inline auto loadImage(std::filesystem::path path) -> std::expected<GuiImageHandle, Error> {
			return impl_.loadImage(std::move(path));
		} ///< A missing or unreadable file returns io_error.
		/// @brief Returns the ImTextureID to pass to ImGui::Image; 0 until the GUI is running and the image is on the GPU.
		[[nodiscard]] inline auto imageId(GuiImageHandle image) const -> std::uint64_t { return impl_.imageId(image); }
		/// @brief Registers a font file for drawText before the first GUI frame; `glyphs` lists the UTF-8 characters to bake besides Latin.
		[[nodiscard]] inline auto loadFont(std::filesystem::path file, float pixelHeight, std::string glyphs) -> std::expected<GuiFontHandle, Error> {
			return impl_.loadFont(std::move(file), pixelHeight, std::move(glyphs));
		} ///< A missing file returns io_error, a nonpositive height invalid_argument, a running GUI already_initialized.
		/// @brief Draws one line of UTF-8 text behind the GUI windows; call it inside the draw callback.
		inline auto drawText(GuiFontHandle font, std::string_view text, Vec2 baseline, float pixelHeight, LinearColor colour, Scalar opacity) -> void {
			impl_.drawText(font, text, baseline, pixelHeight, colour, opacity);
		} ///< `baseline` is the left end of the baseline in window pixels; an unknown font draws nothing.
		/// @brief Fills one simple, possibly concave polygon behind the GUI windows; call it inside the draw callback.
		inline auto fillPolygon(std::span<const Vec2> corners, LinearColor colour, Scalar opacity) -> void { impl_.fillPolygon(corners, colour, opacity); }
		/// @brief Strokes one open line strip of the given pixel width behind the GUI windows; call it inside the draw callback.
		inline auto drawLines(std::span<const Vec2> points, float width, LinearColor colour, Scalar opacity) -> void { impl_.drawLines(points, width, colour, opacity); }

	private:
		template <typename... TSystems> friend class Engine;

		using Impl = detail::GuiSystemImpl;	///< Wrapped implementation class.
		/// @brief Binds the facade wrapper to the implementation object owned by the engine.
		inline explicit GuiSystem(Impl &implementation) noexcept : impl_{implementation} {}

		Impl &impl_;	///< Non-owning reference to the wrapped implementation.
	};	///< Public GUI-system wrapper.

} // namespace vve
