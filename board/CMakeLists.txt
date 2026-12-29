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
add_custom_command(OUTPUT "${elf}"
  COMMAND "${lab_ARM_GCC}" -mcpu=cortex-a9 -marm -mfloat-abi=soft -O2
          -ffreestanding -fno-builtin -nostdlib -Wall -Wextra -Werror
          "${template}/start.S" "${template}/example_blink.c"
          -T "${template}/link.ld" -Wl,--build-id=none -lgcc -o "${elf}"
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
