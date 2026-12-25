add_library(ppc STATIC
    ppc_decode.cpp
    interp.cpp
    dispatch.cpp
    estimates.cpp
    memory.cpp
)
target_include_directories(ppc PUBLIC .)
