# WebGPU for the webgpu engine, set up as in the Vienna WebGPU Engine: its WebGPU-distribution provides the `webgpu`
# target for wgpu-native (default, precompiled), Dawn (WEBGPU_BACKEND=DAWN) or, under Emscripten, emdawnwebgpu.
include(FetchContent)
FetchContent_Declare(webgpu
   GIT_REPOSITORY https://github.com/KaNaDaAT/WebGPU-distribution.git
   GIT_TAG 9175e90e594d744b372c880e2fbcda655fd08d81) # Branch "vienna", as pinned by Vienna-WebGPU-Engine v0.6.
FetchContent_MakeAvailable(webgpu)

# Browser builds cannot use the native vcpkg packages. Fetch the same versions as vcpkg.json's baselines from source;
# OVERRIDE_FIND_PACKAGE lets the unchanged find_package() calls resolve to them. Native builds may opt in for testing.
option(VVE_WEBGPU_FETCH_DEPENDENCIES "Build assimp, glm, imgui, SDL3, SDL3_mixer and stb from source" ${EMSCRIPTEN})
if(NOT VVE_WEBGPU_FETCH_DEPENDENCIES)
   return()
endif()
set(BUILD_SHARED_LIBS OFF)
set(SDL_SHARED OFF)
set(SDL_STATIC ON)
set(SDL_TEST_LIBRARY OFF)
set(SDL_EXAMPLES OFF)
FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.4.0 GIT_SHALLOW TRUE
   OVERRIDE_FIND_PACKAGE)
# SDL_mixer's built-in WAV, MP3 (dr_mp3), Ogg Vorbis (stb_vorbis) and FLAC (dr_flac) decoders need no further libraries.
foreach(option SDLMIXER_VENDORED SDLMIXER_TESTS SDLMIXER_EXAMPLES SDLMIXER_INSTALL SDLMIXER_DEPS_SHARED SDLMIXER_FLAC_LIBFLAC
      SDLMIXER_GME SDLMIXER_MOD SDLMIXER_MP3_MPG123 SDLMIXER_MIDI SDLMIXER_OPUS SDLMIXER_VORBIS_VORBISFILE SDLMIXER_WAVPACK)
   set(${option} OFF)
endforeach()
FetchContent_Declare(SDL3_mixer GIT_REPOSITORY https://github.com/libsdl-org/SDL_mixer.git GIT_TAG release-3.2.2 GIT_SHALLOW TRUE
   GIT_SUBMODULES "" OVERRIDE_FIND_PACKAGE) # The vendored codec submodules are not used.
# The examples load glTF/GLB, OBJ and FBX files.
foreach(option ASSIMP_BUILD_TESTS ASSIMP_BUILD_ASSIMP_TOOLS ASSIMP_INSTALL ASSIMP_WARNINGS_AS_ERRORS
      ASSIMP_BUILD_ALL_IMPORTERS_BY_DEFAULT ASSIMP_BUILD_ALL_EXPORTERS_BY_DEFAULT)
   set(${option} OFF)
endforeach()
foreach(option ASSIMP_NO_EXPORT ASSIMP_BUILD_ZLIB ASSIMP_BUILD_GLTF_IMPORTER ASSIMP_BUILD_OBJ_IMPORTER ASSIMP_BUILD_FBX_IMPORTER)
   set(${option} ON)
endforeach()
FetchContent_Declare(assimp GIT_REPOSITORY https://github.com/assimp/assimp.git GIT_TAG v6.0.4 GIT_SHALLOW TRUE
   OVERRIDE_FIND_PACKAGE)
FetchContent_Declare(glm GIT_REPOSITORY https://github.com/g-truc/glm.git GIT_TAG 1.0.3 GIT_SHALLOW TRUE OVERRIDE_FIND_PACKAGE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.9 GIT_SHALLOW TRUE
   OVERRIDE_FIND_PACKAGE)
FetchContent_Declare(stb GIT_REPOSITORY https://github.com/nothings/stb.git GIT_TAG f75e8d1cad7d90d72ef7a4661f1b994ef78b4e31)
FetchContent_MakeAvailable(SDL3 SDL3_mixer assimp glm imgui stb)

# vcpkg's imgui port builds the core and the requested SDL3 backend into imgui::imgui; stb's headers sit beside glm's.
add_library(imgui STATIC "${imgui_SOURCE_DIR}/imgui.cpp" "${imgui_SOURCE_DIR}/imgui_demo.cpp" "${imgui_SOURCE_DIR}/imgui_draw.cpp"
   "${imgui_SOURCE_DIR}/imgui_tables.cpp" "${imgui_SOURCE_DIR}/imgui_widgets.cpp" "${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp")
target_include_directories(imgui PUBLIC "${imgui_SOURCE_DIR}" "${imgui_SOURCE_DIR}/backends")
target_link_libraries(imgui PUBLIC SDL3::SDL3)
add_library(imgui::imgui ALIAS imgui)
target_include_directories(glm INTERFACE "${stb_SOURCE_DIR}")
