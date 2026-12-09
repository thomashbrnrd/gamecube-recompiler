add_executable(test_sem test_sem.cpp)
target_link_libraries(test_sem PRIVATE ppc)
add_test(NAME sem COMMAND test_sem)
