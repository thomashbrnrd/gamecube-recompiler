cmake_minimum_required(VERSION 3.25)
project(path_of_radiance_recomp LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-Wall -Wextra)

add_subdirectory(ppc)
add_subdirectory(recomp)
add_subdirectory(runtime)

enable_testing()
add_subdirectory(tests)
