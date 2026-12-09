add_library(ppc STATIC
    ppc_decode.cpp
    interp.cpp
)
target_include_directories(ppc PUBLIC .)
