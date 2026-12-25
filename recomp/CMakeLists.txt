add_library(ppcrecomp_core STATIC
    src/dol.cpp
    src/disc.cpp
    src/analysis.cpp
    src/effects.cpp
    src/emit_c.cpp
    src/locals.cpp
)
target_include_directories(ppcrecomp_core PUBLIC src)
target_link_libraries(ppcrecomp_core PUBLIC ppc)

find_package(zstd CONFIG REQUIRED)  # RVZ disc images
target_link_libraries(ppcrecomp_core PRIVATE zstd::libzstd)

add_executable(ppcrecomp src/main.cpp)
target_link_libraries(ppcrecomp PRIVATE ppcrecomp_core)
