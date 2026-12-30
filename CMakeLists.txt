cmake_minimum_required(VERSION 3.16)
project(HalfOpen VERSION 0.1.1 LANGUAGES C)

# HalfOpen is published as a standalone C11 library.  It depends on an
# installed Tidemark 0.1.0 package; see README.md.
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(Tidemark 0.1.0 EXACT CONFIG REQUIRED)

add_library(HalfOpen STATIC src/buffer.c)
add_library(HalfOpen::HalfOpen ALIAS HalfOpen)
target_compile_features(HalfOpen PUBLIC c_std_11)
target_include_directories(HalfOpen PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(HalfOpen PUBLIC Tidemark::Tidemark)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(HalfOpen PRIVATE
        -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
endif()

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    include(CTest)
    if(BUILD_TESTING)
        add_executable(halfopen_test tests/test_buffer.c)
        target_link_libraries(halfopen_test PRIVATE
            HalfOpen::HalfOpen)
        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(halfopen_test PRIVATE
                -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
        endif()
        add_test(NAME halfopen.test COMMAND halfopen_test)

        add_executable(halfopen_self_alias_regression tests/regression-self-alias.c)
        target_link_libraries(halfopen_self_alias_regression PRIVATE
            HalfOpen::HalfOpen)
        add_test(NAME halfopen.regression.self_alias
            COMMAND halfopen_self_alias_regression)

        add_executable(halfopen_alias_regression tests/test_alias_regression.c)
        target_link_libraries(halfopen_alias_regression PRIVATE
            HalfOpen::HalfOpen)
        add_test(NAME halfopen.regression.alias COMMAND halfopen_alias_regression)

        if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(halfopen_self_alias_regression PRIVATE
                -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
            target_compile_options(halfopen_alias_regression PRIVATE
                -Wall -Wextra -Wpedantic -Werror -pedantic-errors)
        endif()
    endif()
endif()

set(package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/HalfOpen")
install(TARGETS HalfOpen EXPORT HalfOpenTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}")
install(FILES include/halfopen/buffer.h
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/halfopen")
install(EXPORT HalfOpenTargets NAMESPACE HalfOpen::
    DESTINATION "${package_dir}")
configure_package_config_file(cmake/HalfOpenConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/HalfOpenConfig.cmake"
    INSTALL_DESTINATION "${package_dir}")
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/HalfOpenConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY ExactVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/HalfOpenConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/HalfOpenConfigVersion.cmake"
    DESTINATION "${package_dir}")
