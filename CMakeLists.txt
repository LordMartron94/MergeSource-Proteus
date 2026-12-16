file(GLOB_RECURSE proteus_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c"
)

add_library(proteus SHARED ${proteus_sources})
add_library(Proteus::Proteus ALIAS proteus)

target_include_directories(proteus PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(proteus
    PRIVATE MergeSource::Options
    PUBLIC Nexus::Nexus Echo::Echo
)
