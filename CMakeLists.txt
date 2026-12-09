cmake_minimum_required(VERSION 3.20)

set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

project(moonbase_cpp
    # VERSION is managed by semantic-release; do not edit by hand.
    VERSION 4.18.0
    DESCRIPTION "C++ SDK for Moonbase license activation: headers plus one bundled C file"
    LANGUAGES CXX C)

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(MOONBASE_IS_TOP_LEVEL ON)
else()
    set(MOONBASE_IS_TOP_LEVEL OFF)
endif()

option(MOONBASE_BUILD_TESTS "Build Moonbase C++ SDK tests" ${MOONBASE_IS_TOP_LEVEL})
option(MOONBASE_BUILD_EXAMPLES "Build Moonbase C++ SDK examples" ${MOONBASE_IS_TOP_LEVEL})
option(MOONBASE_BUILD_JUCE_EXAMPLE
    "Build the JUCE bridge example (fetches JUCE; off by default)" OFF)
option(MOONBASE_BUILD_JUCE_NATIVE_EXAMPLE
    "Build the native JUCE module sample app (fetches JUCE; off by default)" OFF)
option(MOONBASE_BUILD_UI_SNAPSHOTS
    "Build the UI snapshot harness for visual tests (fetches JUCE; off by default)" OFF)
option(MOONBASE_BUILD_JUCE_TESTS
    "Build the JUCE module unit tests (fetches JUCE + doctest; off by default)" OFF)

# For a JUCE project consuming this repository through FetchContent or
# add_subdirectory. On, the build adds the moonbase_licensing module target with
# JUCE's juce_add_module and leaves out the core SDK target and everything built
# on it, so OpenSSL, CURL and nlohmann_json are never looked up. JUCE has to be
# added before this project unless one of the JUCE targets above fetches it.
# Opt-in because adding the module whenever JUCE is present would collide with
# projects that call juce_add_module on it themselves.
option(MOONBASE_JUCE_MODULE_ONLY
    "Only add the moonbase_licensing JUCE module (JUCE must be added first); skips the core SDK target and its OpenSSL/CURL lookups" OFF)

# Optional sanitizer for the test targets. One of: address | thread | undefined
# | address,undefined (ASan and TSan can't be combined). Empty = off, so normal
# builds are unaffected. Example:
#   cmake -B build-tsan -DMOONBASE_BUILD_JUCE_TESTS=ON -DMOONBASE_SANITIZER=thread
set(MOONBASE_SANITIZER "" CACHE STRING
    "Sanitizer for test targets: address | thread | undefined | address,undefined")

function(moonbase_apply_sanitizer target)
    if(MOONBASE_SANITIZER AND NOT MSVC)
        target_compile_options(${target} PRIVATE
            -fsanitize=${MOONBASE_SANITIZER} -fno-omit-frame-pointer -g)
        target_link_options(${target} PRIVATE -fsanitize=${MOONBASE_SANITIZER})
    endif()
endfunction()

# Everything from here to the matching endif() is the core SDK or builds on it,
# so MOONBASE_JUCE_MODULE_ONLY leaves all of it out.
if(NOT MOONBASE_JUCE_MODULE_ONLY)
    # The libcurl HTTP transport is the SDK's default. Turning it off drops the
    # dependency, and the consumer supplies its own http_client. (A JUCE-only
    # build wants MOONBASE_JUCE_MODULE_ONLY instead, which skips this whole block.)
    option(MOONBASE_USE_CURL "Build the SDK target with the libcurl HTTP transport" ON)

    if(MOONBASE_USE_CURL)
        find_package(CURL REQUIRED)
    endif()
    find_package(OpenSSL REQUIRED)

    find_package(nlohmann_json QUIET)
    if(NOT nlohmann_json_FOUND)
        include(FetchContent)
        set(JSON_Install OFF CACHE BOOL "" FORCE)
        FetchContent_Declare(
            nlohmann_json
            URL https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz
            DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
        FetchContent_MakeAvailable(nlohmann_json)
        set(MOONBASE_NLOHMANN_FETCHED ON)
    endif()

    # The bundled mldsa-native, which verifies the ML-DSA-44 half of
    # ML-DSA-44-ES256 license tokens. It is C, so it is the one part of the SDK
    # that is compiled rather than header-only: a small static library that
    # moonbase::licensing links for its consumers. Position-independent, so it
    # links into shared libraries and plugins.
    add_library(moonbase_mldsa STATIC include/moonbase/detail/mldsa/mldsa_verify.c)
    set_target_properties(moonbase_mldsa PROPERTIES
        EXPORT_NAME mldsa
        C_STANDARD 99
        POSITION_INDEPENDENT_CODE ON)
    moonbase_apply_sanitizer(moonbase_mldsa)

    add_library(moonbase_cpp INTERFACE)
    add_library(moonbase::licensing ALIAS moonbase_cpp)
    set_target_properties(moonbase_cpp PROPERTIES EXPORT_NAME licensing)

    target_compile_features(moonbase_cpp INTERFACE cxx_std_17)
    target_include_directories(moonbase_cpp
        INTERFACE
            $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>)
    target_link_libraries(moonbase_cpp
        INTERFACE
            moonbase_mldsa
            OpenSSL::SSL
            OpenSSL::Crypto)
    if(MOONBASE_USE_CURL)
        target_link_libraries(moonbase_cpp INTERFACE CURL::libcurl)
    else()
        target_compile_definitions(moonbase_cpp INTERFACE MOONBASE_DISABLE_CURL_TRANSPORT=1)
    endif()

    # The device fingerprint reads IOPlatformUUID from the IO registry. IOKit works
    # inside the App Sandbox and under a hardened runtime, where spawning `ioreg`
    # does not, which is why plugins can use the default resolver at all. INTERFACE,
    # so it flows through install(EXPORT) to consumers doing find_package(moonbase_cpp);
    # tests/consumer_smoke is what proves that export is right.
    #
    # macOS only, mirroring the TARGET_OS_OSX gate in moonbase_device_id_resolver.hpp.
    # APPLE alone is also true for iOS, tvOS and watchOS, which never compile the IOKit
    # path but would still inherit the framework through the exported interface and
    # could fail to link. CMAKE_SYSTEM_NAME is "Darwin" only for macOS.
    if(APPLE AND CMAKE_SYSTEM_NAME STREQUAL "Darwin")
        target_link_libraries(moonbase_cpp INTERFACE "-framework IOKit" "-framework CoreFoundation")
    endif()
    if(MOONBASE_NLOHMANN_FETCHED)
        target_include_directories(moonbase_cpp
            INTERFACE
                $<BUILD_INTERFACE:${nlohmann_json_SOURCE_DIR}/include>)
    else()
        target_link_libraries(moonbase_cpp
            INTERFACE
                nlohmann_json::nlohmann_json)
    endif()
    target_compile_definitions(moonbase_cpp
        INTERFACE
            MOONBASE_CPP_VERSION="${PROJECT_VERSION}")

    if(MOONBASE_BUILD_EXAMPLES)
        add_executable(moonbase_activation_example examples/activation.cpp)
        target_link_libraries(moonbase_activation_example PRIVATE moonbase::licensing)
    endif()

    # Device id diagnostic: prints this machine's device id and how it was derived.
    # Support asks customers to run it, and the cross-SDK parity workflow builds it to
    # compare against @moonbase.sh/licensing.
    #
    # Kept separate from MOONBASE_BUILD_EXAMPLES so the parity workflow can build it
    # without the rest, but still defaulted off for subprojects: a consumer using
    # FetchContent or add_subdirectory should not silently acquire an application
    # target, which is the whole point of the MOONBASE_BUILD_* opt-outs.
    option(MOONBASE_BUILD_DEVICE_ID_TOOL
        "Build the moonbase_device_id diagnostic" ${MOONBASE_IS_TOP_LEVEL})

    if(MOONBASE_BUILD_DEVICE_ID_TOOL)
        # Needs no HTTP transport, so it still links with MOONBASE_USE_CURL=OFF.
        add_executable(moonbase_device_id examples/device_id.cpp)
        target_link_libraries(moonbase_device_id PRIVATE moonbase::licensing)
    endif()

    if(MOONBASE_BUILD_JUCE_EXAMPLE)
        enable_language(C)
        if(APPLE)
            enable_language(OBJC OBJCXX)
        endif()
        add_subdirectory(examples/juce)
    endif()

    if(MOONBASE_BUILD_TESTS)
        enable_testing()

        find_package(doctest QUIET)
        if(NOT doctest_FOUND)
            include(FetchContent)
            set(DOCTEST_NO_INSTALL ON CACHE BOOL "" FORCE)
            FetchContent_Declare(
                doctest
                URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.11.tar.gz
                DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
            FetchContent_MakeAvailable(doctest)
            list(APPEND CMAKE_MODULE_PATH "${doctest_SOURCE_DIR}/scripts/cmake")
        endif()

        add_executable(moonbase_tests
            tests/main.cpp
            tests/client_tests.cpp
            tests/device_id_resolver_tests.cpp
            tests/fingerprint_reader_tests.cpp
            tests/fingerprint_spec_tests.cpp
            tests/fingerprint_tests.cpp
            tests/header_smoke_tests.cpp
            tests/inventory_tests.cpp
            tests/licensing_tests.cpp
            tests/migration_tests.cpp
            tests/process_dedup_tests.cpp
            tests/release_access_tests.cpp
            tests/signature_tests.cpp
            tests/store_tests.cpp
            tests/sub_product_tests.cpp
            tests/trial_tests.cpp
            tests/validator_tests.cpp
            tests/version_tests.cpp
            tests/live_tests.cpp)
        target_link_libraries(moonbase_tests PRIVATE moonbase::licensing doctest::doctest)

        # An absolute path baked in at configure time, so the conformance suite is
        # found regardless of ctest's working directory or where a multi-config
        # generator puts the binary. CMAKE_CURRENT_SOURCE_DIR is forward-slashed on
        # every platform, so this needs no escaping.
        target_compile_definitions(moonbase_tests PRIVATE
            MOONBASE_FINGERPRINT_VECTORS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors/fingerprint-vectors.json"
            MOONBASE_RELEASE_ACCESS_VECTORS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors/release-access-vectors.json"
            MOONBASE_SIGNATURE_VECTORS_PATH="${CMAKE_CURRENT_SOURCE_DIR}/tests/vectors/signature-vectors.json")
        moonbase_apply_sanitizer(moonbase_tests)
        include(doctest)
        doctest_discover_tests(moonbase_tests)
    endif()

    install(TARGETS moonbase_cpp moonbase_mldsa
        EXPORT moonbase_cppTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    install(FILES "${PROJECT_SOURCE_DIR}/LICENSE"
        DESTINATION "${CMAKE_INSTALL_DOCDIR}")

    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/moonbase_cppConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMajorVersion)
    configure_package_config_file(
        cmake/moonbase_cppConfig.cmake.in
        "${PROJECT_BINARY_DIR}/moonbase_cppConfig.cmake"
        INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/moonbase_cpp)

    install(EXPORT moonbase_cppTargets
        FILE moonbase_cppTargets.cmake
        NAMESPACE moonbase::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/moonbase_cpp)
    install(FILES
        "${PROJECT_BINARY_DIR}/moonbase_cppConfig.cmake"
        "${PROJECT_BINARY_DIR}/moonbase_cppConfigVersion.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/moonbase_cpp)
endif()

# The native sample app, the UI snapshot harness and the JUCE tests all consume
# the JUCE module, so fetch JUCE for them. MOONBASE_JUCE_MODULE_ONLY uses the
# JUCE the consuming project has already added instead.
set(MOONBASE_ADD_JUCE_MODULE ${MOONBASE_JUCE_MODULE_ONLY})
if(MOONBASE_BUILD_JUCE_NATIVE_EXAMPLE OR MOONBASE_BUILD_UI_SNAPSHOTS OR MOONBASE_BUILD_JUCE_TESTS)
    enable_language(C)
    if(APPLE)
        enable_language(OBJC OBJCXX)
    endif()

    include(FetchContent)
    set(MOONBASE_JUCE_VERSION "8.0.4" CACHE STRING "JUCE tag to fetch for the JUCE module targets")
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG ${MOONBASE_JUCE_VERSION}
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
    set(MOONBASE_ADD_JUCE_MODULE ON)
endif()

# Add the module once here so the targets above can share it (juce_add_module on
# the same folder twice would collide). The TARGET check leaves alone a parent
# project that has already added the module itself.
if(MOONBASE_ADD_JUCE_MODULE AND NOT TARGET moonbase_licensing)
    if(NOT COMMAND juce_add_module)
        message(FATAL_ERROR
            "MOONBASE_JUCE_MODULE_ONLY adds the moonbase_licensing module with JUCE's "
            "juce_add_module(), so JUCE has to be added first: call "
            "add_subdirectory() or FetchContent_MakeAvailable() on JUCE before moonbase_cpp.")
    endif()

    juce_add_module(${CMAKE_CURRENT_SOURCE_DIR}/modules/moonbase_licensing)

    # juce_animation is JUCE 8.0.4+, so the module cannot name it in its
    # `dependencies:` line without breaking JUCE 6 and 7. Link it here when
    # this JUCE has it: the module then uses juce::Animator, and falls back
    # to its own equivalent implementation when it does not.
    if(TARGET juce::juce_animation)
        target_link_libraries(moonbase_licensing INTERFACE juce::juce_animation)
    endif()
endif()

if(MOONBASE_BUILD_JUCE_NATIVE_EXAMPLE)
    add_subdirectory(examples/juce-native)
endif()

if(MOONBASE_BUILD_UI_SNAPSHOTS)
    add_subdirectory(tests/visual)
endif()

# JUCE module unit tests (doctest, links the moonbase_licensing JUCE module).
# Placed after the SDK-test block so doctest is already available when both
# MOONBASE_BUILD_TESTS and MOONBASE_BUILD_JUCE_TESTS are enabled together.
if(MOONBASE_BUILD_JUCE_TESTS)
    enable_testing()
    add_subdirectory(tests/juce)
endif()
