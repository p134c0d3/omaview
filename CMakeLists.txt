cmake_minimum_required(VERSION 3.21)
project(OmaView VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Quick Qml Gui Concurrent)
qt_standard_project_setup(REQUIRES 6.5)

# ---------------------------------------------------------------------------
# The QML module. Three non-obvious requirements, each with an ADR:
#   NO_GENERATE_PLUGIN_SOURCE  -- we hand-write OmaViewPlugin (ADR-003)
#   CLASS_NAME                 -- must match our hand-written class (ADR-003)
#   target_include_directories -- generated qmltyperegistrations reaches our
#                                 headers via __has_include (ADR-002)
# ---------------------------------------------------------------------------
qt_add_qml_module(omaview
  URI OmaView
  VERSION 1.0
  PLUGIN_TARGET omaview
  CLASS_NAME OmaViewPlugin
  NO_GENERATE_PLUGIN_SOURCE
  OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/qml/OmaView
  SOURCES
    src/decodecache.h src/decodecache.cpp
    src/decoder.h src/decoder.cpp
    src/preloader.h src/preloader.cpp
    src/imageprovider.h src/imageprovider.cpp
    src/directorymodel.h src/directorymodel.cpp
    src/omaview.h src/omaview.cpp
    src/plugin.cpp
)
target_link_libraries(omaview PRIVATE Qt6::Quick Qt6::Qml Qt6::Gui Qt6::Concurrent)
target_include_directories(omaview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

add_subdirectory(bench)

include(CTest)
if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
