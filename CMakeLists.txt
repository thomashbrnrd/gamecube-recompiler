cmake_minimum_required(VERSION 3.25)
project(path_of_radiance_recomp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)  # games are thousands of small functions: inline them across files

# What runs often in a played scene, so that the compiler favours it: a file from tools/record_profile.py.
set(PPC_PROFILE "" CACHE STRING "Profile to optimise for, or RECORD to build the executable that writes one")
if(PPC_PROFILE STREQUAL "RECORD")
  add_compile_options(-fprofile-instr-generate)
  add_link_options(-fprofile-instr-generate)
elseif(PPC_PROFILE)
  # Code changed since the recording, or never reached by it, is compiled as without a profile.
  add_compile_options(-fprofile-instr-use=${PPC_PROFILE} -Wno-profile-instr-out-of-date -Wno-profile-instr-unprofiled)
  file(SHA256 ${PPC_PROFILE} profile_hash)  # in the commands: a new recording under the same name recompiles everything
  add_compile_definitions(PPC_PROFILE_HASH=${profile_hash})
endif()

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
