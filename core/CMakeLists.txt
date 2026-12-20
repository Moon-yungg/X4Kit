add_library(x4_core STATIC
    src/catalog.cpp
    src/extension.cpp
    src/gamefs.cpp
    src/xml.cpp
    src/xml_diff.cpp
    src/xml_patch.cpp
)
target_include_directories(x4_core PUBLIC include)
target_link_libraries(x4_core PUBLIC pugixml)
target_compile_options(x4_core PRIVATE ${X4K_WARNINGS})
if(WIN32)
    target_link_libraries(x4_core PRIVATE advapi32)
endif()
