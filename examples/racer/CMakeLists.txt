# Populate the ignored starter-kit folders before the game can be run.
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/RacerAssets.cmake")

# Optional offline asset tool. Games use the committed images and never run a generator at startup.
if(NOT EMSCRIPTEN)
    find_path(RACER_STB_INCLUDE_DIR stb_image_write.h HINTS "${stb_SOURCE_DIR}" REQUIRED)
    add_executable(racer_bake_ground EXCLUDE_FROM_ALL bake_ground.cpp)
    target_compile_features(racer_bake_ground PRIVATE cxx_std_20)
    target_include_directories(racer_bake_ground PRIVATE "${RACER_STB_INCLUDE_DIR}")
    vve_set_output_dirs(racer_bake_ground)
endif()

# Physics and race rules without rendering, shared by the game and its CPU test.
add_library(racer_logic STATIC)
target_compile_features(racer_logic PUBLIC cxx_std_23)
target_sources(racer_logic PUBLIC FILE_SET CXX_MODULES FILES RacerLogic.ixx RacerCourses.ixx RacerRules.ixx)
if(TARGET vve_windows_std)
    target_link_libraries(racer_logic PUBLIC vve_windows_std)
endif()

add_executable(racer_logic_tests racer_logic_tests.cpp)
target_link_libraries(racer_logic_tests PRIVATE racer_logic)
add_dependencies(racer_logic_tests racer_logic)
vve_set_output_dirs(racer_logic_tests)
add_executable(racer_driving_tests racer_driving_tests.cpp)
target_link_libraries(racer_driving_tests PRIVATE racer_logic)
vve_set_output_dirs(racer_driving_tests)

if(BUILD_TESTING)
    add_test(NAME RacerLogicTests COMMAND racer_logic_tests)
    set_tests_properties(RacerLogicTests PROPERTIES LABELS example TIMEOUT 60)
    add_test(NAME RacerDrivingTests COMMAND racer_driving_tests)
    set_tests_properties(RacerDrivingTests PROPERTIES LABELS "example;physics" TIMEOUT 120)
endif()

# The game: race, view and sound systems over the facade and shared game modules.
add_executable(racer racer.cpp)
target_sources(racer PRIVATE FILE_SET CXX_MODULES FILES RacerScene.ixx RacerWorld.ixx RacerRace.ixx RacerSound.ixx RacerWeather.ixx RacerView.ixx)
target_link_libraries(racer PRIVATE ViennaVulkanEngine::ViennaVulkanEngine vve_example_support racer_logic)
add_dependencies(racer ViennaVulkanEngine)
vve_set_output_dirs(racer)

# GPU game runs carry the label "racer"; the build scripts skip them (ctest -LE racer).
# Run them with: ctest --test-dir <build directory> -L racer --output-on-failure
if(BUILD_TESTING)
    # Bounded autopilot run: 15 s of racing, a capture and a verification file; fails on a wall breach or a bad pick.
    vve_add_renderer_example_test(RacerExample racer --frames 900 --autopilot --width 640 --height 360
        --output "${CMAKE_CURRENT_BINARY_DIR}/verify/racer.png" --verify "${CMAKE_CURRENT_BINARY_DIR}/verify/racer.txt")
    vve_add_renderer_example_test(RacerNightExample racer --frames 600 --autopilot --night --width 640 --height 360
        --output "${CMAKE_CURRENT_BINARY_DIR}/verify/racer_night.png" --verify "${CMAKE_CURRENT_BINARY_DIR}/verify/racer_night.txt")
    vve_add_renderer_example_test(RacerMenuExample racer --frames 3 --menu --width 640 --height 360
        --output "${CMAKE_CURRENT_BINARY_DIR}/verify/racer_menu.png" --verify "${CMAKE_CURRENT_BINARY_DIR}/verify/racer_menu.txt")
    # A solo lap of about 30 s makes the first ghost; the run ends while the ghost drives.
    vve_add_renderer_example_test(RacerGhostExample racer --frames 2400 --autopilot --time-trial --width 640 --height 360
        --output "${CMAKE_CURRENT_BINARY_DIR}/verify/racer_ghost.png" --verify "${CMAKE_CURRENT_BINARY_DIR}/verify/racer_ghost.txt")
    set_tests_properties(RacerExample RacerNightExample RacerMenuExample RacerGhostExample PROPERTIES
        WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" LABELS "gpu;example;racer" ENVIRONMENT "SDL_AUDIO_DRIVER=dummy" TIMEOUT 120)

    # Every layout and weather is rendered with both public backends, for every configured engine.
    function(racer_scene_test track weather)
        vve_add_renderer_example_test(RacerScenery-${track} racer --frames 3 --menu --track ${track} --weather ${weather}
            --width 640 --height 360 --output "${CMAKE_CURRENT_BINARY_DIR}/verify/${track}-${weather}.png"
            --verify "${CMAKE_CURRENT_BINARY_DIR}/verify/${track}-${weather}.txt")
        set_tests_properties(RacerScenery-${track} RacerScenery-${track}Deferred PROPERTIES
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}" LABELS "gpu;example;racer;scenery" TIMEOUT 120)
    endfunction()
    racer_scene_test(ring clear)
    racer_scene_test(pine rain)
    racer_scene_test(coast overcast)
    racer_scene_test(mesa storm)
    racer_scene_test(alpine snow)
    racer_scene_test(harbor rain)
    racer_scene_test(orchard clear)
    racer_scene_test(lake storm)
    racer_scene_test(canyon overcast)
    racer_scene_test(village snow)
    racer_scene_test(summit rain)
    vve_add_renderer_example_test(RacerRainDriving racer --frames 900 --autopilot --track pine --weather rain --width 640 --height 360
        --output "${CMAKE_CURRENT_BINARY_DIR}/verify/pine-driving.png" --verify "${CMAKE_CURRENT_BINARY_DIR}/verify/pine-driving.txt")
    set_tests_properties(RacerRainDriving RacerRainDrivingDeferred PROPERTIES LABELS "gpu;example;racer" TIMEOUT 120)
endif()
