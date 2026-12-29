# Single pin for both FetchContent and the portable, offline setup.
set(jsbsim_url "https://codeload.github.com/JSBSim-Team/jsbsim/tar.gz/66f7fafc07fe13e7ede9db20873030fed2881713")
set(jsbsim_sha256 "6c1946eafa52b13411f3430e1f293394642b1852f79cdd79f57fd73bc44ec600")
set(jsbsim_archive "${CMAKE_CURRENT_LIST_DIR}/../.deps/jsbsim/source.tar.gz")

if(CMAKE_SCRIPT_MODE_FILE)
  cmake_minimum_required(VERSION 3.28)
  if(NOT EXISTS "${jsbsim_archive}")
    if(NOT ALBATROSS_FETCH)
      message(FATAL_ERROR "No JSBSim archive. Run ./tools/cloud-setup.sh with network access first.")
    endif()
    message(STATUS "Fetching pinned JSBSim 1.3.3")
    file(DOWNLOAD "${jsbsim_url}" "${jsbsim_archive}.part"
         TLS_VERIFY ON TIMEOUT 300 INACTIVITY_TIMEOUT 60
         EXPECTED_HASH "SHA256=${jsbsim_sha256}")
    file(RENAME "${jsbsim_archive}.part" "${jsbsim_archive}")
  endif()
  file(SHA256 "${jsbsim_archive}" actual)
  if(NOT actual STREQUAL jsbsim_sha256)
    message(FATAL_ERROR "JSBSim archive hash mismatch. Quarantine ${jsbsim_archive} and run setup again.")
  endif()
  message(STATUS "Verified JSBSim ${actual}")
endif()
