# Included before project() when configuring with Emscripten (emcmake). Emscripten ships libc++ without the sources
# of its `import std` module, so generate them from the LLVM release matching the libc++ headers, as libc++'s own
# libcxx/modules/CMakeLists.txt does. CMake only detects standard-library modules for compilers it inspects itself.
set(EMSCRIPTEN_FORCE_COMPILERS OFF CACHE BOOL "Inspect the Emscripten compilers, including their standard library modules")
# assimp and the engine catch exceptions; the flag must also reach the std module that CMake builds.
string(APPEND CMAKE_C_FLAGS_INIT " -fexceptions")
string(APPEND CMAKE_CXX_FLAGS_INIT " -fexceptions")
string(APPEND CMAKE_EXE_LINKER_FLAGS_INIT " -fexceptions")

if(NOT CMAKE_CXX_STDLIB_MODULES_JSON)
   get_filename_component(vve_emscripten_root "${CMAKE_TOOLCHAIN_FILE}/../../../.." ABSOLUTE)
   file(STRINGS "${vve_emscripten_root}/system/lib/libcxx/include/__config" vve_libcxx_version REGEX "define _LIBCPP_VERSION [0-9]+")
   string(REGEX MATCH "([0-9]+)([0-9][0-9])([0-9][0-9])$" vve_libcxx_version "${vve_libcxx_version}")
   math(EXPR vve_llvm_minor "${CMAKE_MATCH_2}")
   math(EXPR vve_llvm_patch "${CMAKE_MATCH_3}")
   set(vve_llvm_tag "llvmorg-${CMAKE_MATCH_1}.${vve_llvm_minor}.${vve_llvm_patch}")
   set(vve_llvm_dir "${CMAKE_BINARY_DIR}/_deps/libcxx-modules-${vve_llvm_tag}")
   set(vve_modules "${vve_llvm_dir}/libcxx/modules")
   if(NOT EXISTS "${vve_modules}/std.cppm.in")
      message(STATUS "Fetching libc++ module sources (${vve_llvm_tag}) for import std")
      find_package(Git REQUIRED)
      execute_process(COMMAND "${GIT_EXECUTABLE}" clone --quiet --depth 1 --filter=blob:none --sparse --branch "${vve_llvm_tag}"
            https://github.com/llvm/llvm-project.git "${vve_llvm_dir}"
         COMMAND_ERROR_IS_FATAL ANY)
      execute_process(COMMAND "${GIT_EXECUTABLE}" -C "${vve_llvm_dir}" sparse-checkout set libcxx/modules COMMAND_ERROR_IS_FATAL ANY)
   endif()
   file(STRINGS "${vve_modules}/CMakeLists.txt" vve_module_sources REGEX "^ *std(\\.compat)?/[a-z0-9_.]+\\.inc$")
   set(LIBCXX_MODULE_STD_INCLUDE_SOURCES "")
   set(LIBCXX_MODULE_STD_COMPAT_INCLUDE_SOURCES "")
   foreach(source IN LISTS vve_module_sources)
      string(STRIP "${source}" source)
      if(source MATCHES "^std\\.compat/")
         string(APPEND LIBCXX_MODULE_STD_COMPAT_INCLUDE_SOURCES "#include \"${source}\"\n")
      else()
         string(APPEND LIBCXX_MODULE_STD_INCLUDE_SOURCES "#include \"${source}\"\n")
      endif()
   endforeach()
   configure_file("${vve_modules}/std.cppm.in" "${vve_modules}/std.cppm" @ONLY)
   configure_file("${vve_modules}/std.compat.cppm.in" "${vve_modules}/std.compat.cppm" @ONLY)
   set(vve_module_json "")
   foreach(module std std.compat)
      string(APPEND vve_module_json "${vve_module_separator}    {\n      \"logical-name\": \"${module}\",\n"
         "      \"source-path\": \"${vve_modules}/${module}.cppm\",\n      \"is-std-library\": true,\n"
         "      \"local-arguments\": { \"system-include-directories\": [\"${vve_modules}\"] }\n    }")
      set(vve_module_separator ",\n")
   endforeach()
   file(WRITE "${vve_modules}/libc++.modules.json" "{\n  \"version\": 1,\n  \"revision\": 1,\n  \"modules\": [\n${vve_module_json}\n  ]\n}\n")
   set(CMAKE_CXX_STDLIB_MODULES_JSON "${vve_modules}/libc++.modules.json" CACHE FILEPATH "libc++ modules for import std")
endif()
