# Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
find_program(CARGO_EXECUTABLE cargo REQUIRED)
set(rust_target_dir "${CMAKE_CURRENT_BINARY_DIR}/cargo")
set(rust_output "${rust_target_dir}/release")

if(CMAKE_SYSTEM_NAME STREQUAL "Windows" AND MSVC)
  if(NOT MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "The Windows Rust integration currently targets MSVC x64")
  endif()
  set(rust_target_args --target x86_64-pc-windows-msvc)
  set(rust_output "${rust_target_dir}/x86_64-pc-windows-msvc/release")
  set(rust_filename squiz_rust.dll)
  set(rust_import "${rust_output}/squiz_rust.dll.lib")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT CMAKE_CROSSCOMPILING)
  set(rust_filename libsquiz_rust.so)
else()
  message(FATAL_ERROR "The Rust validator is supported for native Linux and Windows MSVC x64 builds")
endif()

set(rust_library "${rust_output}/${rust_filename}")
set(rust_byproducts "${rust_library}")
if(WIN32)
  list(APPEND rust_byproducts "${rust_import}")
  if(CMAKE_CONFIGURATION_TYPES)
    set(rust_config_dir "/$<CONFIG>")
  endif()
  set(rust_runtime_commands
    COMMAND "${CMAKE_COMMAND}" -E make_directory
      "${CMAKE_BINARY_DIR}${rust_config_dir}" "${CMAKE_CURRENT_BINARY_DIR}${rust_config_dir}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${rust_library}"
      "${CMAKE_BINARY_DIR}${rust_config_dir}/${rust_filename}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${rust_library}"
      "${CMAKE_CURRENT_BINARY_DIR}${rust_config_dir}/${rust_filename}")
endif()

# Invoke Cargo through CMake so Cargo tracks all Rust sources and dependencies.
add_custom_target(libsquiz-rust-build
  COMMAND "${CARGO_EXECUTABLE}" build --release --locked
    --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml"
    --target-dir "${rust_target_dir}" ${rust_target_args}
  ${rust_runtime_commands}
  BYPRODUCTS ${rust_byproducts}
  VERBATIM)
add_library(libsquiz::rust_runtime SHARED IMPORTED)
set_target_properties(libsquiz::rust_runtime PROPERTIES IMPORTED_LOCATION "${rust_library}")
if(WIN32)
  set_target_properties(libsquiz::rust_runtime PROPERTIES IMPORTED_IMPLIB "${rust_import}")
endif()
add_dependencies(libsquiz libsquiz-rust-build)
target_compile_definitions(libsquiz PRIVATE LIBSQUIZ_USE_RUST_VALIDATOR)
target_link_libraries(libsquiz PRIVATE libsquiz::rust_runtime)

if(WIN32)
  install(FILES "${rust_library}" "${rust_import}"
    DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT libsquiz-sdk EXCLUDE_FROM_ALL)
  if(NOT PROJECT_IS_TOP_LEVEL)
    install(FILES "${rust_library}" DESTINATION .)
  endif()
else()
  set_target_properties(libsquiz::rust_runtime PROPERTIES IMPORTED_NO_SONAME TRUE)
  install(FILES "${rust_library}"
    DESTINATION "${CMAKE_INSTALL_LIBDIR}" COMPONENT libsquiz-sdk EXCLUDE_FROM_ALL)
  if(NOT PROJECT_IS_TOP_LEVEL)
    install(FILES "${rust_library}" DESTINATION "${CMAKE_INSTALL_LIBDIR}")
  endif()
endif()
