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
    add_executable(proteus_seal
        tools/p_seal.c
    )

    target_link_libraries(proteus_seal PRIVATE
        MergeSource::Options
        Nexus::Nexus
        Echo::Echo
        Proteus::Proteus
        ${CMAKE_DL_LIBS}
    )

    install(TARGETS proteus_seal
        RUNTIME DESTINATION bin
    )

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

# --- PLUGIN BUILD SUPPORT ---

include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/ProteusPlugin.cmake")

# --- TESTING ---

option(PROTEUS_BUILD_TESTS "Build Proteus tests" OFF)

if(PROTEUS_BUILD_TESTS)
    if(NOT TARGET proteus_seal)
        find_program(PROTEUS_EXTERNAL_SEALER NAMES proteus_seal)

        if(NOT PROTEUS_EXTERNAL_SEALER)
            message(FATAL_ERROR
                "PROTEUS_BUILD_TESTS requires PROTEUS_BUILD_TOOLS "
                "or an installed proteus_seal executable."
            )
        endif()
    endif()

    add_subdirectory(example_plugins/hello_world)
    add_subdirectory(tests)
endif()