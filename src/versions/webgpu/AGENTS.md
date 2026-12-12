# WebGPU Engine

- Keep this implementation independent. Use `vve::webgpu` and `VVEngine.WebGPU` modules. Do not import, include, or link sources from any other engine.
- Keep the public contract in `src/`. Reuse shared facade types; keep implementation data, WGSL shaders and passes local.
- Use only the WebGPU C API (`webgpu/webgpu.h`) so that wgpu-native, Dawn and emdawnwebgpu (browser) build the same code. Guard browser-only code with `__EMSCRIPTEN__`.
- Keep window, GUI, audio, and WebGPU resources under the owning engine. Preserve the one-instance rule and support multiple windows within it.
- Features WebGPU cannot provide (tessellated terrain, Vulkan native draws, vvppl post-processing) return `Error::unsupported_feature`.
- Build and test with `-DVVE_ENGINE_IMPLEMENTATION_NAMESPACE=webgpu` in a separate build directory; see `docs/webgpu.md` for the browser build.
- Scene passes select CCW, reflected CW or double-sided pipelines from each instance's composed transform and material. Keep transparent colour and opaque-texel depth culling consistent. Camera-facing sprites use their generated quad orientation. `WebGpuCullingTests` checks both backends, including opaque front/rear triangles within one BLEND mesh, and also builds as a browser test page with `BUILD_TESTING=ON`.
