export module VVEngine:Implementation;
import std;
import VVEngine.WebGPU;

/// @file
/// @brief Binds the facade to the webgpu engine.
///
/// This is the only facade file that names an engine implementation. CMake compiles exactly one file from
/// src/implementations/, chosen by VVE_ENGINE_IMPLEMENTATION_NAMESPACE; the wrappers only use the aliases below.
export namespace vve {

	inline constexpr std::string_view engineImplementationNamespaceName{"webgpu"};	///< Active implementation namespace name.

	namespace detail {
		using AudioSystemImpl = webgpu::AudioSystem; ///< Audio system wrapped by vve::AudioSystem.
		using EngineImpl = webgpu::Engine;							///< Engine wrapped by vve::Engine.
		using AssetSystemImpl = webgpu::AssetSystem;				///< Asset system wrapped by vve::AssetSystem.
		using RenderSystemImpl = webgpu::RenderSystem;			///< Render system wrapped by vve::RenderSystem.
		using WindowSystemImpl = webgpu::WindowSystem;			///< Window system wrapped by vve::WindowSystem.
		using WindowImpl = webgpu::Window;							///< Window wrapped by vve::Window.
		using InputStateImpl = webgpu::InputState;				///< Input state wrapped by vve::InputState.
		using GuiSystemImpl = webgpu::GuiSystem;					///< GUI system wrapped by vve::GuiSystem.
		using WindowsImpl = webgpu::Windows;						///< Startup window list consumed by the engine.
	} // namespace detail

} // namespace vve
