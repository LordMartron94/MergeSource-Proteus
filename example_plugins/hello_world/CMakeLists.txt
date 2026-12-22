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
# Only test builds add this example; a real publisher supplies a private key.
add_dependencies(proteus_test_hello_world proteus_sign)
add_custom_command(TARGET proteus_test_hello_world POST_BUILD
    COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:proteus_test_hello_world>" "${PROTEUS_TEST_SEED}"
    VERBATIM)

endif()
