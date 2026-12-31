add_library(world STATIC world.cpp recording.cpp session.cpp environment.cpp ocean.cpp tempest.cpp sound.cpp acoustics.cpp locator.cpp investigation.cpp prism.cpp iron.cpp)
target_compile_definitions(world PRIVATE ALBATROSS_ASSETS="${PROJECT_SOURCE_DIR}/assets")
target_link_libraries(world PUBLIC albatross_dynamics)
target_compile_options(world PRIVATE -Wall -Wextra -Wpedantic -Werror -ffp-contract=off)
add_executable(albatross main.cpp)
set_target_properties(albatross PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_libraries(albatross PRIVATE world)
target_compile_options(albatross PRIVATE -Wall -Wextra -Wpedantic -Werror)
if(ALBATROSS_DISPLAY)
  # The lab ships SDL with SDL_AUDIO=OFF. Its public headers are usable
  # with the system SDL3 runtime, including on runtime-only Fedora installs.
  find_library(ALBATROSS_SDL_RUNTIME NAMES SDL3 libSDL3.so.0 REQUIRED)
  find_path(ALBATROSS_SDL_INCLUDE SDL3/SDL.h
    HINTS "${ALBATROSS_LAB}/.deps/install/sdl3/include" REQUIRED)
  add_library(albatross_sdl SHARED IMPORTED)
  set_target_properties(albatross_sdl PROPERTIES
    IMPORTED_LOCATION "${ALBATROSS_SDL_RUNTIME}"
    INTERFACE_INCLUDE_DIRECTORIES "${ALBATROSS_SDL_INCLUDE}")
  set(imgui "${ALBATROSS_LAB}/.deps/src/imgui-6ded5230d043aa32c755e65c910c2af5002fb9f9")
  find_package(OpenGL REQUIRED)
  set(stb "${PROJECT_SOURCE_DIR}/.deps/stb")
  file(MAKE_DIRECTORY "${stb}")
  file(DOWNLOAD
    "https://raw.githubusercontent.com/nothings/stb/f58f558c120e9b32c217290b80bad1a0729fbb2c/stb_image.h"
    "${stb}/stb_image.h"
    EXPECTED_HASH SHA256=594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3)
  add_library(instruments_imgui STATIC
    ${imgui}/imgui.cpp ${imgui}/imgui_draw.cpp ${imgui}/imgui_tables.cpp ${imgui}/imgui_widgets.cpp
    ${imgui}/backends/imgui_impl_sdl3.cpp ${imgui}/backends/imgui_impl_opengl3.cpp)
  target_include_directories(instruments_imgui SYSTEM PUBLIC ${imgui} ${imgui}/backends)
  target_link_libraries(instruments_imgui PUBLIC albatross_sdl)
  add_library(instruments STATIC display.cpp blackbox.cpp prism_panel.cpp listener.cpp location_panel.cpp iron_panel.cpp instruments.cpp widgets.cpp scene/scene.cpp scene/cub.cpp scene/flow.cpp)
  target_include_directories(instruments SYSTEM PRIVATE "${stb}")
  target_compile_definitions(instruments PRIVATE ALBATROSS_ASSETS="${PROJECT_SOURCE_DIR}/assets"
    ALBATROSS_SHADER="${CMAKE_CURRENT_SOURCE_DIR}/scene/scene.glsl")
  target_compile_options(instruments PRIVATE -Wall -Wextra -Wpedantic -Werror)
  target_link_libraries(instruments PUBLIC instruments_imgui world OpenGL::GL)
  target_sources(instruments PRIVATE tern_observer.cpp)
  # Observer-only excerpts. Never link the rig evidence into the world model.
  foreach(variant clean lost)
    set(log "${PROJECT_SOURCE_DIR}/docs/evidence/rig/${variant}.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${log}")
    file(READ "${log}" evidence)
    string(JSON sample GET "${evidence}" spi 207)
    string(REGEX MATCHALL "[0-9]+,rx_response,[0-9]+" received "${sample}")
    list(GET received 1 high)
    list(GET received 2 low)
    string(REGEX REPLACE ".*," "" msb "${high}")
    string(REGEX REPLACE ".*," "" lsb "${low}")
    string(REGEX REPLACE ",.*" "" time_ps "${low}")
    set_property(SOURCE tern_observer.cpp APPEND PROPERTY COMPILE_DEFINITIONS
      "TERN_${variant}_WORD=(${msb}*256+${lsb})" "TERN_${variant}_PS=${time_ps}LL")
  endforeach()
  target_link_libraries(albatross PRIVATE instruments)
  target_compile_definitions(albatross PRIVATE ALBATROSS_DISPLAY)
endif()
if(BUILD_TESTING)
  FetchContent_GetProperties(jsbsim SOURCE_DIR fdmRoot)
  add_test(NAME prism.viewer COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/prism_viewer.py" "$<TARGET_FILE:albatross>")
  add_test(NAME tern.audit COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/tern_audit.py" "$<TARGET_FILE:albatross>" "${fdmRoot}")
  add_test(NAME world.tern-deck COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/tern_deck.py" "${CMAKE_BINARY_DIR}")
  add_executable(first-breath-checks ../tests/first_breath.cpp)
  target_include_directories(first-breath-checks PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(first-breath-checks PRIVATE world)
  target_compile_options(first-breath-checks PRIVATE -Wall -Wextra -Wpedantic -Werror)
  add_test(NAME level1.scoring COMMAND first-breath-checks)
  add_test(NAME level1.control COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/level1.py" "$<TARGET_FILE:albatross>")
  add_executable(world-checks checks.cpp)
  target_compile_options(world-checks PRIVATE -Wall -Wextra -Wpedantic -Werror)
  target_link_libraries(world-checks PRIVATE world)
  add_test(NAME world.components COMMAND world-checks)
  add_test(NAME world.tapes COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/recordings.py" "$<TARGET_FILE:albatross>"
    "$<$<BOOL:${ALBATROSS_DISPLAY}>:--display>")
  set_tests_properties(world.tapes PROPERTIES
    ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy")
  if(ALBATROSS_DISPLAY AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(deck-checks deck_checks.cpp)
    target_compile_options(deck-checks PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(deck-checks PRIVATE instruments)
    target_link_options(deck-checks PRIVATE "LINKER:--wrap=SDL_GL_SwapWindow" "LINKER:--wrap=SDL_CreateWindow"
      "LINKER:--wrap=SDL_PutAudioStreamData")
    add_test(NAME world.tern-controls COMMAND deck-checks --tern)
    add_test(NAME world.flight-deck COMMAND deck-checks)
    add_test(NAME world.tempest-deck COMMAND deck-checks --tempest)
    add_test(NAME world.ocean-deck COMMAND deck-checks --ocean)
    add_test(NAME world.prism COMMAND deck-checks --prism)
    add_test(NAME world.listen COMMAND deck-checks --listen)
    add_test(NAME world.locate COMMAND deck-checks --locate)
    add_test(NAME world.iron COMMAND deck-checks --iron)
    add_test(NAME world.black-box COMMAND deck-checks --inspect)
    add_test(NAME world.black-box-electric COMMAND deck-checks --tempest --inspect)
    set(ALBATROSS_DECK_TEST_TIMEOUT 35 CACHE STRING "Wall seconds per offscreen deck test")
    set_tests_properties(world.tern-controls world.flight-deck world.tempest-deck world.ocean-deck world.prism world.listen world.locate world.iron world.black-box world.black-box-electric PROPERTIES TIMEOUT ${ALBATROSS_DECK_TEST_TIMEOUT}
      ENVIRONMENT "SDL_VIDEODRIVER=offscreen;SDL_AUDIODRIVER=dummy")
  endif()
endif()
