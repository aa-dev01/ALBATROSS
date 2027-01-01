# The lab's Platform is a private C++ ABI. Feature macros alter its layout.
# Match the pinned full build, including the optional members left idle here.
set(lab "${ALBATROSS_LAB}")
set(out "${ALBATROSS_LAB_BUILD}")
set(rp "${lab}/.deps/phase2a/src/libsystemctlm-soc")
set(sc "${lab}/.deps/install/systemc")
if(NOT EXISTS "${out}/libvzlab_arm_platform.a")
  message(FATAL_ERROR "Missing full lab build. Run tools/build-lab.sh first.")
endif()
load_cache("${out}" READ_WITH_PREFIX lab_ CMAKE_HOME_DIRECTORY ARM_GCC
           VZLAB_ARM VZLAB_DMA VZLAB_SPI VZLAB_I2C VZLAB_GEM VZLAB_UBSAN)
if(NOT lab_CMAKE_HOME_DIRECTORY STREQUAL lab OR NOT lab_VZLAB_ARM OR
   NOT lab_VZLAB_DMA OR NOT lab_VZLAB_SPI OR NOT lab_VZLAB_I2C OR
   NOT lab_VZLAB_GEM OR lab_VZLAB_UBSAN)
  message(FATAL_ERROR "Incompatible lab tree or layout. Run tools/build-lab.sh for this checkout.")
endif()

set(template "${lab}/firmware/template")
set(elf "${CMAKE_CURRENT_BINARY_DIR}/blink.elf")
# Match the CPU observer's 4 KiB ELF layout across ARM binutils 2.44 and 2.45.
add_custom_command(OUTPUT "${elf}"
  COMMAND "${lab_ARM_GCC}" -mcpu=cortex-a9 -marm -mfloat-abi=soft -O2
          -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Werror
          "${template}/start.S" "${template}/example_blink.c"
          -T "${template}/link.ld" -Wl,--build-id=none,-z,max-page-size=4096 -lgcc -o "${elf}"
  DEPENDS "${template}/start.S" "${template}/example_blink.c"
          "${template}/vzlab_bare.h" "${template}/link.ld" VERBATIM)
add_library(lab-clock-deps INTERFACE)
target_compile_options(lab-clock-deps INTERFACE -Wall -Wextra -Wpedantic -Werror)
target_compile_definitions(lab-clock-deps INTERFACE
  SC_ALLOW_DEPRECATED_IEEE_API SC_INCLUDE_DYNAMIC_PROCESSES=
  VZLAB_DMA_ENABLED=1 VZLAB_SPI_ENABLED=1 VZLAB_I2C_ENABLED=1 VZLAB_GEM_ENABLED=1)
target_include_directories(lab-clock-deps SYSTEM INTERFACE
  "${lab}/src" "${lab}/include" "${rp}" "${rp}/libremote-port" "${sc}/include"
  "${out}/dma_generated/native" "${out}/spi_generated/native" "${out}/i2c_generated/native")
foreach(lib arm_platform remote_port sim trace model_adapter plugin_host common gem)
  target_link_libraries(lab-clock-deps INTERFACE "${out}/libvzlab_${lib}.a")
endforeach()
target_link_libraries(lab-clock-deps INTERFACE dl pthread "${sc}/lib/libsystemc.so")
add_executable(albatross-board probe.cpp "${elf}")
target_link_libraries(albatross-board PRIVATE lab-clock-deps)
add_executable(clock-entry clock/entry.cpp)
target_link_libraries(clock-entry PRIVATE lab-clock-deps)
if(BUILD_TESTING)
  add_test(NAME board.clock-startup COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/clock_startup.py" "$<TARGET_FILE:clock-entry>" "${out}/vzlab_arm_native.so")
  set_tests_properties(board.clock-startup PROPERTIES TIMEOUT 15)
endif()
add_library(clock-direct MODULE clock/direct.cpp)
target_include_directories(clock-direct PRIVATE "${lab}/src")
target_compile_options(clock-direct PRIVATE -Wall -Wextra -Wpedantic -Werror)
target_link_libraries(clock-direct PRIVATE ${CMAKE_DL_LIBS})

# Level 0 instrument only. The lab already supplies the model ABI and its
# Verilator shim. Do not mix this netlist with the lab's stock model.
find_package(verilator REQUIRED CONFIG PATHS "${lab}/.deps/install/verilator/share/verilator" NO_DEFAULT_PATH)
set(echo_src "${CMAKE_CURRENT_SOURCE_DIR}/level0")
set(echo_dir "${CMAKE_CURRENT_BINARY_DIR}/level0")
file(MAKE_DIRECTORY "${echo_dir}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${echo_src}/echo.vhd")
execute_process(COMMAND "${lab}/.deps/install/ghdl/bin/ghdl" --synth --std=08 --out=verilog
    "${echo_src}/echo.vhd" -e lab_axil OUTPUT_FILE "${echo_dir}/echo.generated.v" COMMAND_ERROR_IS_FATAL ANY)
file(COPY_FILE "${echo_dir}/echo.generated.v" "${echo_dir}/echo.v" ONLY_IF_DIFFERENT)
add_library(level0-rtl MODULE "${lab}/src/arm/model.cpp")
target_include_directories(level0-rtl PRIVATE "${lab}/src")
target_link_options(level0-rtl PRIVATE "LINKER:--version-script=${lab}/src/arm/exports.map")
verilate(level0-rtl SOURCES "${echo_dir}/echo.v" PREFIX Vlab_axil TOP_MODULE lab_axil
    VERILATOR_ARGS --assert --threads 1 -Wall -Wno-DECLFILENAME -Wno-UNUSEDSIGNAL)
add_custom_command(OUTPUT "${echo_dir}/echo.elf"
  COMMAND "${lab_ARM_GCC}" -mcpu=cortex-a9 -marm -mfloat-abi=soft -O2
          -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Werror
          -I "${template}" "${template}/start.S" "${echo_src}/echo.c"
          -T "${template}/link.ld" -Wl,--build-id=none -lgcc -o "${echo_dir}/echo.elf"
  DEPENDS "${echo_src}/echo.c" "${template}/start.S" "${template}/vzlab_bare.h" "${template}/link.ld" VERBATIM)
target_sources(albatross-board PRIVATE "${echo_dir}/echo.elf")
add_dependencies(albatross-board level0-rtl)

# Optional host timing probes. Keep all instrumented objects out of the reference build.
if(BUILD_TESTING)
  set(profile_platform "${CMAKE_CURRENT_BINARY_DIR}/profile_platform.cpp")
  add_custom_command(OUTPUT "${profile_platform}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/clock/profile_platform.py"
            "${lab}/src/arm/platform.cpp" "${profile_platform}"
    DEPENDS clock/profile_platform.py "${lab}/src/arm/platform.cpp" VERBATIM)
  # The upstream target builds without -Werror. GCC 14 diagnoses the
  # SystemC sc_fifo<T>::read() temporary when it inlines the AXI bridge.
  # Keep the warning visible and retain -O3 on this generated TU only.
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION MATCHES "^14[.]")
    set_source_files_properties("${profile_platform}" PROPERTIES COMPILE_OPTIONS "-Wno-error=maybe-uninitialized")
  endif()
  add_executable(clock-entry-profile EXCLUDE_FROM_ALL clock/entry.cpp "${profile_platform}")
  target_include_directories(clock-entry-profile PRIVATE clock)
  target_link_libraries(clock-entry-profile PRIVATE lab-clock-deps)
  foreach(variant profile buffer)
    add_library(clock-direct-${variant} MODULE EXCLUDE_FROM_ALL clock/direct.cpp)
    target_include_directories(clock-direct-${variant} PRIVATE "${lab}/src")
    target_compile_options(clock-direct-${variant} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    target_link_libraries(clock-direct-${variant} PRIVATE ${CMAKE_DL_LIBS})
  endforeach()
  target_compile_definitions(clock-direct-buffer PRIVATE ALB_BUFFER_TRACE)
  foreach(target clock-entry-profile clock-direct-profile)
    target_compile_definitions(${target} PRIVATE ALB_COSTS)
  endforeach()
endif()

# World-side instrument and host-only bench against the stock SPI controller.
add_library(tern-imu MODULE imu/plugin.cpp)
target_include_directories(tern-imu SYSTEM PRIVATE "${lab}/include")
target_compile_options(tern-imu PRIVATE -Wall -Wextra -Wpedantic -Werror -fvisibility=hidden)
if(BUILD_TESTING AND ALBATROSS_WORLD)
  add_executable(imu-bench imu/bench.cpp)
  target_link_libraries(imu-bench PRIVATE lab-clock-deps)
  add_dependencies(imu-bench tern-imu)
  add_test(NAME board.imu COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tools/imu.py" --build "${CMAKE_BINARY_DIR}" --lab-build "${out}")
  add_test(NAME board.imu-stream COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/imu_stream.py" "${CMAKE_BINARY_DIR}" "${out}")
  set_tests_properties(board.imu-stream PROPERTIES TIMEOUT 90)
  set_tests_properties(board.imu PROPERTIES TIMEOUT 90)
endif()

if(BUILD_TESTING)
  add_executable(i2c-timing i2c_timing.cpp)
  target_link_libraries(i2c-timing PRIVATE lab-clock-deps)
  foreach(mode fast slow extended)
    add_test(NAME board.i2c-${mode} COMMAND i2c-timing
      "${out}/vzlab_i2c_native.so" "${out}/vzlab_i2c_device_native.so" "${mode}")
    set_tests_properties(board.i2c-${mode} PROPERTIES TIMEOUT 15)
  endforeach()
endif()

# Two independent world-side pressure devices on the stock I2C nets.
add_library(tern-pressure MODULE pressure/plugin.cpp)
target_include_directories(tern-pressure SYSTEM PRIVATE "${lab}/include")
target_compile_options(tern-pressure PRIVATE -Wall -Wextra -Wpedantic -Werror -fvisibility=hidden)
if(BUILD_TESTING AND ALBATROSS_WORLD)
  add_executable(pressure-bench pressure/bench.cpp)
  target_link_libraries(pressure-bench PRIVATE lab-clock-deps)
  add_dependencies(pressure-bench tern-pressure)
  add_test(NAME board.pressure COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/pressure_replay.py" "${CMAKE_BINARY_DIR}" "${out}")
  add_test(NAME board.shared COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/shared.py" "${CMAKE_BINARY_DIR}" "${out}")
  set_tests_properties(board.shared PROPERTIES TIMEOUT 180)
  set_tests_properties(board.pressure PROPERTIES TIMEOUT 240)
endif()

if(BUILD_TESTING AND ALBATROSS_WORLD)
  add_executable(signal-bench signal_bench.cpp)
  target_link_libraries(signal-bench PRIVATE lab-clock-deps)
  add_test(NAME board.gnss COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/gnss_replay.py" "${CMAKE_BINARY_DIR}" --systemc)
  add_test(NAME board.shaft COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/shaft_replay.py" "${CMAKE_BINARY_DIR}" --systemc)
endif()

if(BUILD_TESTING AND ALBATROSS_WORLD)
  add_executable(tern-rig rig.cpp)
  target_link_libraries(tern-rig PRIVATE lab-clock-deps)
  add_dependencies(tern-rig tern-imu tern-pressure)
  add_test(NAME board.rig COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/rig_replay.py" "${CMAKE_BINARY_DIR}" "${out}")
  set_tests_properties(board.rig PROPERTIES TIMEOUT 480)
  add_test(NAME board.rig-boundary COMMAND Python3::Interpreter
    "${PROJECT_SOURCE_DIR}/tests/rig_boundary.py" "${CMAKE_BINARY_DIR}" "${out}")
  set_tests_properties(board.rig-boundary PROPERTIES TIMEOUT 180)
endif()

# Optional host experiment. Reuse the pinned diagnostic's generated C++,
# without changing its RTL, the lab build, or the default simulation route.
if(BUILD_TESTING AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  set(axil_dir "${out}/CMakeFiles/vzlab_arm_native.dir/Vlab_axil.dir")
  if(EXISTS "${axil_dir}/Vlab_axil.cmake")
    function(add_axil_experiment)
      include("${axil_dir}/Vlab_axil.cmake")
      set(vinc "${lab}/.deps/install/verilator/share/verilator/include")
      add_library(clock-rtl-lto MODULE EXCLUDE_FROM_ALL
        "${lab}/src/arm/model.cpp" ${Vlab_axil_CLASSES_FAST} ${Vlab_axil_CLASSES_SLOW}
        ${Vlab_axil_SUPPORT_FAST} ${Vlab_axil_SUPPORT_SLOW} ${Vlab_axil_GLOBAL})
      target_include_directories(clock-rtl-lto PRIVATE "${lab}/src" "${axil_dir}" "${vinc}" "${vinc}/vltstd")
      target_compile_definitions(clock-rtl-lto PRIVATE VM_COVERAGE=0 VM_SC=0 VM_TRACE=0
        VM_TRACE_FST=0 VM_TRACE_SAIF=0 VM_TRACE_VCD=0)
      set_target_properties(clock-rtl-lto PROPERTIES INTERPROCEDURAL_OPTIMIZATION TRUE
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
      target_link_options(clock-rtl-lto PRIVATE "-Wl,--version-script=${lab}/src/arm/exports.map")
      target_link_libraries(clock-rtl-lto PRIVATE pthread atomic)
    endfunction()
    add_axil_experiment()
  endif()
endif()
