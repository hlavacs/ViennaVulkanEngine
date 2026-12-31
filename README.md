# Vienna Vulkan Engine

[![Build](https://github.com/hlavacs/ViennaVulkanEngine/actions/workflows/build.yml/badge.svg?branch=V3)](https://github.com/hlavacs/ViennaVulkanEngine/actions/workflows/build.yml)

**Run the examples in your browser: <https://hlavacs.github.io/ViennaVulkanEngine/index.html>.** The pages run the unchanged
example programs, built with the WebGPU implementation of the engine and compiled to WebAssembly. They need a browser
with WebGPU, such as current Chrome or Edge. See [Browser demos and the webgpu implementation](#browser-demos-and-the-webgpu-implementation).

## Automated compilation checks

The [Build workflow](.github/workflows/build.yml) compiles and links the engine, examples,
games and test executables on every push and pull request. It covers both Vulkan engine
implementations (`complex` and `simple`) in Debug and Release on each platform. Windows and
Linux run four jobs each. One macOS ARM64 runner builds all four combinations in sequence
to reduce queueing. It attempts every combination and reports any failures. The separate
[Web Demos workflow](.github/workflows/web-demo.yml) builds the `webgpu` implementation for the browser and publishes
the demo pages; see [below](#browser-demos-and-the-webgpu-implementation).

| Platform | Runner | Compiler | Configurations |
| --- | --- | --- | --- |
| Windows x64 | windows-2025-vs2026 | Visual Studio MSVC | Debug, Release |
| Linux x64 | ubuntu-24.04 | Clang 18 with matching libc++ modules | Debug, Release |
| macOS ARM64 | macos-15 | Homebrew LLVM with libc++ modules | Debug, Release |

Each job installs Vulkan SDK 1.4.350.0, including Slang, and bootstraps a pinned vcpkg
revision. The project manifests and overlays select the dependency versions. Linux and
macOS use CMake 4.3.1 and Ninja 1.13.2; Windows uses the tools bundled with Visual Studio.
Homebrew's current LLVM formula supplies the macOS compiler. The YAML pins the actions
and vcpkg revision to commit IDs. Runner images and operating-system packages can still
change, so the job output records the tool versions.

CI calls the normal build scripts with `--no-tests`. This compiles the test executables
but does not run CTest or require a working GPU. A green build establishes compilation
and linking for the selected toolchains, not correct rendering or passing runtime tests.
To compile locally without running CTest:

~~~text
build_windows.cmd debug --no-tests
bash build_linux.sh debug --no-tests
bash build_macos.sh debug --no-tests
~~~

Omitting `--no-tests` preserves the usual build followed by CTest.

The workflow caches the Vulkan SDK download and vcpkg binary packages. Package cache keys
include the runner, architecture, manifests, overlays, toolchains and workflow; vcpkg also
checks package ABI hashes. Failed jobs upload build and dependency logs for 14 days.
Independent jobs keep running if one platform fails, and a new push cancels the previous
run for the same branch or pull request.

After pushing the workflow, open the repository's Actions tab to inspect the jobs for both Vulkan engines.
Manual runs are available through Run workflow once this file is on the default branch.
No repository secrets are needed for these public dependency downloads. GPU runtime
checks can be added separately with a suitable driver and presentation setup.

## Browser demos and the webgpu implementation

<https://hlavacs.github.io/ViennaVulkanEngine/index.html> lists eight examples that run in the browser: the simple forward demo, the test
scene, the Crate Collector game, the hierarchy car, the light and shadow debug scene, Sea Keep (Sponza), Ring Racer and
Island Air. Click a canvas before typing so that it receives the keyboard; browsers also start sound only after a click.
URL parameters become program options: `game.html?renderer=deferred` runs `game --renderer deferred`, and
`island_delivery.html?no-msaa` runs Island Air without multisampling.

The pages come from `webgpu`, the third implementation of the `VVEngine` facade next to `complex` and `simple`. It
renders with WebGPU instead of Vulkan: natively through wgpu-native (the default) or Dawn, and in the browser through
Emscripten's emdawnwebgpu. All three use the standard WebGPU C API (`webgpu/webgpu.h`), so one source tree serves them.
Windows, input, assets, audio, the scene graph and the GUI are shared with the Vulkan engines; the renderer and its
WGSL shaders follow the [Vienna WebGPU Engine](https://github.com/hlavacs/Vienna-WebGPU-Engine) and evaluate VVE's
light, material and sky data, so the examples look as they do with Vulkan.

| Supported | Not available (`Error::unsupported_feature`) |
| --- | --- |
| Forward and deferred rendering, classic and PBR materials with all glTF maps | The `hybrid_gi` backend |
| Shadow maps for up to ten spot, point and directional lights | SMAA |
| Sky panorama, physical sky with clouds and haze, water waves, sprites, transparency | Tessellated terrain (`addTerrain`) |
| 4x MSAA (forward; deferred draws without it), Khronos PBR Neutral tone mapping | Vulkan native draws (`setNativeDraw`) |
| Dear ImGui with HUD images, PNG and linear captures, shadow-depth diagnostics | vvppl post-processing (a setup is ignored) |

Because vvppl records Vulkan commands, the post-processing example is not built for `webgpu`, and Island Air replaces
its vvppl tone curve with the built-in Neutral tone mapping at the same exposure, without the vignette. The white-box
tests in `tests/` inspect the Vulkan engines and are not built for `webgpu`; its example runs, forward and deferred,
are registered in `examples/CMakeLists.txt`.

Build it natively in a separate build directory. The Vulkan SDK and Slang are not needed; CMake downloads the WebGPU
distribution and the wgpu-native binary while configuring.

```powershell
cmake --preset release-windows -B build/webgpu-release-windows -DVVE_ENGINE_IMPLEMENTATION_NAMESPACE=webgpu
cmake --build build/webgpu-release-windows
```

For the browser, `build_web.sh` builds all demo pages with [emsdk](https://emscripten.org/docs/getting_started/downloads.html)
5.0.6, CMake 4 and Ninja, and stages them as a static site in `build/webgpu-web/site`:

```bash
source <emsdk>/emsdk_env.sh
./build_web.sh
python3 -m http.server -d build/webgpu-web/site   # open http://localhost:8000
```

The Web Demos workflow runs the same script and deploys the site to GitHub Pages whenever a tag is pushed:

```text
git tag web-demo-5
git push origin web-demo-5
```

This needs two repository settings: **Settings > Pages > Source** set to **GitHub Actions**, and the `github-pages`
environment (**Settings > Environments**) allowing deployments from tags. The workflow can also be started by hand
once it is on the default branch. [The webgpu engine](docs/webgpu.md) documents the design, the browser frame loop and
the dependency builds.

## Setup

This project uses `vcpkg` manifest dependencies for third-party libraries: Assimp, GLM, ImGui, SDL3, SDL3_mixer, stb, and Vulkan Memory Allocator are declared in [vcpkg.json](vcpkg.json) and installed into the repo-local `vcpkg_installed` directory. SDL3 is built with its Vulkan feature enabled so the examples can create Vulkan-capable windows. The post-processing library vvppl ([ViennaVulkanPostProcessingLibrary](https://github.com/orcunilker/ViennaVulkanPostProcessingLibrary), commit `e69f3e56beca935ceb257cce6005f6e39847bcb4`) is not a vcpkg package: CMake downloads it with `FetchContent` as a pinned, SHA256 hash-verified archive during the first configure.

For offline builds, extract that archive beforehand and configure with `-DFETCHCONTENT_SOURCE_DIR_VIENNAVULKANPOSTPROCESSINGLIBRARY=<dir>`, where `<dir>` contains its top-level `CMakeLists.txt`. This uses the local source directory without downloading vvppl; the Vulkan SDK and vcpkg dependencies must also be installed beforehand.

Third-party notice: the vendored [SMAA reference sources and lookup tables](third_party/SMAA/README.md), by Jimenez, Echevarria, Sousa and Gutierrez (*SMAA: Enhanced Subpixel Morphological Antialiasing*, Eurographics 2012), are MIT-licensed; see [the upstream licence](third_party/SMAA/LICENSE). Revision `71c806a8` (full commit and file SHA-256 receipts alongside the sources) is pinned. Builds compile the local reference through Slang and never download SMAA. The adapted [Khronos PBR_Neutral](third_party/KhronosToneMapping/README.md) reference is Apache-2.0-licensed.

The project expects Vulkan, Slang (`slangc` compiles and embeds the simple engine's shaders in the engine binary during the build; no runtime shader files are needed), and optional macOS Vulkan ICDs such as KosmicKrisp to come from the Vulkan SDK. CMake takes the SDK root from `VVE_VULKAN_SDK_ROOT` or `$ENV{VULKAN_SDK}`. If neither is set, it auto-detects SDK installs below `$HOME/VulkanSDK/*/macOS` on macOS and `$HOME/vulkansdk/*/x86_64` on Linux.

The simple renderer requires a Vulkan 1.3 device with `VK_KHR_swapchain`, `dynamicRendering` and `shaderSampledImageArrayDynamicIndexing`, plus graphics/compute and presentation queues. Vulkan 1.2 devices are rejected even with `VK_KHR_dynamic_rendering`. If no device qualifies, the engine reports the rejected device names and Vulkan versions.

Every window renders when its renderer id is empty or `"forward"`; `"none"` opts out. Any other id makes `Engine::init()` return `Error::invalid_argument`. Forward rendering is the default. Call `RenderSystem::setRendererBackend(RendererBackend::deferred)` before the first frame to select deferred rendering for all of an engine's windows without rebuilding. See [renderer architecture and selection](docs/deferred-renderer.md) and the [application compatibility matrix](docs/renderer-compatibility.md). Each rendered window has its own swapchain, frame resources and post-processing chain on one shared device. The first surface selects the device; further surfaces must support presentation from its graphics queue or renderer initialization returns `Error::platform_error` with a diagnostic. Each window resizes independently. A close request releases its target after the GPU is idle; the engine still stops when any window requests closure.

Within the allocated texture descriptor range, runtime scene updates and shadow-array growth retire replaced GPU resources by graphics submission serial instead of waiting for device idle. Each window updates its material and dynamic-vertex copies and changed texture/shadow descriptors only after the matching frame fence completes. `RenderRuntimeUpdateTests` covers edits, texture replacement and shadow growth across two windows, including deferred reclamation and unchanged `deviceWaitIdleCount()`. One-time mesh/texture uploads and shadow-image initialization still wait for their upload fence.

Each recorded window frame resolves visible instances into one draw list sorted by mesh. Camera, spot, point-face and directional-cascade passes conservatively cull world AABBs against their own frusta; touching and invalid bounds remain drawable. `VulkanMesh` computes its culling box from vertices at upload and refreshes it on vertex edits; CPU render meshes store no duplicate box. Vertex/index buffers bind only when the mesh changes, and all shadow layers share one pipeline/descriptor bind. `lastFrameDrawStats()` reports forward draws, shadow draws, vertex-buffer binds and pipeline binds for that window frame, excluding GUI and post-processing.

Static vertex and index buffers use device-local memory, copied through staging buffers retained until the upload fence completes. Uniforms, per-slot materials, dynamic vertices and staging use coherent mapped memory with VMA's sequential-write policy; readbacks use its random-access policy. `VulkanMemoryPolicyTests` checks these policies without a GPU, and `SimpleForwardRendererTests` checks actual mesh and uniform allocation properties.

Material textures generate a full mip chain with linear blits when the format supports linear filtering and blit source/destination usage; otherwise they retain one level. All material textures share one trilinear repeat sampler, with anisotropy enabled only when supported. New textures in one scene sync share one upload submission and fence wait, retaining their staging buffers until completion without a device-idle wait. `textureUploadSubmitCount()` counts these batches; texture tests check batching, mip counts, filtered mip pixels and the format-capability fallback.

Renderer creation selects the material texture ceiling from the physical device's per-stage and pipeline-layout sampler/image limits and its total per-stage resource limit. It reserves room for three shadow descriptors, the uniform and material buffers, and one color attachment. Descriptor slots and GPU texture owners start at the scene's texture count rounded to the next power of two (minimum one), capped at the device ceiling. The embedded fragment shader specializes its texture-array size to that allocation. Adding textures beyond the allocated range grows it geometrically, with one device-idle wait to rebuild the shared pipelines and every window's descriptor sets; ordinary texture updates retain the existing layout. A scene that exceeds the device ceiling returns `Error::capacity_exceeded`; unused descriptor elements use the white fallback texture.

`AssetSystem::sceneTextureCount(scene)` counts distinct texture source paths across the scene's materials, including embedded image keys. Shared paths count once across materials and texture semantics. Scene node queries follow the asset tree's creation (pre-order) order. Node materials are derived from attached meshes in mesh order, and vertex/index counts from the stored arrays; imported mesh bounds remain available through `meshBounds()`. Asset queries keep their owning by-value results. Internally, scene counts and roots read catalog fields without copying, and mesh import consumes borrowed spans directly; simple-engine `mesh*View()` spans must be discarded before catalog mutation or destruction. Render materials refer to the renderer's texture table by index; the table retains each source's canonical path and colour space for reuse and removal.

Primitive planes and cuboids share meshes with identical local extents and UV scale; all procedural objects share materials with the same base colour and texture slot. Place repeated objects through `Transform`. `RenderSystem::addTexturedPlane(half_extent, texture_path, uv_scale, transform)` creates one XZ quad whose UVs span zero to `uv_scale` (default `{1, 1}`). The material sampler repeats outside `[0, 1]`; the game uses `{10, 10}` across its 40 × 40 metre grass field. Removing the last object using a primitive mesh or material releases that resource and any unused textures without a purge. Imported meshes and materials remain cached, including one shared fallback for meshes without a material. Texture decode failures are cached by source and colour space until `clearScene()`; retry a repaired file after clearing the scene. `RenderSystem::sceneTextureCount()` reports live render texture slots.

`removeSceneInstance(instance)` removes one placement; `RenderSystem::removeScene(scene)` releases unused render caches while keeping the source asset catalog available for another placement. `AssetSystem::unloadScene(scene)` also removes that source scene and its exclusively owned nodes, meshes, materials, lights and cameras. Remove every live instance first: unloading otherwise returns `Error::invalid_argument` without changing the scene. Successful unloading invalidates those asset handles; unknown or already unloaded scenes return `Error::missing_object`. Resources used by other scenes or objects remain alive, and submitted GPU resources retire through their normal frame fences.

`RenderSystem::instantiateScene(scene)` creates loose render objects: each object receives its composed world transform once, and only `objectSourceNode()` links it back to its asset node. The render system also keeps one world scene tree whose root node, `sceneRoot()`, always exists and never moves. Pass `SceneInstantiationOptions{.keep_hierarchy = true}` to copy the model's node tree into it below a new instance root (`sceneInstanceRoot(instance)`); `sceneInstanceNode(instance, asset_node)` returns the copy of one asset node, and loading the model again gives another independent copy. `setNodeTransform(node, local)` sets a node's transform relative to its parent and at once moves every object below it, including through nodes without meshes. `createNode`, `setNodeParent` (loops are rejected), `nodeParent`, `nodeChildren` and `removeNode` build and change the tree; hanging a copy's instance root under another node, for example a trailer, makes the whole model follow it. `setObjectParent(object, node)` hangs any render object, including primitives, on a node with its current transform as offset. `setSceneInstanceNodeTransform(instance, node, local)` and `sceneInstanceNodeTransform` still address the copied nodes by asset node. A world placement made with `setObjectTransform` holds until its node or an ancestor is set again. The `hierarchy_car` example drives a car whose body, cabin and wheels follow its root node, with steered front mounts and spinning wheels.

`assets/arrows` holds five arrow heads for vectors and pointers that move in an animation: a cone, a swept cone, a pyramid, a flat triangle and a flat barbed head. Each points along +Y from its base at the origin to its tip at (0, 1, 0). Load one with `loadScene`, instantiate it with `keep_hierarchy` and set the transform of `sceneInstanceRoot(instance)` every frame; [assets/arrows/README.md](assets/arrows/README.md) shows the code.

Reparenting keeps a copied node's original instance ownership. Removing that instance removes every node it created, including interior subtrees moved outside its instance root. Child subtrees owned by another instance or created independently move to `sceneRoot()` with their local transforms unchanged. Unrelated objects attached directly to a removed node detach while keeping their world placement. Explicit `removeNode(node)` still removes the entire selected subtree and its attached objects.

`RenderSystem::setCamera(Camera)` sets the default view for every window without an override. After engine initialization, `setCamera(WindowHandle, Camera)` selects an independent view for one window, including before its first rendered frame; `clearCamera(WindowHandle)` restores its use of the current default. Both window-specific calls return `Error::invalid_handle` for unknown, closed or opted-out windows. Each window's drawable extent supplies its aspect ratio for camera uniforms and directional shadow cascades. The selected camera's `clip` supplies both near and far planes (default 0.1 and 100); its position and forward direction define the view without a separate stored view matrix. Camera calls no longer take a `PixelExtent`, and window views and frame snapshots no longer carry ECS camera bindings.

Dear ImGui initializes with the renderer on the first rendered frame and remains bound to the first rendered window. GUI preparation runs before command recording, and its GUI pass runs only there when draw data contains vertices; empty callbacks need no GUI attachment pass. Events from all windows still reach input handling. If SDL3 setup, Vulkan init info, Vulkan backend setup or font upload fails, the engine logs one `[vve::simple] GUI disabled: <stage>` line, releases initialized GUI resources and continues rendering without the GUI.

When `VK_KHR_swapchain_mutable_format` is available, Dear ImGui uses a UNORM swapchain view so authored GUI colours are not sRGB-encoded twice; scene colour and post-processing output stay sRGB. Without the extension, the engine linearizes the initial ImGui theme once. That fallback corrects theme colours, but cannot correct custom draw colours or later theme changes. `GuiColorCaptureTests` checks the UNORM path through a hidden-window PNG capture, including swapchain recreation.

If a GUI callback throws `std::exception`, the engine logs it once, recovers unfinished ImGui windows and stacks, and finishes the frame. The next `Engine::step()` returns `Error::platform_error` once; replacing the throwing callback lets subsequent steps continue.

`RenderSystem::setPostProcessSetup` runs its callback once per rendered window when that window's target is created. Each `vvppl::PostProcessing` reference and its settings references stay valid until that window closes or the engine shuts down, including across resizes, so applications may keep and change them at any time. The `postprocessing` example uses them for runtime sliders and effect checkboxes.

Fallible facade calls return `std::expected<T, Error>`, and `errorName()` names the errors the engine produces. Unresolved texture paths return `io_error`; failed Assimp imports return `asset_import_failed`. Reinitializing an initialized window system returns `already_initialized`.

`EngineBuilder` accepts move-only user systems, including systems without a default constructor, through an explicit `UserSystems` bundle. Building a temporary builder, including after fluent calls, transfers its systems into the engine. For a named builder, use `std::move(builder).build()` to consume it; its systems are moved-from afterward. Calling `build()` on an lvalue copies the configuration and remains available when all systems are copyable.

Only one engine instance may exist per process. Constructing another (including through `EngineBuilder::build()`) throws `std::logic_error` until the first is destroyed. Use `WindowSetups` or repeated `EngineBuilder::addWindow()` calls to create multiple windows within that engine.

### Windows build and launch

From an ordinary PowerShell window in the repository, run:

```powershell
.\build_windows.cmd debug
```

Install Visual Studio with the C++ workload and C++ CMake tools, the Vulkan SDK, and vcpkg first. The script discovers the Visual Studio tools, finds vcpkg through `VCPKG_ROOT`, `PATH`, or `C:\vcpkg`, and runs `vcpkg install --triplet x64-windows` on every build so changed manifests are applied. It then configures, compiles, and runs the tests. Repeat the same command to rebuild and retest; no separate CTest path setup is needed. PowerShell requires the leading `.\` for scripts in the current directory.

On Windows, the renderer handles the AMD switchable-graphics workaround at run time. If Vulkan instance creation or physical-device selection fails and `VK_LAYER_AMD_switchable_graphics` is installed but not already listed in `VK_LOADER_LAYERS_DISABLE`, it appends that layer to the process's existing filters, releases the failed initialization resources, logs one compatibility message, and retries once. This also works when `bin\complex\debug\exe\game.exe` is launched from Explorer; it needs no build-machine probe or rebuild after a driver change.

Set `VVE_DISABLE_AMD_SWITCHABLE_GRAPHICS=1` in the application's environment to apply the filter before its first Vulkan instance is created (in PowerShell: `$env:VVE_DISABLE_AMD_SWITCHABLE_GRAPHICS = '1'`). Only this opt-in helps if the layer crashes the process instead of returning an error. Existing layer filters are preserved in both paths.

Use `release` instead of `debug` for a release build (`release` is also the default without an argument), `--simple` to select Simple Engine, `--no-tests` to skip running CTest, `--docs` to generate the Doxygen documentation, or `--clean` to recreate the selected build directory. MSVC builds use Ninja and `build\complex-<variant>-windows` by default, or `build\<variant>-windows` with `--simple`.

CMake supports `import std` only with Ninja generators, not with the Visual Studio generators. The `debug-windows` and `release-windows` presets therefore also use Ninja with MSVC and the same build directories as the script. They need the compiler environment of Visual Studio: run them from a Developer PowerShell for Visual Studio (or open the folder in Visual Studio, which sets that environment up), not from an ordinary PowerShell window.

For ICODA analysis, build a separate Clang version after installing the dependencies above:

```powershell
.\build_windows_clang.cmd
```

This requires Visual Studio's LLVM and CMake components. It configures the `debug-clang` Ninja preset,
builds the engine, examples and Microsoft's standard-library modules with Clang, and runs CTest.
The compilation database is `build/complex-debug-clang/compile_commands.json`; reload VVE in ICODA after the build.
Use the libclang shipped with that same LLVM installation. Extra CMake options can be passed to the script.

All engine math should go through the exported `vve::math` abstraction layer instead of using raw `glm` types directly. The CMake option `VVE_MATH_USE_DOUBLE` (default `OFF`) selects the scalar type of that layer: `float` with `OFF`, `double` with `ON`. The simple engine currently requires `OFF`: its GPU mirror structs (`RenderVertex`, `FrameUniforms`, `GpuMaterial`) must match the `float` shader layouts, and `static_assert`s stop a build with `VVE_MATH_USE_DOUBLE=ON`.

### Vulkan ICD Selection

The engine links against the Vulkan loader, not directly against individual drivers, and the loader chooses the driver (ICD). On macOS, CMake writes ICD manifests for the drivers shipped with the Vulkan SDK into the build directory: `<build>/vulkan/icd.d/libkosmickrisp_icd.json` for KosmicKrisp and `<build>/vulkan/icd.d/MoltenVK_icd.json` for MoltenVK. To run on KosmicKrisp, point the loader at its manifest when launching:

```bash
VK_ICD_FILENAMES=build/complex-debug-macos/vulkan/icd.d/libkosmickrisp_icd.json bin/complex/debug/exe/testscene
```

The VS Code macOS launch entries and `tools/vscode/run-ctest.sh` set `VK_ICD_FILENAMES` this way, and CTest runs `PostProcessingSmokeTests` with `VK_DRIVER_FILES` pointing to the KosmicKrisp manifest. The engine itself does not choose an ICD at run time. The cache variable `VVE_DEFAULT_VULKAN_ICD` (`system`, `moltenvk`, or `kosmickrisp`; the macOS presets and `build_macos.sh` set `kosmickrisp`) and the manifest paths are passed to the engine library as compile definitions, but the simple engine does not read them. There are no `VVE_VULKAN_ICD` or `VVE_KOSMICKRISP_ICD` environment variables. On macOS, SDL is told to load the Vulkan loader library that CMake found (`SDL_HINT_VULKAN_LIBRARY`).

`vve::Vector<T>` is an alias of `std::vector<T>`, with contiguous storage and `data()`. It follows standard vector invalidation rules: growth may invalidate element pointers, references and iterators. Reserve before borrowing elements, or look them up again after growth.

The public facade is the C++ module `VVEngine` in namespace `vve` (sources in `src/`). It is bound to exactly one engine implementation, selected by the CMake cache variable:

```text
VVE_ENGINE_IMPLEMENTATION_NAMESPACE
```

CMake compiles `src/implementations/<name>.ixx`, the only facade file that names the implementation, together with `src/versions/<name>/`. User code still uses namespace `vve`; implementation code lives in `vve::complex`, `vve::simple` or `vve::webgpu`.

Use `--all` to build Complex and Simple separately in one invocation on Windows, Linux or macOS. For example, `build_windows.cmd --all --no-tests` builds both Release variants without running CTest. Without `--no-tests`, each variant runs its normal test suite. Binaries remain in `bin/complex` and `bin/simple`; `--all` does not combine the engines into one executable.

`complex` is the default. Select `simple` with `--simple` in any of the three platform build scripts, or override the CMake selector in a separate build directory:

```powershell
# in a Developer PowerShell for Visual Studio
cmake --preset release-windows -B build/release-windows -DVVE_ENGINE_IMPLEMENTATION_NAMESPACE=simple
cmake --build build/release-windows
```

On Linux or macOS, use the matching host preset with the same cache variable.
The [Simple engine teaching guide](docs/simple-engine.md) traces a frame through
forward Blinn-Phong or deferred PBR. Both engines run the game, Racer and Island
Delivery examples and share the applicable facade, shadow, MSAA and rendering
tests. Complex additionally runs the full hybrid GI, SMAA and tone-mapping
suites; Simple tests that unsupported feature requests are rejected.

A third implementation, `webgpu`, renders with WebGPU and also runs the examples in a web browser; see
[Browser demos and the webgpu implementation](#browser-demos-and-the-webgpu-implementation).

Link applications to `ViennaVulkanEngine::ViennaVulkanEngine`; it supplies the ImGui and SDL3 headers and compile settings. The engine owns their runtime linkage. Adding their static archives directly to an executable can create separate ImGui contexts and SDL window registries beside the shared engine. Windows static-engine builds propagate these dependencies through CMake automatically.

All six examples import `VVE.ExampleSupport` from `examples/common/ExampleSupport.ixx` and link `vve_example_support`. Its `assetRoot(argv0)` searches the current working directory, then the executable's ancestors for an `assets` directory, falling back to the source root configured through `VVE_ASSET_ROOT`. Its `frameLimit(argc, argv)` reads `--frames`; the default is 0, meaning run until the window closes. CTest always passes an explicit frame limit.

The presets and build scripts are host-aware:
- Windows uses the `x64-windows` vcpkg triplet
- Linux uses the repository's `x64-linux-llvm` overlay triplet so dependencies share the engine's Clang/libc++ ABI. The Linux presets and standalone dependency toolchain default to LLVM 18. `build_linux.sh` uses `VVE_LLVM_VERSION` when set (for example `VVE_LLVM_VERSION=18 ./build_linux.sh debug`), otherwise the newest version with `clang-NN`, `clang++-NN`, `clang-scan-deps-NN` on PATH and `/usr/lib/llvm-NN/lib/libc++.modules.json`. It exports that version for vcpkg, uses CMake from `CMAKE` or PATH and the adjacent CTest (or CTest from PATH), and reuses the build tree unless the compiler changes or `--clean` is requested.
- macOS uses the `arm64-osx` vcpkg triplet

`build_windows.cmd` and `build_macos.sh` run `vcpkg install` automatically. `build_linux.sh` also runs it when vcpkg is available through `VCPKG_ROOT` or PATH, otherwise it skips installation and uses existing packages. The CMake presets require an explicit dependency installation. CMake consumes the installed packages from `vcpkg_installed/<triplet>`; `vcpkg-configuration.json` registers the Linux overlay triplet.

Before the first build, run:

```powershell
.\build_windows.cmd debug  # Windows: install dependencies, configure, build, test

# or

./build_linux.sh debug         # Linux: install dependencies if vcpkg is found, configure, build, test
# (or: vcpkg install --triplet x64-linux-llvm; cmake --preset debug-linux; cmake --build --preset build-debug-linux)

# or

./build_macos.sh debug         # macOS: install dependencies, configure, build, test
# (or: vcpkg install --triplet arm64-osx; cmake --preset debug-macos; cmake --build --preset build-debug-macos)
```

`build_linux.sh` and `build_macos.sh` accept `debug` or `release` (the default), `--simple`, `--clean` and `--no-tests`. The default build directories are `build/complex-<variant>-linux` and `build/complex-<variant>-macos`. With `--simple`, the scripts use `build/<variant>-linux` and `build/macos-<variant>` respectively. The default presets use `build/complex-<preset name>`.

A parent project using `add_subdirectory(ViennaVulkanEngine)` must set `CMAKE_EXPERIMENTAL_CXX_IMPORT_STD` to the gate UUID for its CMake version and `CMAKE_CXX_MODULE_STD` to `ON`, using normal variables before its own `project()`; VVE's settings stay in its directory scope.

Release builds use matching `release-*` presets, for example:

```bash
cmake --preset release-macos-arm64-llvm
cmake --build --preset build-release-macos-arm64-llvm
```

Executables are written to `bin/<engine>/<variant>/exe`, for example `bin/simple/release/exe` or `bin/complex/release/exe`. Shared libraries on Linux and macOS are mirrored to the corresponding `lib` directory next to `exe`. Verification output follows the selected engine's output directory.

VS Code is configured to use CMake Tools variants instead of presets so the `CMake: Select Variant` command offers `Debug` and `Release`. The VS Code variant builds use `build/complex-vscode-debug` and `build/complex-vscode-release` and always the Ninja generator (needed for `import std`). The vcpkg triplet comes from the selected kit, or else from the host default in CMakeLists.txt (`x64-windows`, `x64-linux-llvm`, `arm64-osx`). Select these kits: `Homebrew LLVM arm64` on Apple Silicon macOS, `LLVM 18 libc++ (Linux)` on Linux (both defined in `.vscode/cmake-kits.json`), and a Visual Studio `amd64` kit on Windows.

The VS Code Run and Debug list contains `Windows Debug (choose executable)`, `game`, `testscene`, `postprocessing`, `sponza`, `world tests`, and `all tests`. Except for the first one, each launch asks for `Platform` (`Mac`, `Windows`, `Linux`) and `Variant` (`debug`, `release`) and then runs the matching build task before launch. The Windows-only first entry builds the Windows debug variant and asks which executable to debug. Select the platform that matches the machine running VS Code; these launch options are shared across operating systems, not cross-compilers. On macOS the launch entries set `VK_ICD_FILENAMES` to the KosmicKrisp manifest in `build/complex-<variant>-macos`.

If CMake Tools asks for a kit on Apple Silicon macOS, select `Homebrew LLVM arm64`. The workspace also uses `cmake/toolchains/macos-arm64-homebrew-llvm.cmake` so stale AppleClang kit selections are redirected to the Homebrew LLVM compiler required for `import std`.

On Apple Silicon macOS with Homebrew LLVM, use the arm64 LLVM preset (it loads the vcpkg toolchain from `$VCPKG_ROOT`, so set that variable first):

```bash
brew install ninja llvm
vcpkg install --triplet arm64-osx
cmake --preset debug-macos-arm64-llvm
cmake --build --preset build-debug-macos-arm64-llvm
```

## Installing vcpkg

vcpkg must be installed and available in your PATH before building.

### macOS

**Option 1: Homebrew (recommended)**
```bash
brew install vcpkg
```

**Option 2: Clone and bootstrap**
```bash
git clone https://github.com/Microsoft/vcpkg.git ~/vcpkg
cd ~/vcpkg
./bootstrap-vcpkg.sh
# Add to PATH: export PATH="$HOME/vcpkg:$PATH"
```

**Verify installation:**
```bash
vcpkg version
```

### Linux

```bash
git clone https://github.com/Microsoft/vcpkg.git ~/vcpkg
cd ~/vcpkg
./bootstrap-vcpkg.sh
# Add to PATH: export PATH="$HOME/vcpkg:$PATH"
```

### Windows

Download the latest release from https://github.com/microsoft/vcpkg or clone and bootstrap:
```powershell
git clone https://github.com/Microsoft/vcpkg.git
cd vcpkg
./bootstrap-vcpkg.bat
```

## VS Code

The ordinary build and launch tasks use Complex Engine. Use **Tasks: Run Task > Build simple (choose configuration)** to build the alternative without changing the default launch paths.

The launch entries run these task labels internally: `Build Mac debug`, `Build Mac release`, `Build Windows debug`, `Build Windows release`, `Build Linux debug`, and `Build Linux release`. To run tests in VS Code, use the `world tests` or `all tests` launch entry and choose the desired platform and variant.

## Unit Tests

For an unpacked Vulkan SDK outside the loader's default search directories, set `VK_ADD_LAYER_PATH` to its `share/vulkan/explicit_layer.d`, `VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation` and `VK_LAYER_VALIDATE_SYNC=1` before full Debug CTest runs. The image-quality registrations configure these individually; the other GPU tests also need the layer to be discoverable.

Debug enables the available validation layer and messenger by default. Release enables the same synchronization checks, messenger and error counter only when explicitly requested with `VK_LAYER_VALIDATE_SYNC=1`; ordinary Release startup keeps validation disabled. This lets the unchanged lifecycle assertions verify active validation in both configurations.

`RenderToneMappingMatrixTests` (label `image_quality`) checks none/msaa4 on all three backends, real two-window resize and fenced in-flight tone-map changes. Its analytic vvppl fixture uses colour-grade gain `(2, 0.5, 0.25)` with identity lift/gamma/contrast/saturation. A separate ACES exposure 0.85 followed by Neutral deliberately maps twice; both cases use independent CPU references within one encoded byte. Profiles-layer variants exercise actual UNORM presentation and sRGB without mutable views. IQ-00 preservation still uses immutable references and frozen limits, with separate default-versus-explicit-default checks.

Linux Debug restores the sealed IQ-00 references from `tests/assets/image-quality-reference.tar.gz`. Its two exact-pixel preservation tests use the archived llvmpipe/Mesa 25.2.8 environment (`VVE_IQ_BASELINE_ICD` selects the ICD); the other renderer tests use the normal device selection. CTest also makes the configured Vulkan SDK's validation layers discoverable.

Shared test helpers use `import VVE.TestSupport` and the `vve_test_support` library, defined in `tests/CMakeLists.txt` from `tests/support/TestSupport.ixx`. The `vve::test` helpers configure hidden engines, write text fixtures in each test's build directory, and measure RGBA captures. Scene data, masks, tolerances and assertions remain in the tests. Sponza captures use `VVE_TEST_SPONZA_SCENE`, the configured source path, without runtime asset discovery.

The build scripts run CTest after a successful build, except for the `racer` group. Use `--no-tests` to skip running CTest. To build and test the default engine from the project root:

```powershell
.\build_windows.cmd debug
```

To rerun the tests of an existing build, or to list the registered tests without running them:

```powershell
ctest --test-dir build/complex-debug-windows --output-on-failure
ctest --test-dir build/complex-debug-windows -N
```

For other build directories, use the path reported by the build script. Add `-R <name>` to run selected tests.

Tests that need a window or Vulkan device carry the `gpu` label. Use `ctest --test-dir build/complex-debug-linux -LE gpu -N` to list the CPU subset, and omit `-N` to run it without a display or Vulkan device. Register window/GPU tests with `vve_add_engine_test(<Name> GPU [extra libraries])`. All six example tests also carry the `example` label, selectable with `-L example`. The four Ring Racer game runs take minutes and carry the `racer` label; the build scripts skip them with `-LE racer`, and `ctest --test-dir <build> -L racer` runs them.

`VulkanDeviceRequirementsTests` checks the Vulkan 1.3 version and feature requirements using synthetic capabilities. It belongs to the CPU subset and creates no Vulkan instance, device or window.

`RenderFrameCountTests` checks that an uninitialized render system returns `Error::not_initialized`, then uses a hidden 64×64 window to verify presentation and skipped-frame accounting. `renderedFrameCount()` and rendering FPS advance once when at least one window presents; `lastRenderedWindowCount()` counts the windows actually presented, and is zero when all targets skip. `MultiWindowRenderTests` covers two independently sized windows, renderer opt-out, GUI ownership, post-processing chains, resize and teardown with validation. `captureFrameToPng(WindowHandle, path)` captures one rendered window; `captureFrameToPng(path)` uses the first remaining rendered window.

The simple renderer bounds its in-flight fence wait to 1 second and image acquisition to 100 ms. Fence timeouts and unavailable swapchain images skip the frame silently and increment the implementation diagnostic `ForwardRenderer::skippedFrameCount()`; they do not count as presented frames. Presented frames, temporary skips and fatal failures have distinct internal results. Recoverable swapchain changes remain nonfatal; fatal Vulkan failures reach the public `Engine::step()` and `run()` results with stage and `VkResult` diagnostics retained in the log. A fatal renderer failure stays failed until renderer cleanup. `RenderAcquireActionTests` checks the acquire-result policy without a window or device. Presentation (`vkQueuePresentKHR`) can still block; these limits apply only to the fence and acquire waits.

Opt-in `setGpuTimingReadback(true)` diagnostics report fence-completed `gpu.tonemap_ms`, `gpu.smaa_ms`, `gpu.frame_ms` and actual device/presentation metadata; default frames allocate no queries.

With `BUILD_TESTING`, `vve_add_example_test(<target>)` in `examples/CMakeLists.txt` registers `game`, `testscene`, `sponza` and `simple_forward_demo` with `--frames 3` (`game` uses 180 frames and verifies crate collection) and a 60-second forward timeout. Each has a deferred counterpart using the same executable and public runtime API. These tests run from the repository root. Run all example tests with `ctest --test-dir build/complex-debug-linux -L example --output-on-failure`. The `simple_forward_demo` test passes `--output <build>/examples/simple_forward_demo/verify/simple_forward_demo_capture.png`; without `--output`, the example keeps its executable-relative capture path.

Every test is a C++ executable built from one file in `tests/` and registered in [tests/CMakeLists.txt](tests/CMakeLists.txt) with `vve_add_engine_test`. CTest additionally runs `LightShadowDebugExample` (the `light_shadow_debug` example, which writes `bin/<engine>/<variant>/verify/light_shadow_debug.txt` and `.png`) and `PostProcessingSmokeTests` (`postprocessing --frames 3 --all-effects`, which compiles and runs all 15 effects and fails on a non-zero exit code). Without `--all-effects`, `postprocessing` keeps its default chromatic, vignette, tonemap, greyscale and film grain chain. The rendering tests `SimpleForwardRendererTests`, `RenderTextureDedupTests`, `RenderMaterialImportTests`, `RenderLightingCaptureTests`, `RenderSponzaCaptureTests`, and `RenderMeshDedupTests` open hidden SDL windows (64 to 256 pixels) and need a Vulkan device that can present to them. Tests that pass `visible(false)` window setups also open hidden windows. They use the platform video driver; on a Linux machine without a display (`DISPLAY` and `WAYLAND_DISPLAY` unset), `build_linux.sh` switches to SDL's offscreen driver, which needs a Vulkan driver with `VK_EXT_headless_surface`.

## Ring Racer

`examples/racer` is an intermediate game on the facade: lap racing against three computer cars, a time trial against your ghost, night mode with headlights and a photographed sky, a countryside with grandstand, paddock, town, farm and fields, and engine, tyre, crash and crowd sounds. It shows user systems, the ECS, box colliders in game code, procedural meshes, pitched audio and most render features. When examples are enabled, CMake downloads Kenney's Racing and City Builder starter kits into the ignored `assets/racer/kenney` folders during configuration. See [examples/racer/README.md](examples/racer/README.md). Play it in the browser at <https://hlavacs.github.io/ViennaVulkanEngine/racer.html>.

## Island Air

`examples/island_delivery` is a Full HD cargo-flight game across 256 randomly scattered islands using the VVE facade and ECS.
Start on an island with cargo assigned, fly a textured twin-prop aircraft, land and stop to unload, then receive the next job.
A small map shows a direction arrow and runway orientation; nose-wheel steering allows runway turnarounds. M opens an optional regional chart.
It includes bounded scenery streaming, chase/pilot-eye cameras, PBR scenery, animated water and recorded positional aircraft audio.
CMake downloads hash-pinned external assets into the build directory; the repository contains no game asset binaries.
See [examples/island_delivery/README.md](examples/island_delivery/README.md) for controls, build options and deterministic tests.
Play it in the browser at <https://hlavacs.github.io/ViennaVulkanEngine/island_delivery.html>.

## Rendering features

The `vve::RenderSystem` facade offers a few features a simple game needs:

- Transparency: `setObjectOpacity(object, opacity)` (0 to 1, read back with `objectOpacity`) blends an object over what lies behind it. Imported glTF materials keep their alpha mode: `OPAQUE` ignores alpha, `MASK` cuts holes where the base-colour alpha is below 0.5, and `BLEND` is see-through; OBJ materials with a dissolve below 1 are blended. Transparent objects are drawn after solid ones, far to near, and cast no shadows; cut-out objects cast solid shadows. Before blending, the fully opaque texels of transparent objects write depth, so a large translucent surface such as Sea Keep's sea cannot cover nearer objects whatever the draw order.
- Background: `setBackgroundColor(color)` sets the colour every window clears to (default light blue); `backgroundColor()` reads it.
- Tone mapping: `setToneMapping(ToneMapping{ToneMappingOperator::khronos_neutral, 2})` opts into Khronos PBR Neutral after any configured vvppl chain, on all three backends. `toneMapping()` reads the setting; `setToneMapping({})` restores the legacy output path unless startup SMAA remains selected. `ToneMapping{}` defaults to operator `none` and exposure 1. Setters run between frame calls on the renderer's calling thread and affect the next recorded frame; concurrent setters are not supported. Unknown operators and nonpositive/nonfinite exposures (even with `none`) return `invalid_argument` without changing state. Only RGBA8/BGRA8 sRGB or UNORM with SRGB_NONLINEAR presentation and the required attachment/sample features are supported; unsupported outputs return `platform_error` before frame submission (at the first frame for pre-initialization selections). HDR readback stays linear and untouched. Neutral maps negative RGB (including negative infinity) and NaN to zero, caps positive inputs/infinity at 65504, then saturates exposed channels at 1e6 to prevent overflow; ordinary inputs use the reference curve. Combining vvppl ACES and Neutral tone-maps twice. The adapted [Khronos reference](third_party/KhronosToneMapping/README.md) is pinned and licensed under Apache-2.0.
- Skybox: `setSkybox(panorama)` surrounds every camera with a 2:1 equirectangular image (top row straight up); `clearSkybox()` and `clearScene()` remove it. A missing image returns `Error::io_error`.
- Material lighting: `setMaterialLighting(MaterialLighting::physically_based)` enables GGX direct lighting and approximate illumination/reflections from the skybox. Classic lighting remains the default. `setObjectSurface(object, SurfaceMaterial{.roughness = 0.3F, .metalness = 0.0F})` changes one object's factors without changing shared materials; imported maps still apply. Set colour/texture before surface factors, since those look setters reset the other material properties. Panorama filtering uses eight fixed samples and ordinary mipmaps; it is an inexpensive approximation without local reflections or precomputed irradiance maps.
- Haze: `setAtmosphere(AtmosphereSettings{.density = 0.002F, .height_falloff = 0.01F})` blends surfaces towards the chosen haze colour with distance and decreasing density above `base_height`. Zero density (the default) disables it. This is analytic height fog, with no volumetric clouds or light scattering; the skybox remains unchanged.
- Sky and weather: `setSky(SkySettings{.enabled = true, .cloud_coverage = 0.4F})` replaces the skybox with a physically based sky lit by the first directional light (with a visible sun), and volumetric clouds between `cloud_base` and `cloud_base + cloud_thickness` that drift with the animation time and shade the sun. Distant surfaces fade into the sky, physically based materials reflect it, and `setAtmosphere` then adds weather haze or fog lit by sun and sky instead of its fixed colour. `haze` adds aerosols; coverage 1 gives an overcast sky. World units are read as metres above sea level (y = 0). It is per-pixel ray marching without reflections of the clouds themselves.
- Terrain: `addTerrain(TerrainDescriptor{.columns = 1025, .rows = 1025, .cell_size = 1, .heights = ...})` draws a regular height grid with GPU tessellation: detail follows the camera distance, and only the heights (4 bytes per sample) plus a coarse patch grid live on the GPU, so square-kilometre terrains need a few megabytes instead of hundreds. An optional `base_color_texture` covers the whole grid (u along +X, v along +Z). It returns an ordinary object handle and casts and receives shadows. It needs the `tessellationShader` device feature; without it the terrain is skipped with one warning.
- Water: `addOcean(OceanDescriptor{})` creates a finite 64×64-cell horizontal patch with two analytic waves and reflective lighting. It returns an ordinary object handle, so normal transform, visibility, opacity and removal calls apply; bounds conservatively include wave height. Drive it with `setAnimationTime(AnimationTime{elapsed_seconds})`; the default clock is paused at zero. The patch has no refraction, foam or shoreline simulation.
- Antialiasing: call `setAntialiasing` before the first rendered frame. Modes on **forward, deferred and hybrid_gi** are `none` (default), `msaa4` (four-sample geometry coverage), `smaa` (one sample plus SMAA 1x HIGH), and `msaa4_smaa` (four samples plus SMAA). Implementation `sampleCount()` returns 4 for both four-sample modes and 1 otherwise. Valid late selections, including the active mode, return `Error::already_initialized`; unknown values return `invalid_argument` first, preserving state. Unsupported 4x devices report `Error::platform_error` during initialization, retain the requested mode and allow a retry with `none`. Native-draw pipelines must use `NativeDrawContext::samples`, `colorAttachmentCount`, `colorFormats` and `depthFormat` for each pass. Shadow maps and probe captures remain single-sample. `RenderAntialiasingQualityTests` checks resolved linear HDR against analytic coverage; the Profiles-layer unsupported test covers both four-sample selections and recovery.

The output chain is `hdrImage (linear HDR) -> [vvppl -> postImage] -> [Neutral] -> [SMAA] -> swapchain -> GUI`. `postImage` is used only when a VVE output pass follows vvppl; otherwise the legacy chain writes the swapchain directly. With SMAA selected, Neutral or clamped identity fills `ldrImage`, followed by edges, weights and neighbourhood blending. HIGH retains the reference threshold 0.1, 16 orthogonal / 8 diagonal search steps and corner rounding 25; no temporal reconstruction is provided. AreaTex (160x560 RG8) and SearchTex (64x16 R8) upload once per device with linear clamp sampling; luma samples use point clamp. The mutable RGBA8 sRGB input has a UNORM view for gamma-space edge detection and an sRGB view for linear-light neighbourhood blending. Edge RG8 and weight RGBA8 attachments are linear data, cleared each frame. sRGB presentation encodes once in the attachment; SRGB_NONLINEAR UNORM encodes once in the final shader. PNG readback retains each recorded frame's encoding, channel order and opt-in alpha, so later setting changes cannot cause a second encode. The legacy UNORM path still quantizes linear bytes before CPU PNG encoding. GUI uses authored colours through a UNORM view, or decodes them before opt-in sRGB attachment encoding when mutable swapchain views are unavailable. Unsupported formats, usages, filtering or mutable-view capabilities return `platform_error` before submission. `captureFrameLinear` remains unchanged.

Tone-map and SMAA resources are per window, allocated on demand, rebuilt on resize and retired through submission fences; SMAA lookup tables/samplers are shared per device. Queue barriers order intermediate reads before next-frame overwrites, including frames in flight; no new device-wide waits are added. Disabling Neutral while startup SMAA is selected retains the identity/filter chain. A fresh `none` renderer with no tone mapping allocates no optional output images, pipelines, descriptors or passes and keeps the legacy blit/UNORM capture path. VVE does not detect vvppl tone mappers: combining one with Neutral applies both. `RenderSmaaQualityTests` uses the frozen IQ-03a edge/detail/coverage/outside-mask limits, shared bypass/blur/damage evaluators, engine/native fixtures and opt-in intermediate readback for patterned-then-flat frames. `RenderPostOutputLifecycleTests` covers all AA modes and backends with ordinary in-flight submissions; `RenderPostOutputWindowsTests` adds independent two-window resize, minimize/resume, GUI and shutdown cycles across real sRGB/UNORM presentation with and without mutable views (IQ-03b).

IQ-03a quality acceptance remains incomplete on llvmpipe: the active test detects 4.7158% thin-line coverage error against the frozen 2.5% bound, a SMAA thin-line edge-error ratio of 1.05376 against 1.0, and combined-mode regressions above 0.00390625 versus MSAA. The cutout residual improves, stale-data checks pass, and defaults retain their immutable references. Limits and reference images have not been changed; see the IQ-03a-impl loop-log entry and build-tree evidence for measured results.

- Sprites: `addSprite(size, texture, color, transform)` adds an unlit textured quad that always faces each window's camera; its texture alpha makes it see-through. Only translation and x/y scale apply, and sprites cast no shadows. Particles are many sprites moved by game code.
- Changing looks: `setObjectColor(object, color)` keeps the object's texture and `setObjectTexture(object, path)` keeps its colour. An imported object becomes a plain coloured object; its other PBR values are not kept.
- Shapes and meshes: `addSphere(radius, color, transform)` adds a sphere (equal radii share one mesh). `addMesh(MeshDescriptor)` adds geometry built by game code: positions and triangle indices, optional normals (empty gives flat face normals), UVs (empty gives zero), colour, base-colour texture and transform; mismatched sizes return `Error::invalid_argument`.
- Picking: `objectBounds(object)` returns an object's world box. `raycast(origin, direction, max_distance)` returns the nearest visible object whose box the ray enters, as `RaycastHit{object, distance}`; it tests boxes, not triangles. `screenRay(window, point)` returns the origin and direction of the ray through a window point ((0,0) top left, (1,1) bottom right, like `mousePosition`) from that window's camera.

`RenderMaterialLightingTests`, `RenderEnvironmentTests` and `RenderAntialiasingTests`
check these extensions with deterministic pixel comparisons, saved PNGs and
Vulkan validation. Captures are in `build/<variant>-linux/tests/tmp/<test-name>`
on Linux (the corresponding build directory on other platforms).

Debug builds name the G-buffer images, shadow maps, attachments and pipelines and
label every pass, so a [RenderDoc](docs/RenderDoc.md) capture shows them by name.

Input (`vve::InputState`, `vve::WindowSystem`): `vve::Key` names letters, arrows, Shift, Ctrl, Alt, Space, Enter, Tab, Backspace, Delete, Insert, Home, End, Page Up/Down and F1 to F12; `vve::key('w')` names any letter (either case), digit or punctuation key. The mouse buttons `Key::mouse_left`, `mouse_middle` and `mouse_right` work with `isKeyDown`, `wasKeyPressed` and `wasKeyReleased` like keys. `setMouseCaptured(window, true)` hides the pointer and keeps `mouseDelta` coming at the window border, for mouse look.

Fullscreen: `WindowSetup{}.fullscreen(true)` starts a window in fullscreen at the desktop resolution, and `WindowSystem::setFullscreen(window, on)` switches it later; the renderer follows the new size.

HUD images: `GuiSystem::loadImage(path)` loads an image for the GUI and returns a `GuiImageHandle`; inside a `draw` callback, `imageId(handle)` gives the `ImTextureID` for `ImGui::Image` (0 until the GUI runs and the image is on the GPU, so skip drawing then). Images stay loaded for the engine's lifetime, also across `clearScene`; their bytes are shown unchanged, like ImGui colours. The ImGui descriptor pool holds 16 textures, one of them the font.

## Audio

The engine's `vve::AudioSystem` facade uses SDL3_mixer, installed by the normal
vcpkg manifest build. Obtain it with `world.get<vve::AudioSystem>()`, call
`audio.init()` explicitly, then load a sound and play independent overlapping
voices. Looping, pause/resume, voice and master volume, and resource cleanup are
available without including SDL headers in your game.
`setListener(AudioListener)` and `setSource(voice, AudioSource)` add directional
speaker mixing, clamped inverse-distance attenuation and Doppler; positions use
metres and velocities metres per second. `clearSource(voice)` restores ordinary
2D playback. Listener and source updates are explicit and independent of windows.

The V3 Crate Collector also includes V2's original Dance, Ophelia and Never Get
Out soundtrack. Music starts automatically; choose a track, adjust volume or
pause music in the score overlay. Its music and original attribution are staged
in `audio/v2` beside `game`. The vcpkg manifest enables the MP3 decoder.

Run `bin/<engine>/<variant>/exe/audio_demo` (`.exe` on Windows) for a complete example.
Its original WAV is copied beside the executable; no launch script is required.
See [the audio guide](docs/Audio.md) for the API, error handling and linking from
your own project. Audio tests use a dummy device during CTest.

## Doxygen

If Doxygen is installed, CMake adds a `docs` target. On Windows, generate the documentation from the project root with `build_docs.cmd`, which runs:

```powershell
.\build_windows.cmd debug --no-tests --docs
```

On Linux and macOS, build the target in an existing build directory, for example `cmake --build build/debug-linux --target docs`.

The generated output is written to [docs/build](docs/build). The HTML entry page is usually [docs/build/html/index.html](docs/build/html/index.html).
