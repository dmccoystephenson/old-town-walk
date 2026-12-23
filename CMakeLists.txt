cmake_minimum_required(VERSION 3.24)
project(old-town-walk VERSION 0.9.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# A release needs no Visual C++ runtime installed.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
# Source paths that reach the program through __FILE__ stay relative, so a build names no folder on the machine.
if(MSVC)
  file(TO_NATIVE_PATH "${CMAKE_SOURCE_DIR}" _source_dir)
  add_compile_options("/d1trimfile:${_source_dir}")
else()
  add_compile_options(-ffile-prefix-map=${CMAKE_SOURCE_DIR}=.)
endif()

# Strata, pinned to a full commit SHA (see strata.ref). Not cached, so a new ref reaches an existing build.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/strata.ref" _strata_ref)
string(STRIP "${_strata_ref}" _strata_ref)
option(OLD_TOWN_WALK_WITH_WINDOW "Build Strata's SDL3 window surface (interactive viewer)" ON)

# The browser build: Emscripten, Strata's WebGL 2 backend and its web kit, which owns the context, so no SDL.
if(EMSCRIPTEN)
  set(OLD_TOWN_WALK_WITH_WINDOW OFF CACHE BOOL "" FORCE)
  add_compile_options(-fwasm-exceptions)
  add_link_options(-fwasm-exceptions -sALLOW_MEMORY_GROWTH=1)
  set(STRATA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(STRATA_WITH_SIM OFF CACHE BOOL "" FORCE)
endif()

include(FetchContent)
set(STRATA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(STRATA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(STRATA_WITH_USD OFF CACHE BOOL "" FORCE)
set(STRATA_WITH_SDL ${OLD_TOWN_WALK_WITH_WINDOW} CACHE BOOL "" FORCE)
FetchContent_Declare(strata
  GIT_REPOSITORY https://github.com/Preponderous-Software/strata.git
  GIT_TAG ${_strata_ref})
FetchContent_MakeAvailable(strata)

# streetkit, the map library this game is built on, pinned like Strata (see streetkit.ref).
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/streetkit.ref" _streetkit_ref)
string(STRIP "${_streetkit_ref}" _streetkit_ref)
set(STREETKIT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(streetkit
  GIT_REPOSITORY https://github.com/Preponderous-Software/streetkit.git
  GIT_TAG ${_streetkit_ref})
FetchContent_MakeAvailable(streetkit)

add_library(old_town_walk_tiles INTERFACE)
target_include_directories(old_town_walk_tiles INTERFACE app)
target_link_libraries(old_town_walk_tiles INTERFACE streetkit::streetkit)

if(EMSCRIPTEN)
  add_executable(old-town-walk-web app/web_main.cpp)
  target_link_libraries(old-town-walk-web PRIVATE old_town_walk_tiles strata::static)
  target_include_directories(old-town-walk-web PRIVATE "${strata_SOURCE_DIR}/web/kit")
  target_compile_options(old-town-walk-web PRIVATE -Wall -Wextra -Wno-unused-function)
  set_target_properties(old-town-walk-web PROPERTIES OUTPUT_NAME walk SUFFIX ".js")
  # The kit's exports (Strata's web/kit/build-kit.sh), plus this page's. wasmBinary is in the incoming
  # list so that the bytes the loading shell fetched are not downloaded a second time.
  set(_incoming "ENVIRONMENT,arguments,canvas,dynamicLibraries,elementPointerLock,instantiateWasm,locateFile")
  string(APPEND _incoming ",monitorRunDependencies,noExitRuntime,noInitialRun,onAbort,onExit,onRuntimeInitialized,postRun")
  string(APPEND _incoming ",preInit,preRun,print,printErr,setStatus,statusMessage,stderr,stdin,stdout,thisProgram,wasm")
  string(APPEND _incoming ",websocket,wasmBinary")
  set(_exports "_malloc,_free,_sk_init,_sk_restore,_sk_kit_version,_sk_resize,_sk_set_quality,_sk_set_camera,_sk_set_sun")
  string(APPEND _exports ",_sk_view_proj,_sk_stats,_sk_frame")
  string(APPEND _exports ",_otw_start,_otw_tile,_otw_step,_otw_toggle_fly,_otw_set_radius,_otw_status,_otw_jump,_otw_set_speeds,_otw_limit,_otw_go_to_start,_otw_travel,_otw_toggle_bike,_otw_set_bike_speed,_otw_set_fov")
  string(APPEND _exports ",_otw_set_lamps,_otw_night,_otw_load_transit,_otw_set_clock,_otw_toggle_buses,_otw_set_weather,_otw_set_date,_otw_weather,_otw_set_holiday,_otw_holiday")
  target_link_options(old-town-walk-web PRIVATE
    -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 -sENVIRONMENT=web -sMODULARIZE=1 -sEXPORT_NAME=createWalk
    -sSTACK_SIZE=1MB -sINITIAL_MEMORY=96MB
    "-sEXPORTED_FUNCTIONS=${_exports}" "-sINCOMING_MODULE_JS_API=${_incoming}"
    -sEXPORTED_RUNTIME_METHODS=HEAPF32,HEAP32,HEAPU8,stringToNewUTF8,UTF8ToString)
else()
  add_executable(old-town-walk app/main.cpp)
  find_package(Threads REQUIRED)  # the tile reader
target_link_libraries(old-town-walk PRIVATE old_town_walk_tiles strata::static Threads::Threads)
  # The controller is read through SDL3's gamepad API (streetkit's app/gamepad_sdl.h); Strata links SDL3 privately, so its headers are named here.
  target_link_libraries(old-town-walk PRIVATE SDL3::Headers)
endif()
if(NOT MSVC AND NOT EMSCRIPTEN)
  target_compile_options(old-town-walk PRIVATE -Wall -Wextra)
endif()
if(EMSCRIPTEN)
  return()  # The tests below run natively; web/smoke tests the page.
endif()

enable_testing()
add_executable(test_app tests/cpp/test_app.cpp)
target_compile_definitions(test_app PRIVATE OTW_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")  # the README is checked against the help
target_link_libraries(test_app PRIVATE old_town_walk_tiles strata::static Threads::Threads)  # strata for the header the reader shares with the stream
add_test(NAME app_units COMMAND test_app ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles)
add_executable(test_milestones tests/cpp/test_milestones.cpp)
target_link_libraries(test_milestones PRIVATE old_town_walk_tiles strata::static)  # streetkit's headers include Strata's
add_test(NAME milestones COMMAND test_milestones)
# The controller reader against an SDL virtual gamepad (no hardware, no window).
add_executable(test_pad_sdl tests/cpp/test_pad_sdl.cpp)
target_link_libraries(test_pad_sdl PRIVATE streetkit::streetkit SDL3::SDL3-static)
add_test(NAME pad_sdl COMMAND test_pad_sdl)
set_tests_properties(pad_sdl PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=dummy;SDL_AUDIODRIVER=dummy")
# Headless render (needs build/tiles from `uv run old-town-walk build`), passing through enough tiles to unload some.
add_test(NAME render_fly
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 360 --fly --altitude 120 --yaw 90 --pitch -35 --walk-ahead 3
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/fly.png)
# A timed walk with the upload budget on: tiles arrive in steps over frames, and the bench still streams every tile it needs.
add_test(NAME bench_upload_budget
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 320 --height 180 --cascades 0 --radius 300 --run --bench 30 --bench-walk
          --upload-budget 2 --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles)
set_tests_properties(bench_upload_budget PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe"
  PASS_REGULAR_EXPRESSION "longest step [0-9.]+ ms")
add_test(NAME render_walk
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 360 --yaw 90 --radius 300 --pass-east -900
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/walk.png)
# Where the last walk ended (tests/cpp/left-off.txt) is where this one begins.
add_test(NAME render_continue
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 360 --settings ${CMAKE_CURRENT_SOURCE_DIR}/tests/cpp/left-off.txt
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/continue.png)
# The corner map over the view, and the large map.
add_test(NAME render_map
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 360 --map --yaw 90
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/map.png)
add_test(NAME render_big_map
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 360 --big-map --yaw 90
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/big-map.png)
# The test bus (tests/make_bus_fixture.py) drawn at noon on a fixed day, from the usual start: the timetable is read, two
# buses are on the road and the render draws them.
add_test(NAME render_buses
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 360 --yaw 90 --radius 300 --time 0.5 --buses --date 20261221
          --transit ${CMAKE_CURRENT_SOURCE_DIR}/tests/script/buses.transit
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/buses.png)
set_tests_properties(render_buses PROPERTIES PASS_REGULAR_EXPRESSION "Bus timetable: 18 trips on 20261221")
add_test(NAME render_places
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 480 --places --yaw 90
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/places.png)
add_test(NAME render_guided
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 360 --guided --hud --map --yaw 20
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/guided.png)
# The street search with a name typed, and the bookmarks panel with two saved spots.
add_test(NAME render_streets
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 480 --streets moun --yaw 90
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/streets.png)
add_test(NAME render_bookmarks
  COMMAND $<TARGET_FILE:old-town-walk> --headless --width 640 --height 480 --bookmarks --settings ${CMAKE_CURRENT_SOURCE_DIR}/tests/cpp/bookmarks.txt
          --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/bookmarks.png)
set_tests_properties(render_buses render_walk render_fly render_continue render_map render_big_map render_places render_guided render_streets render_bookmarks PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")

# A program that cannot start says why and what to try. On Windows the same words go into a message box, which a test cannot
# answer, so the window cases run where there is no such box.
add_test(NAME cli_no_map_in_tiles_folder COMMAND $<TARGET_FILE:old-town-walk> --headless --tiles ${CMAKE_CURRENT_BINARY_DIR}/no-such-tiles)
set_tests_properties(cli_no_map_in_tiles_folder PROPERTIES PASS_REGULAR_EXPRESSION "unzip the whole download again")
if(NOT WIN32)
  add_test(NAME cli_no_graphics COMMAND $<TARGET_FILE:old-town-walk> --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles)
  set_tests_properties(cli_no_graphics PROPERTIES ENVIRONMENT "SDL_VIDEODRIVER=no-such-driver"
    PASS_REGULAR_EXPRESSION "The graphics could not be started.*needs a graphics card with OpenGL 4.5")
endif()

# Scripted input (docs/scripted-input.md): each tests/script/NAME.script plays keys and clicks into the real event loop and
# checks the state. NAME.settings, if there, is the settings file it starts from; otherwise there are none to read.
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/no-settings.txt "")
file(GLOB _scripts CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tests/script/*.script)
foreach(_script ${_scripts})
  get_filename_component(_name ${_script} NAME_WE)
  set(_settings ${CMAKE_CURRENT_SOURCE_DIR}/tests/script/${_name}.settings)
  if(NOT EXISTS ${_settings})
    set(_settings ${CMAKE_CURRENT_BINARY_DIR}/no-settings.txt)
  endif()
  # NAME.transit, if there, is the bus timetable it plays against, on a fixed day.
  set(_transit)
  if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/script/${_name}.transit)
    set(_transit --transit ${CMAKE_CURRENT_SOURCE_DIR}/tests/script/${_name}.transit --date 20261221)
  endif()
  add_test(NAME script_${_name}
    COMMAND $<TARGET_FILE:old-town-walk> --script ${_script} --settings ${_settings} --width 640 --height 360
            --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles ${_transit})
  set_tests_properties(script_${_name} PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
endforeach()

# Visual regression (docs/visual-tests.md): a few fixed views rendered headless at a small size and compared with
# tests/golden/NAME.png, within a per-pixel and a differing-fraction tolerance (tests/golden.py). On a failure the actual
# frame, the golden and a diff land in build/golden-failures. `cmake --build build/app --target update_goldens` refreshes them.
# Needs Python with Pillow: OTW_GOLDEN_PYTHON (CI passes the uv environment's), else the python3 on PATH if it has it.
set(OTW_GOLDEN_PYTHON "" CACHE FILEPATH "Python with Pillow, for the golden screenshot tests")
if(NOT OTW_GOLDEN_PYTHON)
  find_package(Python3 QUIET COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    execute_process(COMMAND ${Python3_EXECUTABLE} -c "import PIL" RESULT_VARIABLE _no_pil OUTPUT_QUIET ERROR_QUIET)
    if(NOT _no_pil)
      set(OTW_GOLDEN_PYTHON ${Python3_EXECUTABLE})
    endif()
  endif()
endif()
if(OTW_GOLDEN_PYTHON)
  set(_golden_size --width 640 --height 360)
  # NAME|arguments of the render
  set(_golden_views
    "street_noon|--yaw 90 --radius 300"
    "street_dusk_lamps|--yaw 90 --radius 300 --time 0.80"
    "street_winter_snow|--yaw 90 --radius 300 --weather snow --season winter"
    "street_autumn_rain|--yaw 90 --radius 300 --weather rain --season autumn"
    "from_the_air|--fly --altitude 120 --yaw 90 --pitch -35"
    "large_map|--big-map --yaw 90"
    "places_panel|--places --yaw 90"
    "guided_walk_panel|--guided --hud --map --yaw 20"
    "small_window_help|--help-panel --hud --map --yaw 90"
    "help_page_two|--width 1024 --height 640 --help-more --hud --map --yaw 90"
    "full_hd_hud|--width 1920 --height 1080 --guided --hud --map --yaw 20")
  set(_golden_names)
  foreach(_view ${_golden_views})
    string(REPLACE "|" ";" _parts "${_view}")
    list(GET _parts 0 _name)
    list(GET _parts 1 _args)
    separate_arguments(_args)
    add_test(NAME golden_${_name}
      COMMAND ${OTW_GOLDEN_PYTHON} ${CMAKE_CURRENT_SOURCE_DIR}/tests/golden.py run ${_name} --out ${CMAKE_CURRENT_BINARY_DIR}/golden-failures --
              $<TARGET_FILE:old-town-walk> --headless ${_golden_size} ${_args}
              --tiles ${CMAKE_CURRENT_SOURCE_DIR}/build/tiles --screenshot ${CMAKE_CURRENT_BINARY_DIR}/golden-failures/${_name}.png)
    set_tests_properties(golden_${_name} PROPERTIES ENVIRONMENT "LIBGL_ALWAYS_SOFTWARE=1;GALLIUM_DRIVER=llvmpipe")
    list(APPEND _golden_names golden_${_name})
  endforeach()
  add_custom_target(update_goldens
    COMMAND ${CMAKE_COMMAND} -E env OTW_UPDATE_GOLDENS=1 ${CMAKE_CTEST_COMMAND} -R ^golden_ --output-on-failure
    WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
    DEPENDS old-town-walk
    COMMENT "Rewriting tests/golden/*.png from fresh renders")
else()
  message(STATUS "No Python with Pillow: the golden screenshot tests are not registered")
endif()
