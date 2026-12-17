function(proteus_plugin_seal target)
    if(TARGET proteus_seal)
        set(sealer "$<TARGET_FILE:proteus_seal>")
        add_dependencies(${target} proteus_seal)
    else()
        find_program(sealer NAMES proteus_seal REQUIRED)
    endif()

    add_custom_command(
        TARGET ${target}
        POST_BUILD
        COMMAND "${sealer}" "$<TARGET_FILE:${target}>"
        COMMENT "Sealing Proteus plugin ${target}"
        VERBATIM
    )
endfunction()