add_executable(x4kit-tests
    test_main.cpp
    test_catalog.cpp
    test_character.cpp
    test_extension.cpp
    test_files.cpp
    test_patch.cpp
    test_diff.cpp
    test_xml.cpp
    test_entity.cpp
    test_gamestart.cpp
    test_station.cpp
    test_mission.cpp
    test_schema.cpp
    test_script.cpp
    test_project.cpp
    test_gamefs.cpp
    test_gamelog.cpp
    test_text.cpp
    test_index.cpp
    test_mesh.cpp
    test_texture.cpp
    test_ship.cpp
    test_models.cpp
    test_walkmap.cpp
    test_motion.cpp
    test_voice.cpp
    test_ui.cpp
)
target_link_libraries(x4kit-tests PRIVATE x4_core)
target_compile_options(x4kit-tests PRIVATE ${X4K_WARNINGS})
if(TARGET x4_backend)
    target_sources(x4kit-tests PRIVATE test_mcp.cpp test_update.cpp)  # (on Linux without the part that replaces files)
    target_link_libraries(x4kit-tests PRIVATE x4_backend)
endif()
add_test(NAME unit COMMAND x4kit-tests)

# mutation fuzzing of every parser that reads game or mod files (tests/fuzz.cpp); ctest runs a short synthetic smoke
add_executable(x4kit-fuzz fuzz.cpp)
target_link_libraries(x4kit-fuzz PRIVATE x4_core)
target_compile_options(x4kit-fuzz PRIVATE ${X4K_WARNINGS})
if(WIN32)
    target_link_libraries(x4kit-fuzz PRIVATE psapi)
endif()
add_test(NAME fuzz-smoke COMMAND x4kit-fuzz --synthetic --seconds 3)

# random sequences of changes, copies, resets and removals against the installed game (tests/soak.cpp); not in ctest: it needs the game
add_executable(x4kit-soak soak.cpp)
target_link_libraries(x4kit-soak PRIVATE x4_core)
target_compile_options(x4kit-soak PRIVATE ${X4K_WARNINGS})
