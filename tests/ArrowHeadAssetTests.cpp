/**
 * @file
 * @brief Facade test for the arrow heads in assets/arrows: every file loads, points along +Y from its base at the
 * origin to its tip at (0, 1, 0), has unit normals, and moves with the root node of its instance.
 *
 * Functional objects:
 * - main: loads the five heads through AssetSystem, checks their geometry and places one instance of each.
 */

import std;

import VVEngine;

/// @brief Proves that the arrow heads keep the place and size their README promises, so that one can be swapped for another.
int main() {
	auto engine = vve::EngineBuilder<>{}.applicationName("arrow-head-asset-tests").build();
	auto world = engine.world();
	auto assets = world.get<vve::AssetSystem>();
	auto &render = world.get<vve::RenderSystem>();
	constexpr auto epsilon = static_cast<vve::Scalar>(1.0e-4);

	for (const std::string_view name : {"cone", "cone_swept", "pyramid", "flat", "flat_swept"}) {
		const auto scene = assets.loadScene(std::filesystem::path{VVE_TEST_ARROW_DIR} / std::format("arrow_head_{}.gltf", name));
		if (!scene) { std::cerr << "[ArrowHeadAssetTests] cannot load " << name << '\n'; return 1; }
		const auto meshes = assets.sceneMeshes(*scene);
		if (!meshes || meshes->size() != 1U) { return 2; }
		const auto positions = assets.meshPositions(meshes->front());
		const auto normals = assets.meshNormals(meshes->front());
		if (!positions || !normals || positions->empty() || normals->size() != positions->size()) { return 3; }

		// The tip is the highest point, on the axis at y = 1 (a flat head is 0.08 thick there). Nothing is wider than
		// 0.8 or reaches further back than y = -0.25.
		auto tip = vve::Vec3{0.0F, -1.0F, 0.0F};
		for (const auto &p : *positions) {
			if (p.y > tip.y) { tip = p; }
			if (std::abs(p.x) > 0.4F + epsilon || std::abs(p.z) > 0.4F + epsilon || p.y < -0.25F - epsilon) { return 4; }
		}
		if (std::abs(tip.x) > epsilon || std::abs(tip.y - 1.0F) > epsilon || std::abs(tip.z) > 0.04F + epsilon) { return 5; }
		for (const auto &n : *normals) {
			if (std::abs(std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z) - 1.0F) > 1.0e-3F) { return 6; }
		}

		// One instance with its hierarchy: moving the root node moves the head.
		const auto instance = render.instantiateScene(*scene, vve::SceneInstantiationOptions{.keep_hierarchy = true});
		if (!instance) { return 7; }
		const auto root = render.sceneInstanceRoot(*instance);
		const auto objects = render.sceneInstanceObjects(*instance);
		if (!root || !objects || objects->size() != 1U) { return 8; }
		if (!render.setNodeTransform(*root, vve::Transform{.translation = {.value = {3.0F, 2.0F, 1.0F}}})) { return 9; }
		const auto placed = render.objectTransform(objects->front());
		if (!placed) { return 10; }
		const auto at = placed->translation.value;
		if (std::abs(at.x - 3.0F) > epsilon || std::abs(at.y - 2.0F) > epsilon || std::abs(at.z - 1.0F) > epsilon) { return 11; }
	}
	return 0;
}
