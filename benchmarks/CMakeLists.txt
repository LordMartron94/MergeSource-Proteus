# Plugin load time by image size. Not part of a default build:
#   cmake --build <release build> --target proteus_load_benchmark
#   <release build>/.../proteus_load_benchmark

# Public benchmark data, never a deployment credential.
set(PROTEUS_BENCHMARK_SEED_TEXT "0123456789abcdef0123456789abcdef")
set(PROTEUS_BENCHMARK_SEED "${CMAKE_CURRENT_BINARY_DIR}/benchmark-seed")
file(WRITE "${PROTEUS_BENCHMARK_SEED}" "${PROTEUS_BENCHMARK_SEED_TEXT}")
file(CHMOD "${PROTEUS_BENCHMARK_SEED}" PERMISSIONS OWNER_READ OWNER_WRITE)

add_executable(proteus_load_benchmark EXCLUDE_FROM_ALL p_load_benchmark.c)
target_link_libraries(proteus_load_benchmark PRIVATE MergeSource::Options Proteus::Proteus)
target_compile_definitions(proteus_load_benchmark PRIVATE
    PROTEUS_BENCHMARK_SEED_TEXT="${PROTEUS_BENCHMARK_SEED_TEXT}")

# Padding in MiB. Each size is one signed plugin.
foreach(size IN ITEMS 0 1 4 16 64)
    set(plugin proteus_load_benchmark_plugin_${size})

    add_library(${plugin} SHARED EXCLUDE_FROM_ALL p_load_benchmark_plugin.c)
    target_link_libraries(${plugin} PRIVATE MergeSource::Options Proteus::PluginAPI)
    set_target_properties(${plugin} PROPERTIES C_VISIBILITY_PRESET hidden)
    target_compile_definitions(${plugin} PRIVATE "P_BENCHMARK_PADDING_SIZE=(${size}U * 1024U * 1024U)")

    add_dependencies(${plugin} proteus_sign)
    add_custom_command(TARGET ${plugin} POST_BUILD
        COMMAND "$<TARGET_FILE:proteus_sign>" "$<TARGET_FILE:${plugin}>" "${PROTEUS_BENCHMARK_SEED}"
        VERBATIM)

    add_dependencies(proteus_load_benchmark ${plugin})
    target_compile_definitions(proteus_load_benchmark PRIVATE
        P_BENCHMARK_PLUGIN_${size}_PATH="$<TARGET_FILE:${plugin}>")
endforeach()
