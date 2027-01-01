cmake_minimum_required(VERSION 3.24)
project(ecumene VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "" FORCE)
endif()

# --- Third party (THIRDPARTY.md) -------------------------------------------

if(NOT EXISTS "${CMAKE_SOURCE_DIR}/extern/SDL/CMakeLists.txt")
  message(FATAL_ERROR "extern/SDL is missing: run `git submodule update --init`")
endif()
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/SDL EXCLUDE_FROM_ALL)

add_library(tinyexr STATIC extern/tinyexr/impl.cpp extern/tinyexr/miniz.c)
target_include_directories(tinyexr PUBLIC extern/tinyexr)

add_library(tomlplusplus INTERFACE)
target_include_directories(tomlplusplus INTERFACE extern/tomlplusplus)

add_library(ecumene_warnings INTERFACE)
target_compile_options(ecumene_warnings INTERFACE
  $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion>
  $<$<CXX_COMPILER_ID:MSVC>:/W4>)

# --- Shaders: GLSL compute, compiled to SPIR-V and embedded in the binary ---
# (DESIGN.md §2). MSL and DXIL come from SDL_shadercross when other platforms
# are built; on Linux, SPIR-V is all Vulkan needs.

find_program(GLSLC glslc REQUIRED)
file(GLOB ECUMENE_SHADERS CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/shaders/*.comp")
set(ECUMENE_SPV)
foreach(src IN LISTS ECUMENE_SHADERS)
  get_filename_component(stem "${src}" NAME_WE)
  set(spv "${CMAKE_BINARY_DIR}/shaders/${stem}.spv")
  add_custom_command(
    OUTPUT "${spv}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/shaders"
    COMMAND "${GLSLC}" -fshader-stage=compute --target-env=vulkan1.1 -O
            -I "${CMAKE_SOURCE_DIR}/shaders" -MD -MF "${spv}.d" -o "${spv}" "${src}"
    DEPENDS "${src}"
    DEPFILE "${spv}.d"
    COMMENT "glslc ${stem}.comp"
    VERBATIM)
  list(APPEND ECUMENE_SPV "${spv}")
endforeach()
set(ECUMENE_SHADER_CPP "${CMAKE_BINARY_DIR}/shaders/embedded_shaders.cpp")
add_custom_command(
  OUTPUT "${ECUMENE_SHADER_CPP}"
  COMMAND "${CMAKE_COMMAND}" -DOUT=${ECUMENE_SHADER_CPP} "-DFILES=${ECUMENE_SPV}"
          -P "${CMAKE_SOURCE_DIR}/cmake/embed_shaders.cmake"
  DEPENDS ${ECUMENE_SPV} "${CMAKE_SOURCE_DIR}/cmake/embed_shaders.cmake"
  COMMENT "Embedding shaders"
  VERBATIM)

# --- The core, the command line, the tests ---------------------------------

add_library(ecumene_core STATIC
  src/core/cube.cpp
  src/core/gpu.cpp
  src/core/world.cpp
  src/core/params.cpp
  src/core/presets.cpp
  src/core/profile.cpp
  src/core/png.cpp
  src/core/outputs.cpp
  src/core/gltf.cpp
  src/core/snis.cpp
  src/core/sweep.cpp
  src/core/bake.cpp
  src/core/air.cpp
  src/core/derive.cpp
  src/core/draw.cpp
  src/core/star.cpp
  src/core/conditions.cpp
  src/core/detail.cpp
  src/flow/flow_model.cpp
  src/flow/sim.cpp
  src/flow/surface.cpp
  src/flow/solver.cpp
  src/flow/giant.cpp
  src/flow/spectrum.cpp
  src/flow/rings.cpp
  src/flow/look.cpp
  src/rock/rocky.cpp
  src/rock/landscape.cpp
  src/rock/hotspots.cpp
  src/rock/plates.cpp
  src/rock/history.cpp
  src/rock/lid.cpp
  src/rock/state.cpp
  src/rock/stamps.cpp
  src/rock/climate.cpp
  src/rock/sand.cpp
  src/rock/glacier.cpp
  src/rock/pools.cpp
  src/rock/locked_air.cpp
  src/rock/weather.cpp
  src/rock/impacts.cpp
  "${ECUMENE_SHADER_CPP}")
target_include_directories(ecumene_core PUBLIC src)
# Lifted from fluid_advect as it was, so tests can hold it to fluid_advect bit for bit.
set_source_files_properties(src/flow/flow_model.cpp PROPERTIES COMPILE_OPTIONS "$<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wno-conversion>")
# No multiply and add in one rounding, which Apple's chips would do: a world comes out the same on every
# machine, and giants' options match new_planet.py's to the last digit.
target_compile_options(ecumene_core PUBLIC $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-ffp-contract=off>)
target_compile_definitions(ecumene_core PUBLIC ECUMENE_VERSION="${PROJECT_VERSION}")
if(WIN32)   # M_PI, which Windows' headers hold back in standard C++
  target_compile_definitions(ecumene_core PUBLIC _USE_MATH_DEFINES)
  if(MINGW)   # one .exe that runs without the compiler's own libraries beside it
    target_link_options(ecumene_core PUBLIC -static)
  endif()
endif()
target_link_libraries(ecumene_core PUBLIC SDL3::SDL3-static PRIVATE tinyexr tomlplusplus ecumene_warnings)

add_executable(ecumene src/cli/main.cpp)
target_link_libraries(ecumene PRIVATE ecumene_core ecumene_warnings)

include(CTest)
if(BUILD_TESTING)
  add_executable(test_cube tests/test_cube.cpp)
  target_link_libraries(test_cube PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME cube COMMAND test_cube)

  add_executable(test_world tests/test_world.cpp)
  target_link_libraries(test_world PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME world COMMAND test_world "${CMAKE_SOURCE_DIR}/worlds")
  add_executable(test_gltf tests/test_gltf.cpp)
  target_link_libraries(test_gltf PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME gltf COMMAND test_gltf)
  add_executable(test_detail tests/test_detail.cpp)
  target_link_libraries(test_detail PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME detail COMMAND test_detail)
  add_executable(test_landscape tests/test_landscape.cpp)
  target_link_libraries(test_landscape PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME landscape COMMAND test_landscape)
  add_executable(test_climate tests/test_climate.cpp)
  target_include_directories(test_climate PRIVATE tests)
  target_link_libraries(test_climate PRIVATE ecumene_core ecumene_warnings)
  foreach(part bands map odd1 odd2)   # side by side: a minute in one piece
    add_test(NAME climate_${part} COMMAND test_climate ${part})
  endforeach()
  add_executable(test_sand tests/test_sand.cpp)
  target_include_directories(test_sand PRIVATE tests)
  target_link_libraries(test_sand PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME sand COMMAND test_sand)
  add_executable(test_glacier tests/test_glacier.cpp)
  target_include_directories(test_glacier PRIVATE tests)
  target_link_libraries(test_glacier PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME glacier COMMAND test_glacier)

  add_executable(test_pools tests/test_pools.cpp)
  target_include_directories(test_pools PRIVATE tests)
  target_link_libraries(test_pools PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME pools COMMAND test_pools)
  add_executable(test_impacts tests/test_impacts.cpp)
  target_include_directories(test_impacts PRIVATE tests)
  target_link_libraries(test_impacts PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME impacts COMMAND test_impacts)

  # tools/sheet.py, tools/diversity.py and globe.py's lighting (no GPU needed).
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME sheet COMMAND ${Python3_EXECUTABLE} -m unittest tests.test_sheet
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
    add_test(NAME terrain COMMAND ${Python3_EXECUTABLE} -m unittest tests.test_terrain
             WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
  endif()

  add_executable(test_gpu tests/test_gpu.cpp)
  target_link_libraries(test_gpu PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME gpu COMMAND test_gpu)
  set_tests_properties(gpu PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(test_bake tests/test_bake.cpp)
  target_link_libraries(test_bake PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME bake COMMAND test_bake)
  set_tests_properties(bake PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(test_flow tests/test_flow.cpp)
  target_include_directories(test_flow PRIVATE tests)
  target_link_libraries(test_flow PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME flow COMMAND test_flow "${CMAKE_SOURCE_DIR}/tests/data/flow_reference.bin")

  add_executable(test_advect tests/test_advect.cpp)
  target_include_directories(test_advect PRIVATE tests)
  target_link_libraries(test_advect PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME advect COMMAND test_advect "${CMAKE_SOURCE_DIR}/tests/data/advect_reference.bin")
  set_tests_properties(advect PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(test_surface tests/test_surface.cpp)
  target_include_directories(test_surface PRIVATE tests)
  target_link_libraries(test_surface PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME surface COMMAND test_surface "${CMAKE_SOURCE_DIR}/tests/data/surface_reference.bin")
  set_tests_properties(surface PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(test_finish tests/test_finish.cpp)
  target_include_directories(test_finish PRIVATE tests)
  target_link_libraries(test_finish PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME finish COMMAND test_finish "${CMAKE_SOURCE_DIR}/tests/data/finish_reference.bin")

  add_executable(test_rocky tests/test_rocky.cpp)
  target_include_directories(test_rocky PRIVATE tests)
  target_link_libraries(test_rocky PRIVATE ecumene_core ecumene_warnings)
  foreach(part base model lid longitude craters carves wear cyclones lakes life air)   # ~30 min in all (the twins, sweeps, bakes at 512); apart, so ctest -j runs them side by side
    add_test(NAME rocky_${part} COMMAND test_rocky "${CMAKE_SOURCE_DIR}/worlds" ${part})
    set_tests_properties(rocky_${part} PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 3600)
  endforeach()

  add_executable(test_look tests/test_look.cpp)
  target_include_directories(test_look PRIVATE tests)
  target_link_libraries(test_look PRIVATE ecumene_core ecumene_warnings)
  foreach(part monsoon locked deep_sea salt sand no_sand ice_lakes cool_thin_seas cool_seas cold_hazy dust lava clouds islands mare plumes cracks icy_craters polar night_frost weather cloud_systems locked_clouds weather_seed cloud_edges materials small_seas slopes lava_crust scarce_snow giant_bands hot_night frozen_sea floes streaks)   # each quick and apart, so ctest -j runs them side by side
    add_test(NAME look_${part} COMMAND test_look "${CMAKE_SOURCE_DIR}/worlds" ${part})
    set_tests_properties(look_${part} PROPERTIES SKIP_RETURN_CODE 77)
  endforeach()

  add_executable(test_giant tests/test_giant.cpp)
  target_include_directories(test_giant PRIVATE tests)
  target_link_libraries(test_giant PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME giant COMMAND test_giant "${CMAKE_SOURCE_DIR}/tests/data/giant_reference.txt" "${CMAKE_SOURCE_DIR}/worlds/giants")
  set_tests_properties(finish PROPERTIES SKIP_RETURN_CODE 77)

  add_executable(test_spectrum tests/test_spectrum.cpp)
  target_include_directories(test_spectrum PRIVATE tests)
  target_link_libraries(test_spectrum PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME spectrum COMMAND test_spectrum)

  add_executable(test_rings tests/test_rings.cpp)
  target_include_directories(test_rings PRIVATE tests)
  target_link_libraries(test_rings PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME rings COMMAND test_rings "${CMAKE_SOURCE_DIR}/tests/data/ring_reference.txt")

  add_executable(test_solver tests/test_solver.cpp)
  target_include_directories(test_solver PRIVATE tests)
  target_link_libraries(test_solver PRIVATE ecumene_core ecumene_warnings)
  add_test(NAME solver COMMAND test_solver "${CMAKE_SOURCE_DIR}/tests/data/solver_reference.bin")
  set_tests_properties(solver PROPERTIES SKIP_RETURN_CODE 77)

  # The ones that take seconds each, even on a software driver (as on GitHub): `ctest -L quick`. All of them take most of an hour.
  set_tests_properties(cube world gltf detail climate_bands climate_odd1 sand glacier pools impacts gpu bake flow
    advect surface finish spectrum rings solver
    look_monsoon look_mare look_plumes look_cracks
    PROPERTIES LABELS quick)
  if(Python3_Interpreter_FOUND)
    set_tests_properties(sheet terrain PROPERTIES LABELS quick)
  endif()
endif()
