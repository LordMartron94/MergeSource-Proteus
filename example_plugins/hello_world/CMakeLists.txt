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