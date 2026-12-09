/**
 * @file
 * @brief CPU checks for GuiSystem::loadFont: file and argument errors and distinct handles, before any GUI context exists.
 */
import std;
import VVEngine;

/// @brief Registers fonts without a GPU: a missing file and a nonpositive height are rejected, a file on disk gets a handle.
int main() {
	using namespace vve;
	const auto directory = std::filesystem::path{VVE_TEST_TMP_DIR};
	std::filesystem::create_directories(directory);
	const auto file = directory / "font.ttf";
	{
		std::ofstream out{file, std::ios::binary};
		out << "registered only, never baked in this test";
		if (!out) { return 1; }
	}
	auto engine = Engine<>{};
	auto world = engine.world();
	auto &gui = world.get<GuiSystem>();
	const auto missing = gui.loadFont(directory / "missing.ttf", 32.0F, "");
	const auto flat = gui.loadFont(file, 0.0F, "");
	const auto first = gui.loadFont(file, 32.0F, "abc");
	const auto second = gui.loadFont(file, 48.0F, "");
	const bool rejected = !missing && missing.error() == Error::io_error && !flat && flat.error() == Error::invalid_argument;
	const bool distinct = first && second && *first != *second && *first != GuiFontHandle{};
	// Without a GUI frame nothing may be drawn and nothing may fail.
	gui.drawText(GuiFontHandle{}, "x", Vec2{0, 0}, 16.0F, LinearColor{}, Scalar{1});
	std::println("[GuiFontTests] rejected={} distinct={}", rejected, distinct);
	return rejected && distinct ? 0 : 2;
}
