add_executable(proteus_test
    main.c
)

target_link_libraries(proteus_test PRIVATE
    MergeSource::Options
    Proteus::Proteus
)

add_dependencies(proteus_test
    proteus_test_hello_world
)

target_compile_definitions(proteus_test PRIVATE
    PROTEUS_TEST_PLUGIN_PATH="$<TARGET_FILE:proteus_test_hello_world>"
)

add_test(
    NAME proteus_hello_world
    COMMAND proteus_test
)