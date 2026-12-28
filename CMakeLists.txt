cmake_minimum_required(VERSION 3.25)

project(FileForge VERSION 0.0.1 LANGUAGES CXX)

include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 COMPONENTS Core Widgets REQUIRED)
qt_standard_project_setup()

add_library(FileForgeCore STATIC
    src/vfs/url.cpp
    src/vfs/registry.cpp
    src/vfs/windows/local_windows_filesystem.cpp
)
target_include_directories(FileForgeCore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
# Parse sources as UTF-8 on MSVC.
target_compile_options(FileForgeCore PRIVATE
    $<$<CXX_COMPILER_ID:MSVC,Clang>:/utf-8>
)
set_target_properties(FileForgeCore PROPERTIES
    AUTOMOC OFF
    AUTORCC OFF
    AUTOUIC OFF
)

qt_add_executable(${PROJECT_NAME}
    src/main.cpp
    src/ui/file_panel.cpp
    src/ui/mainwindow.cpp
)
target_link_libraries(${PROJECT_NAME} PRIVATE Qt6::Core Qt6::Widgets FileForgeCore)
# Parse sources as UTF-8 on MSVC.
target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<CXX_COMPILER_ID:MSVC,Clang>:/utf-8>
)
set_target_properties(${PROJECT_NAME} PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)
# Make the build-tree executable runnable as-is: generate a qt.conf next to
# it (build/<CONFIG>/) pointing Qt at the installed Qt6 prefix so plugins
# (platforms/qwindows*.dll etc.) can be located. Build-tree-only helper file;
# never installed, so install output stays untouched.
# Qt6_DIR points at <prefix>/share/Qt6; vcpkg keeps release plugins under
# <prefix>/Qt6 and debug plugins under <prefix>/debug/Qt6, so the prefix is
# selected per configuration.
cmake_path(GET Qt6_DIR PARENT_PATH _qt_root)
cmake_path(GET _qt_root PARENT_PATH _qt_root)
file(GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>/qt.conf"
    CONTENT "[Paths]\nPrefix=$<IF:$<CONFIG:Debug>,${_qt_root}/debug/Qt6,${_qt_root}/Qt6>\n"
)

install(TARGETS ${PROJECT_NAME}
    BUNDLE DESTINATION .
    LIBRARY DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

# Install rules: deploy the executable and its Qt runtime dependencies (DLLs,
# plugins, translations) next to it via the official Qt deployment machinery.
qt6_generate_deploy_app_script(
    TARGET ${PROJECT_NAME}
    OUTPUT_SCRIPT deploy_script
	NO_TRANSLATIONS
	NO_COMPILER_RUNTIME
)
install(CODE "
    set(QT_DEPLOY_PLUGINS_DIR \"${CMAKE_INSTALL_BINDIR}/plugins\")
")
install(SCRIPT ${deploy_script})

if(BUILD_TESTING)
    add_subdirectory(test)
endif()
