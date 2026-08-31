qt_add_executable(omaview-bench
  bench.cpp
  ${CMAKE_SOURCE_DIR}/src/decoder.cpp
)
target_link_libraries(omaview-bench PRIVATE Qt6::Core Qt6::Gui)
target_include_directories(omaview-bench PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(omaview-bench PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
  WIN32_EXECUTABLE FALSE
  MACOSX_BUNDLE FALSE
)

qt_add_executable(omaview-navbench
  navbench.cpp
  ${CMAKE_SOURCE_DIR}/src/decodecache.cpp
  ${CMAKE_SOURCE_DIR}/src/decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/directorymodel.cpp
  ${CMAKE_SOURCE_DIR}/src/preloader.cpp
)
target_link_libraries(omaview-navbench PRIVATE Qt6::Core Qt6::Gui)
target_include_directories(omaview-navbench PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(omaview-navbench PROPERTIES
  RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}
  WIN32_EXECUTABLE FALSE
  MACOSX_BUNDLE FALSE
)
