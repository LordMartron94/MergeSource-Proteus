file(GLOB_RECURSE proteus_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)

add_library(proteus SHARED ${proteus_sources})
add_library(Proteus::Proteus ALIAS proteus)

target_include_directories(proteus PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(proteus
    PRIVATE
        MergeSource::Options
        ${CMAKE_DL_LIBS}
    PUBLIC
        Nexus::Nexus
        Echo::Echo
)

# --- PLUGIN API ---

add_library(proteus_plugin_api INTERFACE)
add_library(Proteus::PluginAPI ALIAS proteus_plugin_api)

target_include_directories(proteus_plugin_api INTERFACE
    "${CMAKE_CURRENT_SOURCE_DIR}"
)

target_link_libraries(proteus_plugin_api INTERFACE
    Nexus::Nexus
    Echo::Echo
)

# --- UTILITIES ---

option(PROTEUS_BUILD_TOOLS "Build Proteus utilities" ON)

if(PROTEUS_BUILD_TOOLS)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(proteus_sign
            tools/p_sign.c
        )

        target_link_libraries(proteus_sign PRIVATE
            MergeSource::Options
            Nexus::Nexus
            Echo::Echo
            Proteus::Proteus
            ${CMAKE_DL_LIBS}
        )

        install(TARGETS proteus_sign
            RUNTIME DESTINATION bin
        )
    endif()
endif()

# --- TESTING ---

option(PROTEUS_BUILD_TESTS "Build Proteus tests" OFF)

if(PROTEUS_BUILD_TESTS)
    if(NOT TARGET proteus_sign)
        message(FATAL_ERROR
            "PROTEUS_BUILD_TESTS requires PROTEUS_BUILD_TOOLS on Linux."
        )
    endif()

    # Public test data shared by the example and the tests, never a deployment
    # credential.
    set(PROTEUS_TEST_SEED_TEXT "0123456789abcdef0123456789abcdef")
    set(PROTEUS_TEST_SEED "${CMAKE_CURRENT_BINARY_DIR}/test-seed")
    file(WRITE "${PROTEUS_TEST_SEED}" "${PROTEUS_TEST_SEED_TEXT}")
    file(CHMOD "${PROTEUS_TEST_SEED}" PERMISSIONS OWNER_READ OWNER_WRITE)

    add_subdirectory(example_plugins/hello_world)
    add_subdirectory(tests)
endif()
# --- BENCHMARKS ---

if(TARGET proteus_sign)
    add_subdirectory(benchmarks)
endif()
