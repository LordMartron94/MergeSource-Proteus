add_library(proteus_test_hello_world SHARED fixtures/p_hello_world.c)
target_link_libraries(proteus_test_hello_world PRIVATE MergeSource::Options Proteus::PluginAPI)
set_target_properties(proteus_test_hello_world PROPERTIES C_VISIBILITY_PRESET hidden)
add_dependencies(proteus_test_hello_world proteus_sign)
add_custom_command(TARGET proteus_test_hello_world POST_BUILD
    COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:proteus_test_hello_world>" "${PROTEUS_TEST_SEED}"
    VERBATIM)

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

if(TARGET proteus_sign)
    add_dependencies(proteus_test proteus_sign)
endif()

target_compile_definitions(proteus_test PRIVATE
    PROTEUS_TEST_PLUGIN_PATH="$<TARGET_FILE:proteus_test_hello_world>"
    PROTEUS_TEST_SEED_TEXT="${PROTEUS_TEST_SEED_TEXT}"
)

add_test(
    NAME proteus_hello_world
    COMMAND proteus_test
)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET proteus_sign)
find_package(Python3 REQUIRED COMPONENTS Interpreter)

add_library(proteus_toctouc_interposer SHARED p_toctouc_interposer.c)
target_link_libraries(proteus_toctouc_interposer PRIVATE MergeSource::Options Proteus::Proteus ${CMAKE_DL_LIBS})
target_compile_definitions(proteus_toctouc_interposer PRIVATE _GNU_SOURCE=1)

add_library(proteus_toctouc_dependency SHARED fixtures/p_dependency.c)
target_link_libraries(proteus_toctouc_dependency PRIVATE MergeSource::Options Nexus::Nexus)
set_target_properties(proteus_toctouc_dependency PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/origin")

foreach(variant IN ITEMS a b fail pinned pinned_fail origin absolute large)
    add_library(proteus_toctouc_${variant} SHARED fixtures/p_fixture.c)
    target_link_libraries(proteus_toctouc_${variant} PRIVATE MergeSource::Options Proteus::PluginAPI)
    set_target_properties(proteus_toctouc_${variant} PROPERTIES
        C_VISIBILITY_PRESET hidden NO_SONAME ON)
    target_link_options(proteus_toctouc_${variant} PRIVATE "-Wl,-soname,proteus-toctouc-fixture.so")
    if(variant STREQUAL "b")
        target_compile_definitions(proteus_toctouc_${variant} PRIVATE P_FIXTURE_ID=2)
    else()
        target_compile_definitions(proteus_toctouc_${variant} PRIVATE P_FIXTURE_ID=1)
    endif()
    if(variant STREQUAL "pinned_fail")
        target_compile_definitions(proteus_toctouc_${variant} PRIVATE P_FIXTURE_FAIL=1)
        target_link_options(proteus_toctouc_${variant} PRIVATE "-Wl,-z,nodelete")
    elseif(variant STREQUAL "fail")
        target_compile_definitions(proteus_toctouc_${variant} PRIVATE P_FIXTURE_FAIL=1)
    elseif(variant STREQUAL "large")
        target_compile_definitions(proteus_toctouc_${variant} PRIVATE P_FIXTURE_LARGE=1)
    elseif(variant STREQUAL "pinned")
        target_link_options(proteus_toctouc_${variant} PRIVATE "-Wl,-z,nodelete")
    elseif(variant STREQUAL "origin" OR variant STREQUAL "absolute")
        target_compile_definitions(proteus_toctouc_${variant} PRIVATE P_FIXTURE_DEPENDENCY=1)
        target_link_libraries(proteus_toctouc_${variant} PRIVATE proteus_toctouc_dependency)
        if(variant STREQUAL "origin")
            set_target_properties(proteus_toctouc_${variant} PROPERTIES
                LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/origin"
                BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "$ORIGIN")
        else()
            set_target_properties(proteus_toctouc_${variant} PROPERTIES
                BUILD_WITH_INSTALL_RPATH TRUE INSTALL_RPATH "${CMAKE_CURRENT_BINARY_DIR}/origin")
        endif()
    endif()
    if(NOT variant STREQUAL "b")
        add_dependencies(proteus_toctouc_${variant} proteus_sign)
        add_custom_command(TARGET proteus_toctouc_${variant} POST_BUILD
            COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:proteus_toctouc_${variant}>" "${PROTEUS_TEST_SEED}"
            VERBATIM)
    endif()
endforeach()

add_executable(proteus_toctouc_tests p_toctouc_tests.c)
target_link_libraries(proteus_toctouc_tests PRIVATE MergeSource::Options Proteus::Proteus)
target_compile_definitions(proteus_toctouc_tests PRIVATE PROTEUS_TEST_SEED_TEXT="${PROTEUS_TEST_SEED_TEXT}")
set_target_properties(proteus_toctouc_tests PROPERTIES ENABLE_EXPORTS ON)
add_dependencies(proteus_toctouc_tests proteus_toctouc_interposer
    proteus_toctouc_a proteus_toctouc_b proteus_toctouc_fail proteus_toctouc_pinned proteus_toctouc_pinned_fail
    proteus_toctouc_origin proteus_toctouc_absolute proteus_toctouc_large)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/toctouc-manifest.json" CONTENT
"{\"driver\":\"$<TARGET_FILE:proteus_toctouc_tests>\",\"interposer\":\"$<TARGET_FILE:proteus_toctouc_interposer>\",\"a\":\"$<TARGET_FILE:proteus_toctouc_a>\",\"b\":\"$<TARGET_FILE:proteus_toctouc_b>\",\"fail\":\"$<TARGET_FILE:proteus_toctouc_fail>\",\"pinned\":\"$<TARGET_FILE:proteus_toctouc_pinned>\",\"pinned_fail\":\"$<TARGET_FILE:proteus_toctouc_pinned_fail>\",\"origin\":\"$<TARGET_FILE:proteus_toctouc_origin>\",\"absolute\":\"$<TARGET_FILE:proteus_toctouc_absolute>\",\"large\":\"$<TARGET_FILE:proteus_toctouc_large>\",\"dependency\":\"$<TARGET_FILE:proteus_toctouc_dependency>\"}\n")
add_test(NAME proteus_toctouc COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/toctouc.py"
    "${CMAKE_CURRENT_BINARY_DIR}/toctouc-manifest.json")
set_tests_properties(proteus_toctouc PROPERTIES TIMEOUT 180)

endif()


# --- TRUST ---

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET proteus_sign)
foreach(variant IN ITEMS unsigned signed namespace_root)
    add_library(proteus_trust_${variant} SHARED fixtures/p_trust.c)
    target_link_libraries(proteus_trust_${variant} PRIVATE MergeSource::Options Proteus::PluginAPI)
    set_target_properties(proteus_trust_${variant} PROPERTIES C_VISIBILITY_PRESET hidden)
    if(variant STREQUAL "namespace_root")
        target_compile_definitions(proteus_trust_${variant} PRIVATE P_TRUST_IDENTIFIER="com.acme")
    else()
        target_compile_definitions(proteus_trust_${variant} PRIVATE P_TRUST_IDENTIFIER="com.acme.x")
    endif()
    if(NOT variant STREQUAL "unsigned")
        add_dependencies(proteus_trust_${variant} proteus_sign)
        add_custom_command(TARGET proteus_trust_${variant} POST_BUILD
            COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:proteus_trust_${variant}>" "${PROTEUS_TEST_SEED}"
            VERBATIM)
    endif()
endforeach()

add_executable(proteus_trust_tests p_trust_tests.c)
target_link_libraries(proteus_trust_tests PRIVATE MergeSource::Options Proteus::Proteus)
target_compile_definitions(proteus_trust_tests PRIVATE
    PROTEUS_TEST_SEED_TEXT="${PROTEUS_TEST_SEED_TEXT}"
    P_TRUST_UNSIGNED_PATH="$<TARGET_FILE:proteus_trust_unsigned>"
    P_TRUST_SIGNED_PATH="$<TARGET_FILE:proteus_trust_signed>"
    P_TRUST_NAMESPACE_ROOT_PATH="$<TARGET_FILE:proteus_trust_namespace_root>")
add_dependencies(proteus_trust_tests proteus_trust_unsigned proteus_trust_signed proteus_trust_namespace_root)
add_test(NAME proteus_trust COMMAND proteus_trust_tests)

endif()

# --- VERSION CONSTRAINTS ---

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
add_library(proteus_version_fixture SHARED fixtures/p_version.c)
target_link_libraries(proteus_version_fixture PRIVATE MergeSource::Options Proteus::PluginAPI)
set_target_properties(proteus_version_fixture PROPERTIES C_VISIBILITY_PRESET hidden)

add_executable(proteus_version_tests p_version_tests.c)
target_link_libraries(proteus_version_tests PRIVATE MergeSource::Options Proteus::Proteus)
target_compile_definitions(proteus_version_tests PRIVATE P_VERSION_PLUGIN_PATH="$<TARGET_FILE:proteus_version_fixture>")
set_target_properties(proteus_version_tests PROPERTIES ENABLE_EXPORTS ON)
add_dependencies(proteus_version_tests proteus_version_fixture)
add_test(NAME proteus_version COMMAND proteus_version_tests)

endif()

# --- DEPENDENCIES ---

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
add_library(proteus_dependency_needed SHARED fixtures/p_needed.c)
target_link_libraries(proteus_dependency_needed PRIVATE MergeSource::Options Nexus::Nexus)

add_library(proteus_dependency_needs SHARED fixtures/p_needs.c)
target_link_libraries(proteus_dependency_needs PRIVATE MergeSource::Options Proteus::PluginAPI proteus_dependency_needed)
set_target_properties(proteus_dependency_needs PROPERTIES C_VISIBILITY_PRESET hidden)

# Also names an auxiliary filter library, which the native loader would load.
add_library(proteus_dependency_auxiliary SHARED fixtures/p_needs.c)
target_link_libraries(proteus_dependency_auxiliary PRIVATE MergeSource::Options Proteus::PluginAPI proteus_dependency_needed)
set_target_properties(proteus_dependency_auxiliary PROPERTIES C_VISIBILITY_PRESET hidden)
target_link_options(proteus_dependency_auxiliary PRIVATE "-Wl,--auxiliary=p_dependency_filtee.so")

# The overlaid copy needs the string table to end before the last 16 bytes of its page. A sanitized build imports what
# every inline function of the headers calls, so the unused ones are dropped.
foreach(fixture IN ITEMS needs auxiliary)
    target_compile_options(proteus_dependency_${fixture} PRIVATE -ffunction-sections)
    target_link_options(proteus_dependency_${fixture} PRIVATE "-Wl,--gc-sections")
endforeach()

add_dependencies(proteus_dependency_needs proteus_sign)
add_custom_command(TARGET proteus_dependency_needs POST_BUILD
    COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:proteus_dependency_needs>" "${PROTEUS_TEST_SEED}"
    VERBATIM)

add_executable(proteus_dependency_tests p_dependency_tests.c)
target_link_libraries(proteus_dependency_tests PRIVATE MergeSource::Options Proteus::Proteus)
set_target_properties(proteus_dependency_tests PROPERTIES ENABLE_EXPORTS ON)
target_compile_definitions(proteus_dependency_tests PRIVATE
    PROTEUS_TEST_SEED_TEXT="${PROTEUS_TEST_SEED_TEXT}"
    P_DEPENDENCY_NEEDS_PATH="$<TARGET_FILE:proteus_dependency_needs>"
    P_DEPENDENCY_AUXILIARY_PATH="$<TARGET_FILE:proteus_dependency_auxiliary>"
    P_DEPENDENCY_DISGUISED_PATH="${CMAKE_CURRENT_BINARY_DIR}/disguised.so")
add_dependencies(proteus_dependency_tests proteus_dependency_needs proteus_dependency_auxiliary)
add_test(NAME proteus_dependency COMMAND proteus_dependency_tests)

endif()

# --- CONTRACTS ---

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND TARGET proteus_sign)
add_executable(proteus_contract_tests p_contract_tests.c)
target_link_libraries(proteus_contract_tests PRIVATE MergeSource::Options Proteus::Proteus)
target_compile_definitions(proteus_contract_tests PRIVATE PROTEUS_TEST_SEED_TEXT="${PROTEUS_TEST_SEED_TEXT}")
set_target_properties(proteus_contract_tests PROPERTIES ENABLE_EXPORTS ON)

function(proteus_contract_fixture name)
    add_library(proteus_contract_${name} SHARED fixtures/p_contract.c)
    target_link_libraries(proteus_contract_${name} PRIVATE MergeSource::Options Proteus::PluginAPI)
    set_target_properties(proteus_contract_${name} PROPERTIES C_VISIBILITY_PRESET hidden)
    target_compile_definitions(proteus_contract_${name} PRIVATE ${ARGN})
    # The hostile ones stay unsigned: the tests rewrite copies of their bytes.
    if(NOT "${name}" MATCHES "^hostile")
        add_dependencies(proteus_contract_${name} proteus_sign)
        add_custom_command(TARGET proteus_contract_${name} POST_BUILD
            COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:proteus_contract_${name}>" "${PROTEUS_TEST_SEED}"
            VERBATIM)
    endif()
    add_dependencies(proteus_contract_tests proteus_contract_${name})
    string(TOUPPER "${name}" upper)
    target_compile_definitions(proteus_contract_tests PRIVATE
        P_CONTRACT_${upper}_PATH="$<TARGET_FILE:proteus_contract_${name}>")
endfunction()

proteus_contract_fixture(plugin)
proteus_contract_fixture(newer P_CONTRACT_NEWER=1)
proteus_contract_fixture(older P_CONTRACT_OLDER=1)
proteus_contract_fixture(needs_clock P_CONTRACT_NEEDS_CLOCK=1)
proteus_contract_fixture(wants_clock P_CONTRACT_WANTS_CLOCK=1)
proteus_contract_fixture(log_major P_CONTRACT_LOG_MAJOR=2)
proteus_contract_fixture(bad_constraint P_CONTRACT_BAD_CONSTRAINT=1)
proteus_contract_fixture(shapes P_CONTRACT_SHAPES=1)
foreach(variant IN ITEMS spacing parameter_type return_type parameter_count function_name scalar_size field_order field_type unlisted_type)
    string(TOUPPER "${variant}" upper)
    proteus_contract_fixture(${variant} P_CONTRACT_SHAPES=1 P_CONTRACT_${upper}=1)
endforeach()

proteus_contract_fixture(no_schema P_CONTRACT_SHAPES=1 PROTEUS_SCHEMAS=0)
proteus_contract_fixture(no_schema_field_order P_CONTRACT_SHAPES=1 PROTEUS_SCHEMAS=0 P_CONTRACT_FIELD_ORDER=1)

proteus_contract_fixture(hostile P_CONTRACT_SHAPES=1)
# The other symbol hash table format.
proteus_contract_fixture(hostile_sysv P_CONTRACT_SHAPES=1)
target_link_options(proteus_contract_hostile_sysv PRIVATE "-Wl,--hash-style=sysv")
target_compile_definitions(proteus_contract_tests PRIVATE P_CONTRACT_MUTATED_PATH="${CMAKE_CURRENT_BINARY_DIR}/mutated.so")

add_test(NAME proteus_contract COMMAND proteus_contract_tests)

endif()

# --- REPLACEMENT ---

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
add_executable(proteus_replacement_tests p_replacement_tests.c)
target_link_libraries(proteus_replacement_tests PRIVATE MergeSource::Options Proteus::Proteus)
set_target_properties(proteus_replacement_tests PROPERTIES ENABLE_EXPORTS ON)

function(proteus_replacement_fixture name build)
    add_library(proteus_replacement_${name} SHARED fixtures/p_replacement.c)
    target_link_libraries(proteus_replacement_${name} PRIVATE MergeSource::Options Proteus::PluginAPI)
    set_target_properties(proteus_replacement_${name} PROPERTIES C_VISIBILITY_PRESET hidden)
    target_compile_definitions(proteus_replacement_${name} PRIVATE P_REPLACEMENT_BUILD=${build} ${ARGN})
    add_dependencies(proteus_replacement_tests proteus_replacement_${name})
    string(TOUPPER "${name}" upper)
    target_compile_definitions(proteus_replacement_tests PRIVATE
        P_REPLACEMENT_${upper}_PATH="$<TARGET_FILE:proteus_replacement_${name}>")
endfunction()

proteus_replacement_fixture(stateless_1 1 P_REPLACEMENT_STATELESS=1 P_REPLACEMENT_EXTRA=1)
proteus_replacement_fixture(fail_load 3 P_REPLACEMENT_STATELESS=1 P_REPLACEMENT_FAIL_LOAD=1)
proteus_replacement_fixture(stateless_2 2 P_REPLACEMENT_STATELESS=1)
proteus_replacement_fixture(stateful_1 1)
proteus_replacement_fixture(stateful_2 2)
proteus_replacement_fixture(fail_suspend 1 P_REPLACEMENT_FAIL_SUSPEND=1)
proteus_replacement_fixture(bad_state 1 P_REPLACEMENT_BAD_STATE=1)
proteus_replacement_fixture(fail_unload 1 P_REPLACEMENT_STATELESS=1 P_REPLACEMENT_FAIL_UNLOAD=1)
proteus_replacement_fixture(stranger 5 P_REPLACEMENT_IDENTIFIER="proteus.test.stranger")
proteus_replacement_fixture(fail_resume 3 P_REPLACEMENT_FAIL_RESUME=1)
proteus_replacement_fixture(other_state 4 P_REPLACEMENT_STATE_VERSION=2U)
proteus_replacement_fixture(other_schema 6 P_REPLACEMENT_OTHER_SCHEMA=1)
proteus_replacement_fixture(bare 2 P_REPLACEMENT_STATELESS=1 P_REPLACEMENT_NO_LOAD=1 P_REPLACEMENT_NO_UNLOAD=1)
proteus_replacement_fixture(no_load 2 P_REPLACEMENT_NO_LOAD=1)
proteus_replacement_fixture(empty_state 1 P_REPLACEMENT_EMPTY_STATE=1)
proteus_replacement_fixture(wide_1 1 P_REPLACEMENT_WIDE=1)
proteus_replacement_fixture(wide_2 2 P_REPLACEMENT_WIDE=1)
proteus_replacement_fixture(wide_other 7 P_REPLACEMENT_WIDE=1 P_REPLACEMENT_OTHER_EXTRA=1)

add_test(NAME proteus_replacement COMMAND proteus_replacement_tests)

# Its load fails and its image cannot leave the process.
proteus_replacement_fixture(pinned_fail_load 3 P_REPLACEMENT_STATELESS=1 P_REPLACEMENT_FAIL_LOAD=1)
target_link_options(proteus_replacement_pinned_fail_load PRIVATE "-Wl,-z,nodelete")

endif()

# --- ADMISSION ---

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
add_executable(proteus_admission_tests p_admission_tests.c)
target_link_libraries(proteus_admission_tests PRIVATE MergeSource::Options Proteus::Proteus)
set_target_properties(proteus_admission_tests PROPERTIES ENABLE_EXPORTS ON)
add_dependencies(proteus_admission_tests
    proteus_replacement_stateless_1 proteus_replacement_stateless_2 proteus_replacement_fail_load
    proteus_replacement_pinned_fail_load)
target_compile_definitions(proteus_admission_tests PRIVATE
    P_ADMISSION_PLUGIN_PATH="$<TARGET_FILE:proteus_replacement_stateless_1>"
    P_ADMISSION_OTHER_PATH="$<TARGET_FILE:proteus_replacement_stateless_2>"
    P_ADMISSION_FAIL_LOAD_PATH="$<TARGET_FILE:proteus_replacement_fail_load>"
    P_ADMISSION_PINNED_PATH="$<TARGET_FILE:proteus_replacement_pinned_fail_load>"
    P_ADMISSION_COPY_PATH="${CMAKE_CURRENT_BINARY_DIR}/admitted.so")
add_test(NAME proteus_admission COMMAND proteus_admission_tests)

endif()

# --- CONNECT ---

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
add_executable(proteus_connect_tests p_connect_tests.c)
target_link_libraries(proteus_connect_tests PRIVATE MergeSource::Options Proteus::Proteus)
set_target_properties(proteus_connect_tests PROPERTIES ENABLE_EXPORTS ON)

function(proteus_connect_fixture name build)
    add_library(proteus_connect_${name} SHARED fixtures/p_connect.c)
    target_link_libraries(proteus_connect_${name} PRIVATE MergeSource::Options Proteus::PluginAPI)
    set_target_properties(proteus_connect_${name} PROPERTIES C_VISIBILITY_PRESET hidden)
    target_compile_definitions(proteus_connect_${name} PRIVATE P_CONNECT_BUILD=${build} ${ARGN})
    add_dependencies(proteus_connect_tests proteus_connect_${name})
    string(TOUPPER "${name}" upper)
    target_compile_definitions(proteus_connect_tests PRIVATE P_CONNECT_${upper}_PATH="$<TARGET_FILE:proteus_connect_${name}>")
endfunction()

proteus_connect_fixture(provider_1 1)
proteus_connect_fixture(provider_2 2)
proteus_connect_fixture(provider_4 4)
proteus_connect_fixture(stateful_1 1 P_CONNECT_STATEFUL=1)
proteus_connect_fixture(stateful_2 2 P_CONNECT_STATEFUL=1)
proteus_connect_fixture(fail_load 3 P_CONNECT_FAIL_LOAD=1)
proteus_connect_fixture(major 3 P_CONNECT_MAJOR=1)
proteus_connect_fixture(schema 3 P_CONNECT_OTHER_SCHEMA=1)
proteus_connect_fixture(silent 3 P_CONNECT_SILENT=1)
proteus_connect_fixture(second 2 P_CONNECT_IDENTIFIER="proteus.test.second")
proteus_connect_fixture(consumer_1 1 P_CONNECT_CONSUMER=1)
proteus_connect_fixture(consumer_2 2 P_CONNECT_CONSUMER=1)
proteus_connect_fixture(consumer_newer 3 P_CONNECT_CONSUMER=1 P_CONNECT_MINOR_NEEDED=1)
proteus_connect_fixture(consumer_schema 3 P_CONNECT_CONSUMER=1 P_CONNECT_OTHER_SCHEMA=1)
proteus_connect_fixture(consumer_fail_load 3 P_CONNECT_CONSUMER=1 P_CONNECT_FAIL_LOAD=1)
proteus_connect_fixture(consumer_alone 3 P_CONNECT_CONSUMER=1 P_CONNECT_ALONE=1)
proteus_connect_fixture(consumer_optional 3 P_CONNECT_CONSUMER=1 P_CONNECT_PRESENCE=PROTEUS_OPTIONAL)
proteus_connect_fixture(consumer_optional_newer 3 P_CONNECT_CONSUMER=1 P_CONNECT_PRESENCE=PROTEUS_OPTIONAL P_CONNECT_MINOR_NEEDED=1)

add_test(NAME proteus_connect COMMAND proteus_connect_tests)

endif()
