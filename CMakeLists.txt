cmake_minimum_required(VERSION 3.21)
project(QuirewiseWebp VERSION 1.0.0 LANGUAGES C)

# Quirewise WebP: standalone WebP (VP8/VP8L/ALPH) decoder, lossless encoder
# and animation frame access. Self-contained: no third-party or sibling
# package dependencies. Pure C11.

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(QUIREWISE_WEBP_BUILD_SHARED "Build as a shared library" OFF)
option(QUIREWISE_WEBP_BUILD_EXAMPLES "Build the direct-call example" ON)

if(QUIREWISE_WEBP_BUILD_SHARED)
    set(QW_LIBRARY_TYPE SHARED)
else()
    set(QW_LIBRARY_TYPE STATIC)
endif()

set(QW_WEBP_SOURCES
    src/webp_alpha.c
    src/webp_animation.c
    src/webp_decode.c
    src/webp_encode.c
    src/webp_lossless.c
    src/webp_parser.c
    src/webp_vp8.c
    src/webp_vp8_reconstruct.c)

add_library(quirewise_webp ${QW_LIBRARY_TYPE} ${QW_WEBP_SOURCES})
add_library(Quirewise::Webp ALIAS quirewise_webp)
set_target_properties(quirewise_webp PROPERTIES
    EXPORT_NAME Webp
    OUTPUT_NAME quirewise_webp
    POSITION_INDEPENDENT_CODE ON
    C_STANDARD 11
    C_STANDARD_REQUIRED ON
    C_EXTENSIONS OFF
    C_VISIBILITY_PRESET hidden
    VERSION ${PROJECT_VERSION}
    SOVERSION ${PROJECT_VERSION_MAJOR})
if(QUIREWISE_WEBP_BUILD_SHARED)
    target_compile_definitions(quirewise_webp PRIVATE QUIREWISE_WEBP_BUILDING_SHARED)
    target_compile_definitions(quirewise_webp INTERFACE QUIREWISE_WEBP_SHARED)
endif()
target_compile_features(quirewise_webp PUBLIC c_std_11)
target_include_directories(quirewise_webp
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src")
if(MSVC)
    target_compile_options(quirewise_webp PRIVATE /W4)
else()
    target_compile_options(quirewise_webp PRIVATE -Wall -Wextra -Wpedantic
        -Wshadow -Wstrict-prototypes -Wmissing-prototypes)
endif()

if(QUIREWISE_WEBP_BUILD_EXAMPLES)
    add_executable(webp_demo examples/webp_demo.c)
    target_compile_features(webp_demo PRIVATE c_std_11)
    target_link_libraries(webp_demo PRIVATE Quirewise::Webp)
    if(MSVC)
        target_compile_options(webp_demo PRIVATE /W4)
    else()
        target_compile_options(webp_demo PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

install(TARGETS quirewise_webp EXPORT QuirewiseWebpTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES README.md LICENSE CHANGELOG.md SECURITY.md DEPENDENCIES.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR})
install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DOCDIR}/docs)
install(EXPORT QuirewiseWebpTargets
    NAMESPACE Quirewise::
    FILE QuirewiseWebpTargets.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseWebp)

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/QuirewiseWebpConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseWebpConfig.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseWebp)
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseWebpConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseWebpConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/QuirewiseWebpConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/QuirewiseWebp)

if(BUILD_TESTING)
    function(qw_webp_test name source)
        add_executable(${name} ${source} tests/webp_test_support.c)
        target_compile_features(${name} PRIVATE c_std_11)
        target_link_libraries(${name} PRIVATE Quirewise::Webp)
        if(MSVC)
            target_compile_options(${name} PRIVATE /W4)
        else()
            target_compile_options(${name} PRIVATE -Wall -Wextra -Wpedantic)
        endif()
        add_test(NAME ${name} COMMAND ${name})
        set_tests_properties(${name} PROPERTIES
            ENVIRONMENT "QW_WEBP_DATA_DIR=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/webp")
    endfunction()

    qw_webp_test(quirewise_webp_public_test tests/webp_public_test.c)
    qw_webp_test(quirewise_webp_animation_cancel_test
        tests/webp_animation_cancel_test.c)

    # The deep codec/VP8 coverage tests use internal (non-exported) interfaces,
    # so they compile the library sources directly. This keeps the shared
    # library's exported symbol surface to the public API while still testing
    # the exact same source files in both static and shared configurations.
    add_executable(quirewise_webp_codec_test
        tests/webp_codec_test.c
        tests/webp_vp8_coverage_test.c
        tests/webp_vp8_recon_test.c
        tests/webp_test_support.c
        ${QW_WEBP_SOURCES})
    target_compile_features(quirewise_webp_codec_test PRIVATE c_std_11)
    target_include_directories(quirewise_webp_codec_test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/include"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    if(MSVC)
        target_compile_options(quirewise_webp_codec_test PRIVATE /W4)
    else()
        target_compile_options(quirewise_webp_codec_test PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME quirewise_webp_codec_test COMMAND quirewise_webp_codec_test)
    set_tests_properties(quirewise_webp_codec_test PROPERTIES
        ENVIRONMENT "QW_WEBP_DATA_DIR=${CMAKE_CURRENT_SOURCE_DIR}/tests/data/webp")
endif()
