add_library(proteus_test_hello_world SHARED
    main.c
)

target_link_libraries(proteus_test_hello_world PRIVATE
    MergeSource::Options
    Proteus::PluginAPI
)

set_target_properties(proteus_test_hello_world PROPERTIES
    C_VISIBILITY_PRESET hidden
)

proteus_plugin_seal(proteus_test_hello_world)
if(TARGET proteus_sign)
# Public fixture seed; a real publisher supplies a private key separately.
set(proteus_smoke_seed "${CMAKE_CURRENT_BINARY_DIR}/test-seed")
file(WRITE "${proteus_smoke_seed}" "0123456789abcdef0123456789abcdef")
file(CHMOD "${proteus_smoke_seed}" PERMISSIONS OWNER_READ OWNER_WRITE)
add_dependencies(proteus_test_hello_world proteus_sign)
add_custom_command(TARGET proteus_test_hello_world POST_BUILD
    COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:proteus_test_hello_world>" "${proteus_smoke_seed}"
    VERBATIM)

endif()
