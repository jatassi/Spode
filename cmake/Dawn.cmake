# Dawn, Google's implementation of WebGPU. Building it from source takes far
# longer than the rest of Spode, so Spode links the static library that the Dawn
# project builds and publishes for each of its releases.
#
# A Dawn installed on this machine is used if CMake can find it (set Dawn_DIR
# to the folder holding DawnConfig.cmake). Otherwise the published build is
# downloaded, which exists here for Linux on x86-64 only.
# Dawn's package names the Threads target without finding it.
find_package(Threads REQUIRED)
find_package(Dawn CONFIG QUIET)
if(NOT Dawn_FOUND)
  if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$"))
    message(FATAL_ERROR "No Dawn download is set up for this platform. Install Dawn and set Dawn_DIR.")
  endif()
  include(FetchContent)
  set(dawn_release v20261023.194543)
  set(dawn_commit 1716e88cc9e58398fab5d4473f7f2e858667b677)
  FetchContent_Declare(dawn_prebuilt
    URL https://github.com/google/dawn/releases/download/${dawn_release}/Dawn-${dawn_commit}-ubuntu-latest-Release.tar.gz
    URL_HASH SHA256=bef250fdfbd078ffc22ffc9a756b66b190e2b04121c0f6df216e7905395bc45b)
  FetchContent_MakeAvailable(dawn_prebuilt)
  find_package(Dawn CONFIG REQUIRED PATHS ${dawn_prebuilt_SOURCE_DIR}/lib64/cmake/Dawn NO_DEFAULT_PATH)
endif()
