cmake_minimum_required(VERSION 3.25)
project(path_of_radiance_recomp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Aurora (MIT, github.com/encounter/aurora): renders the GX stream. Checkout kept outside the repository.
set(AURORA_DIR "" CACHE PATH "Aurora checkout, enables ppcrun_native --render")
if(AURORA_DIR)
  set(AURORA_ENABLE_TESTS OFF CACHE BOOL "" FORCE)
  add_subdirectory(${AURORA_DIR} ${CMAKE_BINARY_DIR}/aurora EXCLUDE_FROM_ALL)
endif()

add_compile_options(-Wall -Wextra)

add_subdirectory(ppc)
add_subdirectory(recomp)
add_subdirectory(runtime)

enable_testing()
add_subdirectory(tests)
