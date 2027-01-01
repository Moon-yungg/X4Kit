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
x4k_common_headers(x4kit-tests)
if(TARGET x4_backend)
    target_sources(x4kit-tests PRIVATE test_mcp.cpp test_update.cpp)  # (on Linux without the part that replaces files)
    target_link_libraries(x4kit-tests PRIVATE x4_backend)
endif()
# side by side: together these run every test once (test_main.cpp)
foreach(part RANGE 1 8)
    add_test(NAME unit-${part} COMMAND x4kit-tests --part ${part}/8)
endforeach()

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

# the game's things under names that say nothing, in a mod: whether X4Kit still knows them (tests/strangers.cpp); needs the game, too
add_executable(x4kit-strangers strangers.cpp)
target_link_libraries(x4kit-strangers PRIVATE x4_core)
target_compile_options(x4kit-strangers PRIVATE ${X4K_WARNINGS})

# what a real mod brings, a folder given to it: whether X4Kit lists it, opens it and allows its values (tests/foreign.cpp); needs the game
add_executable(x4kit-foreign foreign.cpp)
target_link_libraries(x4kit-foreign PRIVATE x4_core)
target_compile_options(x4kit-foreign PRIVATE ${X4K_WARNINGS})
