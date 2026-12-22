# The examples in this directory are complete programs to copy from. They build
# with PROTEUS_BUILD_EXAMPLES and are also built and run by the tests.

function(proteus_example_library name source)
    add_library(proteus_example_${name} SHARED ${source})
    target_link_libraries(proteus_example_${name} PRIVATE MergeSource::Options Proteus::PluginAPI)
    target_compile_definitions(proteus_example_${name} PRIVATE ${ARGN})
    set_target_properties(proteus_example_${name} PROPERTIES
        C_VISIBILITY_PRESET hidden
        PREFIX ""
        OUTPUT_NAME ${name}
        LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(proteus_examples proteus_example_${name})
endfunction()

function(proteus_example_program name source)
    add_executable(proteus_example_${name} ${source})
    target_link_libraries(proteus_example_${name} PRIVATE MergeSource::Options Proteus::Proteus)
    set_target_properties(proteus_example_${name} PROPERTIES
        OUTPUT_NAME ${name}
        RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}")
    add_dependencies(proteus_examples proteus_example_${name})
endfunction()

add_custom_target(proteus_examples)
add_dependencies(proteus_examples proteus_sign)

proteus_example_program(greeter_host contract/greeter_host.c)
proteus_example_library(greeter_plugin contract/greeter_plugin.c)

proteus_example_program(counter_host replacement/counter_host.c)
proteus_example_library(counter_1 replacement/counter_plugin.c COUNTER_BUILD=1)
proteus_example_library(counter_2 replacement/counter_plugin.c COUNTER_BUILD=2)

if(PROTEUS_BUILD_TESTS)
    # Each test signs copies of the built plugins, as a publisher would, and
    # runs the host with the signer's public key.
    function(proteus_example_test name host expected)
        set(plugins)
        foreach(plugin IN LISTS ARGN)
            list(APPEND plugins "$<TARGET_FILE:proteus_example_${plugin}>")
        endforeach()
        string(REPLACE ";" "|" plugins "${plugins}")
        add_test(NAME proteus_example_${name} COMMAND "${CMAKE_COMMAND}"
            "-DSIGN=$<TARGET_FILE:proteus_sign>"
            "-DSEED=${PROTEUS_TEST_SEED}"
            "-DHOST=$<TARGET_FILE:proteus_example_${host}>"
            "-DPLUGINS=${plugins}"
            "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/test-${name}"
            "-DEXPECTED=${expected}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/run_example.cmake")
        set_tests_properties(proteus_example_${name} PROPERTIES TIMEOUT 60)
    endfunction()

    proteus_example_test(contract greeter_host
        "plugin says: greeter loaded.*plugin says: Hello, world!.*plugin says: greeter unloaded"
        greeter_plugin)
    proteus_example_test(replacement counter_host
        "build 1, total 5.*build 2, total 10.*downgrade refused.*build 2, total 15"
        counter_1 counter_2)
endif()
