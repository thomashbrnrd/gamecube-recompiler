add_executable(test_sem test_sem.cpp)
target_link_libraries(test_sem PRIVATE ppc)
add_test(NAME sem COMMAND test_sem)

add_executable(test_effects test_effects.cpp)
target_link_libraries(test_effects PRIVATE ppcrecomp_core)
add_test(NAME effects COMMAND test_effects)

add_executable(test_dolphin test_dolphin.cpp)
target_link_libraries(test_dolphin PRIVATE ppc)
add_test(NAME dolphin COMMAND test_dolphin ${CMAKE_CURRENT_SOURCE_DIR}/data/semantics.bin)
