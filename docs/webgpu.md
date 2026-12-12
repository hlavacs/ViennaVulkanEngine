# The webgpu engine

`webgpu` is a third implementation of the Vienna Vulkan Engine API, next to `complex` and `simple`. It renders with
WebGPU instead of Vulkan, so the same example sources also run in a web browser. Select it with
`-DVVE_ENGINE_IMPLEMENTATION_NAMESPACE=webgpu` in a separate build directory; user code still imports `VVEngine` and
uses namespace `vve`, while the implementation lives in `src/versions/webgpu` (namespace `vve::webgpu`).

The browser demos run at <https://hlavacs.github.io/ViennaVulkanEngine/>: the simple forward demo, the test scene, the
Crate Collector game, the hierarchy car, the light and shadow debug scene, Sea Keep (Sponza), Ring Racer and Island Air.

The WebGPU setup follows the [Vienna WebGPU Engine](https://github.com/hlavacs/Vienna-WebGPU-Engine): its
WebGPU-distribution provides wgpu-native by default (precompiled), Dawn with `-DWEBGPU_BACKEND=DAWN`, and emdawnwebgpu in
the browser. The engine uses only the standard C API (`webgpu/webgpu.h`), so all three compile the same code. Its WGSL
shaders in `src/versions/webgpu/shaders` are built on that engine's shader library (GGX, PCF shadows, equirectangular
sky, G-buffer composition) and evaluate VVE's light, material and sky data, so the examples look as they do on the
Vulkan engines.

## What it renders

Windows, input, assets, audio, the scene graph and the GUI are shared with the other engines. The renderer provides the
forward and the deferred backend, classic and physically based materials with all glTF maps, shadow maps for up to ten
spot, point and directional lights (four cascades each), the sky panorama, the physical sky with clouds and haze,
water waves, sprites, transparency, 4x MSAA (forward; the deferred backend draws without it), Khronos PBR Neutral tone
mapping, Dear ImGui with HUD images, PNG and linear captures, and the shadow-depth diagnostics. As in the Vulkan engines,
blended (glTF `BLEND`) surfaces first write depth where their texels are opaque and then blend far to near, so a large
translucent surface such as Sea Keep's sea cannot cover nearer geometry.

Imported materials retain their single- or double-sided setting in forward, G-buffer and transparent passes. A
reflected world transform selects clockwise front faces, while ordinary geometry uses counter-clockwise front faces.
The transparent depth pre-pass uses the same culling as its colour pass. Native `WebGpuCulling-forward` and
`WebGpuCulling-deferred` tests cover imported and procedural geometry, overlapping opaque texels in a BLEND mesh,
and a translucent sea behind opaque BLEND geometry while raised cameras reverse object-origin sorting order.
With `BUILD_TESTING=ON`, browser builds also provide `WebGpuCullingTests.html`, which accepts `?renderer=deferred`.

Requests that need features the webgpu engine does not have yet return `Error::unsupported_feature`: the `hybrid_gi`
backend, SMAA, tessellated terrain (`addTerrain`) and Vulkan native draws (`setNativeDraw`). A vvppl post-processing
setup is accepted and ignored, because vvppl records Vulkan commands; Island Air therefore uses the built-in tone
mapping at the same exposure (without the vignette), and the post-processing example is not built for this engine. The
white-box tests in `tests/` inspect the Vulkan engines and are skipped; the example runs registered in
`examples/CMakeLists.txt` (forward and deferred) test this engine.

## Native build

vcpkg provides the same packages as for the other engines; CMake downloads the WebGPU distribution and the wgpu-native
binary while configuring. The Vulkan SDK and Slang are not needed.

```powershell
cmake --preset release-windows -B build/webgpu-release-windows -DVVE_ENGINE_IMPLEMENTATION_NAMESPACE=webgpu
cmake --build build/webgpu-release-windows
```

On Linux and macOS use the matching preset. Executables are written to `bin/webgpu/<variant>/exe`; the wgpu-native
library is copied next to them (Windows) or to the `lib` directory beside them.

## Browser build

The browser build needs CMake 4, Ninja, git and [emsdk](https://emscripten.org/docs/getting_started/downloads.html)
5.0.6. It builds assimp, glm, Dear ImGui, SDL3, SDL3_mixer and stb from source (`VVE_WEBGPU_FETCH_DEPENDENCIES`, on for
Emscripten), at the versions vcpkg uses natively.

```bash
source <emsdk>/emsdk_env.sh
./build_web.sh                                   # stages the demos in build/webgpu-web/site
python3 -m http.server -d build/webgpu-web/site  # open http://localhost:8000
```

Each example becomes a page (`examples/web/shell.html`) with its assets preloaded into the virtual file system, and
`examples/web/index.html` lists them. `vve_web_example(<target> <directory>[@<mount>] ...)` in
`examples/CMakeLists.txt` names the directories to preload; relative paths start at the repository root, and Island Air
preloads its downloaded asset cache (`VVE_ISLAND_ASSET_DIR`, about 13 MB). URL parameters become program options: `game.html?renderer=deferred` runs
`game --renderer deferred`. The examples keep their blocking frame loops; with ASYNCIFY, `Engine::step()` returns
control to the browser until its next animation frame, which presents the canvas and delivers input.

Audio uses SDL's Emscripten backend, which refills its buffer from the browser's event loop, that is, only between
frames. The webgpu engine therefore asks for 4096 sample frames in the browser (about 90 ms at 44.1 kHz) instead of
SDL's 2048, so that a slow frame does not empty the buffer and make the sound crackle. Browsers start audio only after
the first click on the page.

Emscripten ships libc++ without the sources of its `import std` module. When CMake is configured with the Emscripten
toolchain, `cmake/EmscriptenImportStd.cmake` fetches `libcxx/modules` from the LLVM release that matches Emscripten's
libc++ and points CMake at them.

## Publishing the demos

`.github/workflows/web-demo.yml` runs `build_web.sh` and deploys the site to GitHub Pages when a tag is pushed:

```text
git tag web-demo-5
git push origin web-demo-5
```

The workflow can also be started by hand (**Actions > Web Demos > Run workflow**), but GitHub offers that button only
once the workflow file is on the default branch. Two repository settings are needed once: **Settings > Pages > Source**
set to **GitHub Actions**, and the `github-pages` environment (**Settings > Environments**) allowing deployments from
tags, either with no restriction or with a tag rule such as `*`. The demos then run at
`https://<owner>.github.io/<repository>/`, for this repository <https://hlavacs.github.io/ViennaVulkanEngine/>. Visitors
need a browser with WebGPU (current Chrome and Edge, Firefox 141+ on Windows, Safari 26).
