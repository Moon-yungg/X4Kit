add_executable(x4kit-cli main.cpp audit.cpp character.cpp mission.cpp motion.cpp script.cpp ship.cpp voice.cpp ui.cpp $<$<BOOL:${WIN32}>:x4kit-cli.manifest>)
target_link_libraries(x4kit-cli PRIVATE x4_core)
if(TARGET x4_backend)  # the MCP server stands on the editor's requests
    target_sources(x4kit-cli PRIVATE mcp.cpp)
    target_compile_definitions(x4kit-cli PRIVATE X4KIT_MCP)
    target_link_libraries(x4kit-cli PRIVATE x4_backend)
endif()
target_compile_options(x4kit-cli PRIVATE ${X4K_WARNINGS})
x4k_common_headers(x4kit-cli)
