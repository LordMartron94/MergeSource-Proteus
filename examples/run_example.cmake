# Run by the tests. Copies the plugins into WORK, signs the copies with SEED and
# runs HOST with them and the public key; its output must match EXPECTED.
string(REPLACE "|" ";" PLUGINS "${PLUGINS}")
file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")

set(signed)
foreach(plugin IN LISTS PLUGINS)
    get_filename_component(name "${plugin}" NAME)
    file(COPY "${plugin}" DESTINATION "${WORK}")
    execute_process(COMMAND "${SIGN}" "${WORK}/${name}" "${SEED}" RESULT_VARIABLE result)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "signing ${name} failed: ${result}")
    endif()
    list(APPEND signed "${WORK}/${name}")
endforeach()

execute_process(COMMAND "${SIGN}" --public-key "${SEED}"
    OUTPUT_VARIABLE key OUTPUT_STRIP_TRAILING_WHITESPACE RESULT_VARIABLE result)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "reading the public key failed: ${result}")
endif()

execute_process(COMMAND "${HOST}" ${signed} "${key}"
    OUTPUT_VARIABLE output ERROR_VARIABLE errors RESULT_VARIABLE result)
message("${output}${errors}")
if(NOT result EQUAL 0)
    message(FATAL_ERROR "the example failed: ${result}")
endif()
if(NOT output MATCHES "${EXPECTED}")
    message(FATAL_ERROR "the output does not match: ${EXPECTED}")
endif()
