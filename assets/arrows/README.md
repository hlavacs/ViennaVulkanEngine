# Arrow heads

Five arrow heads for vectors, forces and pointers that move in an animation. They are glTF 2.0
files with their data inside, written by `make_arrow_heads.py` in this folder. They are original
work for VVE, distributed under the repository's license, with no external asset dependencies.

| File | Shape |
| --- | --- |
| `arrow_head_cone.gltf` | round cone with a flat back |
| `arrow_head_cone_swept.gltf` | round cone whose rim is swept back, with a hollow back |
| `arrow_head_pyramid.gltf` | pyramid with four sides |
| `arrow_head_flat.gltf` | flat triangle, 0.08 thick, in the XY plane |
| `arrow_head_flat_swept.gltf` | flat barbed head, 0.08 thick, in the XY plane |

All heads have the same place and size, so one can be swapped for another:

- The head points along +Y. Its tip is at (0, 1, 0).
- The origin is the middle of its base. This is where the shaft of the arrow ends.
- The base is 0.6 wide (0.7 and 0.8 for the swept heads, which reach back to y = -0.25).
- Each file has one node `ArrowHead`, one mesh with positions and normals, and one orange
  material. `RenderSystem::setObjectColor` gives an instance another colour.

## Use in an animation

Load a head once, make one instance per arrow with `keep_hierarchy`, and set the transform of the
root node of the instance in every frame:

```cpp
auto assets = world.get<vve::AssetSystem>();
auto &render = world.get<vve::RenderSystem>();
const auto scene = assets.loadScene(asset_root / "arrows" / "arrow_head_cone.gltf");
const auto head = render.instantiateScene(*scene, vve::SceneInstantiationOptions{.keep_hierarchy = true});
const auto root = render.sceneInstanceRoot(*head);

// The rotation that turns +Y into the unit direction d. The Quat constructor order is w, x, y, z.
auto fromY = [](vve::Vec3 d) {
	if (d.y < -0.9999F) { return vve::Quat{0.0F, 1.0F, 0.0F, 0.0F}; } // straight down: half a turn about X
	const float w = 1.0F + d.y, n = std::sqrt(w * w + d.z * d.z + d.x * d.x);
	return vve::Quat{w / n, d.z / n, 0.0F, -d.x / n};
};

// Every frame: the head of an arrow that ends at the point `to`, pointing along the unit direction d.
// `size` is the length of the head. Its base, where the shaft ends, is at to - d * size.
(void)render.setNodeTransform(*root, vve::Transform{.translation = {.value = to - d * size},
	.rotation = {.value = fromY(d)}, .scale = {.value = vve::Vec3{size}}});
```

The colour of one instance:

```cpp
for (const auto object : render.sceneInstanceObjects(*head).value_or(vve::Vector<vve::RenderObjectHandle>{})) {
	(void)render.setObjectColor(object, vve::LinearColor{.value = {0.1F, 0.3F, 0.8F}});
}
```

The shaft of an arrow can be a thin cuboid (`RenderSystem::addCuboid`) from the start of the arrow
to `to - d * size`.

`tests/ArrowHeadAssetTests.cpp` loads all five files and checks their place, size and normals.

## Changing the shapes

Edit `make_arrow_heads.py` and run it in this folder (`python make_arrow_heads.py`, Python 3 only).
It writes all five files again.
