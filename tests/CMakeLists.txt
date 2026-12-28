add_executable(npe_tests test_main.cpp)

target_link_libraries(npe_tests PRIVATE npe_core)
target_compile_definitions(npe_tests PRIVATE NPE_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

if(MSVC)
    target_compile_options(npe_tests PRIVATE /W4 /permissive- /EHsc)
else()
    target_compile_options(npe_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_test(NAME npe_core_tests COMMAND npe_tests)
