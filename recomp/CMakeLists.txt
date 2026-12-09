add_library(ppcrecomp_core STATIC
    src/dol.cpp
    src/ppc_decode.cpp
    src/analysis.cpp
)
target_include_directories(ppcrecomp_core PUBLIC src)

add_executable(ppcrecomp src/main.cpp)
target_link_libraries(ppcrecomp PRIVATE ppcrecomp_core)
