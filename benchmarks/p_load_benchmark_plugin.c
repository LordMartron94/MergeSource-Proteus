#include <nexus.h>
#include <proteus_plugin_api.h>

/* File-backed bytes that the native loader maps but never reads, so that the
   image grows without adding code, relocations or constructors. */
#if P_BENCHMARK_PADDING_SIZE > 0
PROTEUS_PLUGIN_EXPORT const byte proteus_benchmark_padding[P_BENCHMARK_PADDING_SIZE] = {1U}; /* NOLINT(misc-use-internal-linkage) */
#endif

static NexusError *p_benchmark_plugin_load(void **out_user_data) {
  *out_user_data = NULL;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

static NexusError *p_benchmark_plugin_unload(void *user_data) {
  (void)user_data;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

PROTEUS_PLUGIN_DEFINE("Load benchmark", "proteus.benchmark.load", NEXUS_VERSION_PACK(0, 1, 0, 0), p_benchmark_plugin_load, p_benchmark_plugin_unload);
