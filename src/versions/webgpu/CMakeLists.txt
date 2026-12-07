target_sources(ViennaVulkanEngine
   PRIVATE
      "${CMAKE_CURRENT_LIST_DIR}/Audio.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/GUI.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/stb_image_write_impl.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Render/Gpu.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Render/RendererResources.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Render/RendererDraw.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Render/RendererShadowPrep.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Render/RenderSceneImport.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Render/RenderSystemScene.cpp"
      "${CMAKE_CURRENT_LIST_DIR}/Render/RenderSystemObjects.cpp"
   PUBLIC
      FILE_SET webgpu_modules TYPE CXX_MODULES FILES
         Types.ixx
         Graph.ixx
         Window.ixx
         Assets.ixx
         GUI.ixx
         Audio.ixx
         Engine.ixx
         Scene.ixx
         Render/Gpu.ixx
         Render/RenderResources.ixx
         Render/Renderer.ixx
         Render/RenderSystem.ixx
)
target_link_libraries(ViennaVulkanEngine PRIVATE webgpu)

# WGSL is compiled at run time; embed shaders/*.wgsl as character arrays. Pieces stay below MSVC's string-literal limit.
set(VVE_WEBGPU_WGSL_HEADER "/// @file\n/// @brief Generated from src/versions/webgpu/shaders/*.wgsl; do not edit.\n")
foreach(shader common lighting material deferred post gui)
   set(path "${CMAKE_CURRENT_LIST_DIR}/shaders/${shader}.wgsl")
   set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${path}")
   file(READ "${path}" text)
   string(LENGTH "${text}" length)
   string(APPEND VVE_WEBGPU_WGSL_HEADER "inline constexpr char ${shader}Wgsl[] =\n")
   foreach(offset RANGE 0 ${length} 8000)
      string(SUBSTRING "${text}" ${offset} 8000 piece)
      string(APPEND VVE_WEBGPU_WGSL_HEADER "R\"wgsl(${piece})wgsl\"\n")
   endforeach()
   string(APPEND VVE_WEBGPU_WGSL_HEADER ";\n")
endforeach()
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/wgsl_shaders.h.in" "${VVE_WEBGPU_WGSL_HEADER}")
configure_file("${CMAKE_CURRENT_BINARY_DIR}/wgsl_shaders.h.in" "${CMAKE_CURRENT_BINARY_DIR}/wgsl_shaders.h" COPYONLY)
target_include_directories(ViennaVulkanEngine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

# A shared wgpu-native or Dawn library sits beside the engine library, where the executables' rpath finds it;
# Windows copies it next to each executable through TARGET_RUNTIME_DLLS.
if(NOT WIN32 AND NOT EMSCRIPTEN AND WEBGPU_RUNTIME_LIB)
   add_custom_target(vve_webgpu_runtime
      COMMAND "${CMAKE_COMMAND}" -E make_directory "${VVE_LIBRARY_OUTPUT_DIR}" "${VVE_PROJECT_LIBRARY_OUTPUT_DIR}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${WEBGPU_RUNTIME_LIB}" "${VVE_LIBRARY_OUTPUT_DIR}"
      COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${WEBGPU_RUNTIME_LIB}" "${VVE_PROJECT_LIBRARY_OUTPUT_DIR}"
      VERBATIM)
   add_dependencies(ViennaVulkanEngine vve_webgpu_runtime)
endif()

if(EMSCRIPTEN)
   # The examples keep their blocking frame loops: ASYNCIFY lets Engine::step() yield to the browser every frame.
   target_link_options(ViennaVulkanEngine INTERFACE -sASYNCIFY -sASYNCIFY_STACK_SIZE=1048576 -sSTACK_SIZE=2097152 -sALLOW_MEMORY_GROWTH)
endif()
