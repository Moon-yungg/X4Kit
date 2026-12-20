add_executable(x4kit-tests
    test_main.cpp
    test_catalog.cpp
    test_extension.cpp
    test_patch.cpp
    test_diff.cpp
)
target_link_libraries(x4kit-tests PRIVATE x4_core)
target_compile_options(x4kit-tests PRIVATE ${X4K_WARNINGS})
add_test(NAME unit COMMAND x4kit-tests)
