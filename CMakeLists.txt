cmake_minimum_required(VERSION 3.21)
project(ThePlaythings VERSION 0.1.0 LANGUAGES CXX)

include(CTest)
set(fixtures "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures")
add_library(fpp_core STATIC
    core/scene/scene.cpp core/scene/io.cpp
    core/geometry/geometry.cpp core/camera/camera.cpp core/trace/trace.cpp
    core/shading/shading.cpp core/shading/relief.cpp
    core/ascii/ascii.cpp core/render/render.cpp core/control/control.cpp)
target_compile_features(fpp_core PUBLIC cxx_std_20)
target_include_directories(fpp_core PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
set_target_properties(fpp_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_options(fpp_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(fpp_depth tools/depth.cpp)
target_link_libraries(fpp_depth PRIVATE fpp_core)

if(BUILD_TESTING)
    add_executable(fpp_tests tests/core.cpp)
    target_link_libraries(fpp_tests PRIVATE fpp_core)
    add_test(NAME core COMMAND fpp_tests "${fixtures}")
    add_executable(fpp_optics tests/optics.cpp)
    target_link_libraries(fpp_optics PRIVATE fpp_core)
    foreach(group projection wall vertical corners doors limits reference
                  classic_geometry classic_occlusion classic_reference)
        add_test(NAME ${group} COMMAND fpp_optics ${group})
    endforeach()
    add_test(NAME live_scenes COMMAND fpp_optics "${fixtures}")
    add_test(NAME depth COMMAND "${CMAKE_COMMAND}"
        "-Dprogram=$<TARGET_FILE:fpp_depth>"
        "-Doutput=${CMAKE_CURRENT_BINARY_DIR}/depth"
        "-Dexpected=${fixtures}/depth/default"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/depth.cmake")
    add_test(NAME classic_depth COMMAND "${CMAKE_COMMAND}"
        "-Dprogram=$<TARGET_FILE:fpp_depth>"
        "-Doutput=${CMAKE_CURRENT_BINARY_DIR}/depth-classic"
        "-Dexpected=${fixtures}/depth/classic"
        -Dclassic=ON -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/depth.cmake")
endif()

# Offline replayer. It needs neither the game nor DFHack. The font atlas is optional.
set(default_font "")
if(DEFINED ENV{CLASSIC_SOURCE})
    set(default_font "$ENV{CLASSIC_SOURCE}/data/art/curses_640x300.bmp")
endif()
set(FPP_FONT "${default_font}" CACHE FILEPATH "Optional Classic font atlas for pixel tests")
# Game results: draw screen dumps and reproduce exported frames offline.
add_executable(fpp_screen tools/screen.cpp)
target_link_libraries(fpp_screen PRIVATE fpp_core)
add_executable(fpp_frame tools/frame.cpp)
target_link_libraries(fpp_frame PRIVATE fpp_core)
add_executable(fpp_replay tests/replay/replay.cpp)
target_link_libraries(fpp_replay PRIVATE fpp_core)
target_compile_definitions(fpp_replay PRIVATE
    FPP_FIXTURES="${fixtures}")
if(BUILD_TESTING)
    add_executable(fpp_frames tests/frames.cpp)
    target_link_libraries(fpp_frames PRIVATE fpp_core)
    target_compile_definitions(fpp_frames PRIVATE
        FPP_FIXTURES="${fixtures}")
    foreach(group buffers cells sizes wedge revisions atlas)
        add_test(NAME ${group} COMMAND fpp_frames ${group})
    endforeach()
    add_test(NAME font COMMAND fpp_frames font "${FPP_FONT}")
    set_tests_properties(font PROPERTIES SKIP_RETURN_CODE 77)

    add_executable(fpp_visual tests/visual.cpp)
    target_link_libraries(fpp_visual PRIVATE fpp_core)
    target_compile_definitions(fpp_visual PRIVATE
        FPP_FIXTURES="${fixtures}")
    foreach(group gray_wedge contours grayscale gray_hidden
                  lighting materials anchored palettes lit_hidden relief_hidden relief_anchored)
        add_test(NAME ${group} COMMAND fpp_visual ${group})
    endforeach()

    add_executable(fpp_relief tests/relief.cpp)
    target_link_libraries(fpp_relief PRIVATE fpp_core)
    target_compile_definitions(fpp_relief PRIVATE
        FPP_GAME_SHOTS="${fixtures}/game/relief"
        FPP_FIXTURES="${fixtures}")
    foreach(group relief_ink relief_contact relief_masks relief_routes)
        add_test(NAME ${group} COMMAND fpp_relief ${group})
    endforeach()

    add_executable(fpp_control tests/control.cpp)
    target_link_libraries(fpp_control PRIVATE fpp_core)
    foreach(group control_steps control_turns control_decisions control_heading)
        add_test(NAME ${group} COMMAND fpp_control ${group})
    endforeach()
    add_test(NAME control_rotation COMMAND fpp_control control_rotation
        "${fixtures}")

    add_executable(fpp_motion tests/motion.cpp)
    target_link_libraries(fpp_motion PRIVATE fpp_core)
    target_compile_definitions(fpp_motion PRIVATE
        FPP_REFERENCES="${fixtures}/game")
    add_test(NAME motion_frames COMMAND fpp_motion "${fixtures}/game/motion")

    function(replay_test name baseline)
        add_test(NAME ${name} COMMAND "${CMAKE_COMMAND}"
            "-Dprogram=$<TARGET_FILE:fpp_replay>"
            "-Doutput=${CMAKE_CURRENT_BINARY_DIR}/${name}"
            "-Dexpected=${fixtures}/replay/${baseline}"
            "-Doptions=${ARGN}"
            "-Ddepth=${fixtures}/depth/classic"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/replay/replay.cmake")
    endfunction()
    replay_test(replay diagnostic --profile diagnostic)
    replay_test(gray_replay grayscale --profile grayscale)
    replay_test(classic_replay surfaces --profile surfaces)
    replay_test(relief_replay relief)
    add_test(NAME game_frames COMMAND "${CMAKE_COMMAND}" "-Dprogram=$<TARGET_FILE:fpp_frame>"
        "-Ddir=${fixtures}/game/surfaces"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/game-frames.cmake")
    add_test(NAME camera_game_frames COMMAND "${CMAKE_COMMAND}" "-Dprogram=$<TARGET_FILE:fpp_frame>"
        "-Ddir=${fixtures}/game/camera"
        "-Dnorth=gate$<SEMICOLON>door-closed$<SEMICOLON>door-opened$<SEMICOLON>field$<SEMICOLON>corridor"
        "-Dnorth_reference=${fixtures}/game/relief"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/game-frames.cmake")
    add_test(NAME relief_game_frames COMMAND "${CMAKE_COMMAND}" "-Dprogram=$<TARGET_FILE:fpp_frame>"
        "-Ddir=${fixtures}/game/relief"
        "-Dreference=${fixtures}/game/surfaces"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/game-frames.cmake")
endif()

option(FPP_DFHACK "Build the optional DFHack 53.17-r1 plugin for Linux" OFF)
if(FPP_DFHACK)
    add_subdirectory(plugin)
endif()
