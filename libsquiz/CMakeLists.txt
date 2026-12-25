# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
cmake_minimum_required(VERSION 3.24)
project(libsquiz VERSION 1.0.7 LANGUAGES CXX)
if(PROJECT_IS_TOP_LEVEL AND MSVC)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
find_package(nlohmann_json 3.11 CONFIG REQUIRED)
find_package(Boost CONFIG REQUIRED)
include(GNUInstallDirs)
add_library(libsquiz STATIC src/cm_decode.cpp src/cm_pages.cpp src/report.cpp src/application_data.cpp src/mam_fields.cpp)
add_library(squiz::squiz ALIAS libsquiz)
set_target_properties(libsquiz PROPERTIES OUTPUT_NAME squiz PREFIX lib EXPORT_NAME squiz
  POSITION_INDEPENDENT_CODE ON)
target_compile_features(libsquiz PUBLIC cxx_std_17)
target_include_directories(libsquiz PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
target_link_libraries(libsquiz PUBLIC nlohmann_json::nlohmann_json)
target_link_libraries(libsquiz PRIVATE $<BUILD_INTERFACE:Boost::headers>)
option(LIBSQUIZ_USE_RUST "Build and use the Rust report validator" OFF)
if(LIBSQUIZ_USE_RUST)
  include(cmake/RustValidator.cmake)
endif()
if(MSVC)
  target_compile_options(libsquiz PRIVATE /W4 /permissive- /utf-8 /EHsc)
endif()

include(CMakePackageConfigHelpers)
configure_package_config_file(cmake/libsquizConfig.cmake.in
  "${CMAKE_CURRENT_BINARY_DIR}/libsquizConfig.cmake"
  INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/libsquiz"
  PATH_VARS CMAKE_INSTALL_BINDIR CMAKE_INSTALL_LIBDIR)
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/libsquizConfigVersion.cmake"
  VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
# Explicit SDK component: normal application packages contain runtime files only.
install(TARGETS libsquiz EXPORT libsquizTargets
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR} COMPONENT libsquiz-sdk EXCLUDE_FROM_ALL)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} COMPONENT libsquiz-sdk EXCLUDE_FROM_ALL)
install(EXPORT libsquizTargets NAMESPACE squiz:: DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/libsquiz"
  COMPONENT libsquiz-sdk EXCLUDE_FROM_ALL)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/libsquizConfig.cmake"
  "${CMAKE_CURRENT_BINARY_DIR}/libsquizConfigVersion.cmake"
  DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/libsquiz" COMPONENT libsquiz-sdk EXCLUDE_FROM_ALL)
install(FILES LICENSE licenses/lto-cm-analyzer.txt licenses/lto-cm-analyzer-errolt.txt licenses/boost.txt licenses/nlohmann-json.txt
  DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/libsquiz" COMPONENT libsquiz-sdk EXCLUDE_FROM_ALL)

if(PROJECT_IS_TOP_LEVEL)
  include(CTest)
endif()
if(BUILD_TESTING)
  if(LIBSQUIZ_USE_RUST)
    add_test(NAME libsquiz-rust COMMAND "${CARGO_EXECUTABLE}" test --locked
      --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
      --target-dir "${rust_target_dir}" ${rust_target_args})
  endif()
  add_executable(libsquiz-mam-fields-tests tests/mam_fields_tests.cpp)
  target_link_libraries(libsquiz-mam-fields-tests PRIVATE squiz::squiz)
  add_test(NAME libsquiz-mam-fields COMMAND libsquiz-mam-fields-tests)
  add_executable(libsquiz-application-tests tests/application_tests.cpp)
  target_link_libraries(libsquiz-application-tests PRIVATE squiz::squiz)
  add_test(NAME libsquiz-application COMMAND libsquiz-application-tests)
  add_executable(libsquiz-tests tests/report_tests.cpp)
  target_link_libraries(libsquiz-tests PRIVATE squiz::squiz)
  add_test(NAME libsquiz COMMAND libsquiz-tests)
  add_test(NAME libsquiz-sdk COMMAND "${CMAKE_COMMAND}"
    "-DROOT_BUILD=${CMAKE_BINARY_DIR}" "-DCONFIG=$<CONFIG>"
    "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/sdk-test"
    "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}" "-DNLOHMANN_DIR=${nlohmann_json_DIR}"
    "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
    "-DTOOLSET=${CMAKE_GENERATOR_TOOLSET}" "-DCXX=${CMAKE_CXX_COMPILER}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/sdk_test.cmake")
  set_tests_properties(libsquiz-sdk PROPERTIES TIMEOUT 180)
endif()
