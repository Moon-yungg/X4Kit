add_library(x4_core STATIC
    src/catalog.cpp
    src/entity.cpp
    src/entities/economy.cpp
    src/entities/ships.cpp
    src/entities/stations.cpp
    src/entities/jobs.cpp
    src/entities/factions.cpp
    src/entities/gamestarts.cpp
    src/entities/start_scripts.cpp
    src/entities/interface.cpp
    src/entities/help.cpp
    src/ui_look.cpp
    src/ui_files.cpp
    src/ui_menu.cpp
    src/ui_panel.cpp
    src/orders.cpp
    src/report.cpp
    src/entities/universe.cpp
    src/map.cpp
    src/map_edit.cpp
    src/extension.cpp
    src/files.cpp
    src/gamefs.cpp
    src/gamelog.cpp
    src/gametest.cpp
    src/blender.cpp
    src/icons.cpp
    src/index.cpp
    src/inflate.cpp
    src/md5.cpp
    src/material.cpp
    src/mesh.cpp
    src/mission.cpp
    src/mission_blocks.cpp
    src/mission_rewards.cpp
    src/mission_words.cpp
    src/model.cpp
    src/project.cpp
    src/zip.cpp
    src/project_text.cpp
    src/schema.cpp
    src/script.cpp
    src/script_edit.cpp
    src/script_saves.cpp
    src/script_text.cpp
    src/text.cpp
    src/texture.cpp
    src/xml.cpp
    src/xml_diff.cpp
    src/xml_patch.cpp
    src/xmf.cpp
    src/xac.cpp
    src/motion.cpp
    src/motion_rig.cpp
    src/animation.cpp
    src/character.cpp
    src/character_rig.cpp
    src/character_project.cpp
    src/character_shapes.cpp
    src/character_parts.cpp
    src/summary.cpp
    src/entities/lookups.cpp
    src/entities/masterdata.cpp
    src/film.cpp
    src/sound.cpp
    src/voice.cpp
    src/gltf.cpp
    src/image.cpp
    src/ani.cpp
    src/collision.cpp
    src/scene.cpp
    src/ship_fit.cpp
    src/ship_project.cpp
    src/shell.cpp
    src/weapon_parts.cpp
)
target_include_directories(x4_core PUBLIC include PRIVATE src)
target_link_libraries(x4_core PUBLIC pugixml PRIVATE meshoptimizer zlib ufbx jolt)
target_include_directories(x4_core SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/bcdec)  # header-only
# glTF's JSON; PNG/JPEG reading and BC encoding for imported models (header-only)
target_include_directories(x4_core SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/json/single_include
    ${CMAKE_SOURCE_DIR}/third_party/stb)
target_compile_options(x4_core PRIVATE ${X4K_WARNINGS})
if(WIN32)
    target_link_libraries(x4_core PRIVATE advapi32 shell32 ole32)
endif()
