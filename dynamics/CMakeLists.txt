include(FetchContent)

# Upstream JSBSim v1.3.3, including the unmodified model and its engine files.
# An optional cached tarball must match the same SHA-256 as a fresh download.
include("${CMAKE_CURRENT_SOURCE_DIR}/jsbsim.cmake")
if(EXISTS "${jsbsim_archive}")
  set(jsbsim_url "${jsbsim_archive}")
endif()
set(BUILD_DOCS OFF)
set(BUILD_PYTHON_MODULE OFF)
set(BUILD_JULIA_PACKAGE OFF)
set(BUILD_MATLAB_SFUNCTION OFF)
set(CMAKE_DISABLE_FIND_PACKAGE_CxxTest ON)
FetchContent_Declare(jsbsim
  URL "${jsbsim_url}"
  URL_HASH SHA256=${jsbsim_sha256}
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  SYSTEM EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(jsbsim)

# Generate a separate electric surrogate. Keep the upstream airframe,
# propeller tables and mass distribution, including fixed ballast.
set(cub "${jsbsim_SOURCE_DIR}/aircraft/J3Cub")
set(electric "${CMAKE_CURRENT_BINARY_DIR}/aircraft/ElectricCub")
file(COPY "${cub}/Engines" "${cub}/Systems" DESTINATION "${electric}")
file(READ "${cub}/J3Cub.xml" airframe)
# The two wind-relative roll terms (side force and roll damping) see
# aircraft roll minus the equivalent angular rate of the sampled air.
# The body-rate term in yaw and all downstream integrators stay untouched.
set(rate "<property>velocities/p-aero-rad_sec</property>")
string(REGEX MATCHALL "${rate}" matches "${airframe}")
list(LENGTH matches n_rates)
if(NOT n_rates EQUAL 2)
  message(FATAL_ERROR "Unexpected Cub roll model")
endif()
string(REPLACE "${rate}"
  "<difference>${rate}<property>atmosphere/span-roll-rad_sec</property></difference>"
  airframe "${airframe}")
set(piston "${CMAKE_CURRENT_BINARY_DIR}/aircraft/J3Cub")
file(COPY "${cub}/Engines" "${cub}/Systems" DESTINATION "${piston}")
file(WRITE "${piston}/J3Cub.xml" "${airframe}")
string(REPLACE "Continental A-65-8" "Albatross48" airframe "${airframe}")
file(WRITE "${electric}/ElectricCub.xml" "${airframe}")
file(WRITE "${electric}/Engines/Albatross48.xml"
  "<electric_engine name=\"Albatross48\"><power unit=\"WATTS\">48000</power></electric_engine>\n")

add_library(albatross_dynamics STATIC dynamics.cpp)
target_compile_features(albatross_dynamics PUBLIC cxx_std_20)
target_compile_options(albatross_dynamics PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_include_directories(albatross_dynamics PUBLIC include)
target_compile_definitions(albatross_dynamics PRIVATE ALBATROSS_FDM_ROOT="${jsbsim_SOURCE_DIR}")
target_compile_definitions(albatross_dynamics PRIVATE ALBATROSS_AIRCRAFT_ROOT="${CMAKE_CURRENT_BINARY_DIR}/aircraft")
target_link_libraries(albatross_dynamics PRIVATE libJSBSim)

# Shared Tern design for the airborne bench and native deck.
set(tern "${CMAKE_CURRENT_BINARY_DIR}/aircraft/Tern")
# Use the same relative air rate in Tern's side force and roll damping.
# Keep the generated design file reproducible and apply the coupling at build time.
set(tern_source "${CMAKE_CURRENT_SOURCE_DIR}/tern/Tern.xml")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${tern_source}")
file(READ "${tern_source}" tern_model)
string(REGEX MATCHALL "${rate}" tern_rates "${tern_model}")
list(LENGTH tern_rates n_tern_rates)
if(NOT n_tern_rates EQUAL 2)
  message(FATAL_ERROR "Unexpected Tern roll model")
endif()
string(REPLACE "${rate}"
  "<difference>${rate}<property>atmosphere/span-roll-rad_sec</property></difference>"
  tern_model "${tern_model}")
file(WRITE "${tern}/Tern.xml" "${tern_model}")
file(MAKE_DIRECTORY "${tern}/Engines")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/tern/design.json" design)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/tern/design.json")
string(JSON motor GET "${design}" motor_w)
file(WRITE "${tern}/Engines/Tern900.xml"
  "<electric_engine name=\"Tern900\"><power unit=\"WATTS\">${motor}</power></electric_engine>\n")
target_compile_definitions(albatross_dynamics PUBLIC "TERN_motor_w=${motor}")
add_executable(tern-bench tern/bench.cpp)
target_link_libraries(tern-bench PRIVATE albatross_dynamics)
target_compile_options(tern-bench PRIVATE -Wall -Wextra -Wpedantic -Werror)
foreach(key nominal_v capacity_ah efficiency hotel_w)
  string(JSON value GET "${design}" pack "${key}")
  target_compile_definitions(albatross_dynamics PUBLIC "TERN_${key}=${value}")
endforeach()
if(BUILD_TESTING)
  string(JSON propeller GET "${design}" propeller)
  add_executable(tern-output-checks ../tests/outputs.cpp)
  target_link_libraries(tern-output-checks PRIVATE albatross_dynamics)
  target_compile_options(tern-output-checks PRIVATE -Wall -Wextra -Wpedantic -Werror)
  add_test(NAME tern.outputs COMMAND tern-output-checks)
  add_executable(tern-trip-resolution ../tests/trip_resolution.cpp)
  target_link_libraries(tern-trip-resolution PRIVATE albatross_dynamics)
  target_compile_options(tern-trip-resolution PRIVATE -Wall -Wextra -Wpedantic -Werror)
  add_test(NAME tern.trip-resolution COMMAND tern-trip-resolution)
  add_executable(tern-restart-resolution ../tests/restart_resolution.cpp)
  target_link_libraries(tern-restart-resolution PRIVATE albatross_dynamics)
  target_compile_options(tern-restart-resolution PRIVATE -Wall -Wextra -Wpedantic -Werror)
  add_test(NAME tern.restart-resolution COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/restart_resolution.py" "$<TARGET_FILE:tern-restart-resolution>" "$<TARGET_FILE:tern-bench>")
  add_test(NAME tern.output-flight COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/output_flight.py" "$<TARGET_FILE:tern-bench>")
  add_test(NAME rig.replay COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/rig_replay.py" "${CMAKE_BINARY_DIR}")
  add_test(NAME gnss.replay COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/gnss_replay.py" "${CMAKE_BINARY_DIR}")
  add_test(NAME shaft.replay COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/shaft_replay.py" "${CMAKE_BINARY_DIR}")
  add_test(NAME shared.replay COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/shared.py" "${CMAKE_BINARY_DIR}")
  add_test(NAME pressure.replay COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/pressure_replay.py" "${CMAKE_BINARY_DIR}")
  add_test(NAME dynamics.harness COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/harness.py" "$<TARGET_FILE:tern-bench>")
  add_test(NAME imu.stream COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/imu_stream.py" "${CMAKE_BINARY_DIR}")
  add_test(NAME imu.replay COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/imu_replay.py" "$<TARGET_FILE:tern-bench>")
  add_test(NAME dynamics.avionics COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/avionics.py" "$<TARGET_FILE:tern-bench>")
  add_test(NAME dynamics.tern COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/tern.py" "$<TARGET_FILE:tern-bench>"
    "${jsbsim_SOURCE_DIR}/engine/${propeller}.xml")
endif()
