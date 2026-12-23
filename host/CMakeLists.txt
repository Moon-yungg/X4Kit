# X4Kit editor: native Win32 host with a WebView2 UI (../frontend, React + TypeScript), as CDKit's.
# The UI is built by npm into bin/web; without npm the host still builds and shows an empty page.

include(FetchContent)
# WebView2 SDK (headers + static loader): its NuGet package, pinned and hashed (the same version as CDKit)
FetchContent_Declare(webview2
    URL https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/1.0.4258.31/microsoft.web.webview2.1.0.4258.31.nupkg
    URL_HASH SHA256=56f7f4b8bf9aee4b8efefbbdd4f67d5f74ebd1b100ed0806da71bf76af481aa9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(webview2)
set(WEBVIEW2_DIR ${webview2_SOURCE_DIR}/build/native)

if(NOT EXISTS ${CMAKE_SOURCE_DIR}/third_party/json/single_include/nlohmann/json.hpp)
    message(FATAL_ERROR "third_party/json is missing: run python scripts/setup_deps.py")
endif()

# every request of the editor and the MCP server over them: the editor and x4kit-cli share it
option(X4KIT_UPDATES "X4Kit looks for its own new versions" ON)  # OFF: Nexus Mods (docs/RELEASING.md)
set(X4KIT_UPDATER updater.cpp)
if(NOT X4KIT_UPDATES)
    set(X4KIT_UPDATER updater_none.cpp)
endif()
add_library(x4_backend STATIC
    backend.cpp
    editor_pipe.cpp
    mcp.cpp
    mcp_methods.cpp
    settings.cpp
    update_feed.cpp
    update_install.cpp
    ${X4KIT_UPDATER}
    icons.cpp
    entities.cpp
    interface.cpp
    gametest.cpp
    models.cpp
    missions.cpp
    scripts.cpp
    characters.cpp
    ships.cpp
    animations.cpp
    capture.cpp
    map.cpp
    gameicons.cpp
)
target_include_directories(x4_backend PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${WEBVIEW2_DIR}/include)
target_include_directories(x4_backend SYSTEM PUBLIC ${CMAKE_SOURCE_DIR}/third_party/json/single_include)
target_compile_options(x4_backend PRIVATE ${X4K_WARNINGS})
target_compile_definitions(x4_backend PRIVATE X4KIT_VERSION="${PROJECT_VERSION}")
target_link_libraries(x4_backend PUBLIC x4_core shlwapi shell32 ole32 user32 gdi32 advapi32 bcrypt)
if(X4KIT_UPDATES)
    target_link_libraries(x4_backend PUBLIC winhttp)
endif()
# the running number of a release, given by scripts/deploy.py; 0: a build of one's own, which never updates itself
set(X4KIT_BUILD_NUMBER 0 CACHE STRING "number of the release (docs/RELEASING.md)")
set_source_files_properties(updater.cpp PROPERTIES COMPILE_DEFINITIONS X4KIT_BUILD_NUMBER=${X4KIT_BUILD_NUMBER})

# rc.exe is called directly: CMake's dependency scanner around it (cmcldeps) is not in every CMake; the icon is named instead
set(CMAKE_NINJA_CMCLDEPS_RC 0)
set_source_files_properties(x4kit.rc PROPERTIES OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/x4kit.ico)
add_executable(x4kit_editor WIN32 main.cpp host_window.cpp app.manifest x4kit.rc)
set_target_properties(x4kit_editor PROPERTIES OUTPUT_NAME "X4Kit")
target_include_directories(x4kit_editor PRIVATE ${WEBVIEW2_DIR}/include)
target_include_directories(x4kit_editor SYSTEM PRIVATE ${CMAKE_SOURCE_DIR}/third_party/json/single_include)
target_compile_options(x4kit_editor PRIVATE ${X4K_WARNINGS})
target_compile_definitions(x4kit_editor PRIVATE X4KIT_VERSION="${PROJECT_VERSION}")
target_link_libraries(x4kit_editor PRIVATE x4_backend ${WEBVIEW2_DIR}/x64/WebView2LoaderStatic.lib shlwapi crypt32
    shell32 ole32 user32 gdi32 advapi32 dwmapi version)

# the UI: npm build into bin/web, plus the translation catalogs the page loads beside it
set(WEB_OUT ${CMAKE_BINARY_DIR}/bin/web)
find_program(NPM_EXECUTABLE NAMES npm.cmd npm)
if(NPM_EXECUTABLE)
    file(GLOB_RECURSE WEB_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/frontend/src/*)
    file(GLOB WEB_LOCALES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/i18n/locales/*.json)
    file(GLOB WEB_PUBLIC CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/frontend/public/*)
    # (npm ci only when the dependencies change: it takes far longer than the build)
    set(WEB_DEPS_STAMP ${CMAKE_CURRENT_BINARY_DIR}/frontend-deps.stamp)
    add_custom_command(OUTPUT ${WEB_DEPS_STAMP}
        COMMAND ${NPM_EXECUTABLE} ci --no-audit --no-fund
        COMMAND ${CMAKE_COMMAND} -E touch ${WEB_DEPS_STAMP}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/frontend
        DEPENDS ${CMAKE_SOURCE_DIR}/frontend/package.json ${CMAKE_SOURCE_DIR}/frontend/package-lock.json
        COMMENT "Installing the editor UI's packages (npm ci)"
        VERBATIM)
    set(WEB_STAMP ${CMAKE_CURRENT_BINARY_DIR}/frontend.stamp)
    add_custom_command(OUTPUT ${WEB_STAMP}
        # (X4KIT_WEBVIEW2: frontend/licenses.ts puts every component's licence into bin/web/licenses.json)
        COMMAND ${CMAKE_COMMAND} -E env X4KIT_WEBVIEW2=${webview2_SOURCE_DIR} ${NPM_EXECUTABLE} run build -- --outDir ${WEB_OUT} --emptyOutDir
        COMMAND ${CMAKE_COMMAND} -E copy_directory ${CMAKE_SOURCE_DIR}/i18n/locales ${WEB_OUT}/locales
        COMMAND ${CMAKE_COMMAND} -E touch ${WEB_STAMP}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}/frontend
        DEPENDS ${WEB_DEPS_STAMP} ${WEB_SOURCES} ${WEB_LOCALES} ${WEB_PUBLIC} ${CMAKE_SOURCE_DIR}/frontend/index.html
                ${CMAKE_SOURCE_DIR}/frontend/vite.config.ts ${CMAKE_SOURCE_DIR}/frontend/tsconfig.json
                ${CMAKE_SOURCE_DIR}/third_party/mediapipe/VERSION ${CMAKE_SOURCE_DIR}/frontend/licenses.ts ${CMAKE_SOURCE_DIR}/scripts/setup_deps.py
        COMMENT "Building the editor UI (npm)"
        VERBATIM)
    add_custom_target(x4kit_editor_ui ALL DEPENDS ${WEB_STAMP})
    add_dependencies(x4kit_editor x4kit_editor_ui)
else()
    message(STATUS "npm not found - the editor's UI is not built (install Node.js)")
endif()
