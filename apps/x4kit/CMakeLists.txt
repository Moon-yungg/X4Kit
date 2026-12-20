add_executable(x4kit-cli main.cpp)
target_link_libraries(x4kit-cli PRIVATE x4_core)
target_compile_options(x4kit-cli PRIVATE ${X4K_WARNINGS})
