#!/usr/bin/env bash
# Builds the examples with the webgpu engine for the browser and stages them as a static site.
# Needs CMake 4, Ninja, git and an activated emsdk 5.0.6 (source emsdk_env.sh). See docs/webgpu.md.
# Usage: ./build_web.sh [site-directory]   then e.g.: python3 -m http.server -d build/webgpu-web/site
set -euo pipefail
cd "$(dirname "$0")"

if ! command -v emcmake >/dev/null 2>&1; then
  printf 'emcmake not found. Install emsdk 5.0.6 and run: source <emsdk>/emsdk_env.sh\n' >&2
  exit 1
fi
BUILD_DIR="build/webgpu-web"
SITE_DIR="${1:-$BUILD_DIR/site}"

emcmake cmake -S . -B "$BUILD_DIR" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DVVE_ENGINE_IMPLEMENTATION_NAMESPACE=webgpu -DBUILD_TESTING=OFF
cmake --build "$BUILD_DIR" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-$(nproc 2>/dev/null || printf '4')}"

# Each example is an .html page with its .js, .wasm and, when it has assets, a preloaded .data package.
mkdir -p "$SITE_DIR"
cp examples/web/index.html "$SITE_DIR/"
for page in bin/webgpu-web/release/exe/*.html; do
  base="${page%.html}"
  cp "$page" "$base.js" "$base.wasm" "$SITE_DIR/"
  if [ -f "$base.data" ]; then cp "$base.data" "$SITE_DIR/"; fi
done
printf 'Browser demos staged in %s\n' "$SITE_DIR"
