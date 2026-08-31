find_package(Qt6 REQUIRED COMPONENTS Test)

qt_add_executable(tst_decoder
  tst_decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/directorymodel.cpp
)
target_link_libraries(tst_decoder PRIVATE Qt6::Test Qt6::Gui)
target_include_directories(tst_decoder PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(tst_decoder PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# No ENVIRONMENT needed: the suite is QTEST_GUILESS_MAIN, so it never touches a
# platform plugin.
add_test(NAME decoder COMMAND tst_decoder)

qt_add_executable(tst_cache
  tst_cache.cpp
  ${CMAKE_SOURCE_DIR}/src/decodecache.cpp
  ${CMAKE_SOURCE_DIR}/src/decoder.cpp
  ${CMAKE_SOURCE_DIR}/src/preloader.cpp
)
target_link_libraries(tst_cache PRIVATE Qt6::Test Qt6::Gui)
target_include_directories(tst_cache PRIVATE ${CMAKE_SOURCE_DIR}/src)
set_target_properties(tst_cache PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

add_test(NAME cache COMMAND tst_cache)
