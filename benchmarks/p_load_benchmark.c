/*
Summary: plugin load time by image size, split into the stages of a signed load.
Description:
  Each stage is run on its own, in the order the loader runs it, through the
  same functions. "load" times proteus_plugin_loader_plugin_load as a whole;
  "rest" is what the stages leave of it: metadata and symbol lookups, the load
  callback and allocations. "trusted hash" is the second pass over the image
  that a loader makes only when a hash is registered for the plugin, and is not
  part of "load". Columns are the fastest of the runs, the least disturbed by
  other work on the machine; "median" is the median of "load" and shows how
  much disturbance there was. The plugin file is in the page cache.
*/
#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "../src/p_internal.h"

#define P_BENCHMARK_ITERATIONS 31U
#define P_BENCHMARK_MIDDLE     (P_BENCHMARK_ITERATIONS / 2U)

typedef enum PBenchmarkStage {
  PBS_CAPTURE,
  PBS_HASH,
  PBS_VERIFY,
  PBS_NATIVE_LOAD,
  PBS_LOAD,
  PBS_TRUSTED_HASH,

  PBS_COUNT
} PBenchmarkStage;

static void p_benchmark_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

static int32 p_benchmark_sample_compare(const void *left, const void *right, void *user_data) {
  int64 a = *(const int64 *)left;
  int64 b = *(const int64 *)right;

  (void)user_data;

  return (a > b) - (a < b);
}

/* Summary: microseconds from start until now. */
static real64 p_benchmark_elapsed_get(NexusTime start) {
  return (real64)nexus_time_duration_between(start, nexus_time_get_monotonic()).nanoseconds / 1000.0;
}

static void p_benchmark_plugin_measure(ProteusRuntime *runtime, PPluginLoader *loader, const char *plugin_path) {
  int64            samples[PBS_COUNT][P_BENCHMARK_ITERATIONS];
  real64           best[PBS_COUNT];
  int64            load_median;
  NexusPath        path = nexus_filesystem_path_create(plugin_path);
  uint_large       iteration;
  uint_large       stage;
  uint64           image_size = 0;
  NexusDataArray   view;
  PDynamicLibrary *library;
  PPlugin         *plugin;
  NexusTime        start;

  /* Iteration 0 warms the page cache and the crypto backend; it is overwritten. */
  for (iteration = 0; iteration <= P_BENCHMARK_ITERATIONS; iteration++) {
    uint_large             sample = iteration == 0 ? 0 : iteration - 1U;
    const void            *library_data;
    const void            *metadata_data;
    const void            *signature_data;
    uint_large             metadata_size;
    uint_large             signature_size;
    ProteusPluginSignature record;
    boolean                valid;
    byte                   message[P_PLUGIN_SIGNATURE_MESSAGE_SIZE];
    byte                   digest[NEXUS_HASH_SHA256_SIZE];

    /* --- STAGES --- */

    start = nexus_time_get_monotonic();
    p_benchmark_error_check(proteus_dynamic_library_create(runtime, &path, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &library));
    samples[PBS_CAPTURE][sample] = (int64)(p_benchmark_elapsed_get(start) * 1000.0);

    p_dynamic_library_mapped_data_get(library, &library_data, &image_size);
    p_benchmark_error_check(proteus_dynamic_library_symbol_inspect(library, PROTEUS_PLUGIN_METADATA_SYMBOL, &metadata_data, &metadata_size));
    p_benchmark_error_check(proteus_dynamic_library_symbol_inspect(library, PROTEUS_PLUGIN_SIGNATURE_SYMBOL, &signature_data, &signature_size));
    nexus_memory_bytes_copy(signature_data, &record, NEXUS_SIZEOF(record));

    start = nexus_time_get_monotonic();
    p_benchmark_error_check(
        p_plugin_signature_message_get(library_data, image_size, metadata_data, metadata_size, signature_data, signature_size, message));
    samples[PBS_HASH][sample] = (int64)(p_benchmark_elapsed_get(start) * 1000.0);

    start = nexus_time_get_monotonic();
    p_benchmark_error_check(nexus_signature_ed25519_verify(record.public_key, message, sizeof(message), record.signature, &valid));
    samples[PBS_VERIFY][sample] = (int64)(p_benchmark_elapsed_get(start) * 1000.0);

    NEXUS_PROGRAM_PRECONDITION_ALWAYS(valid, "benchmark plugin signature must verify");

    start = nexus_time_get_monotonic();
    p_benchmark_error_check(nexus_hash_sha256(library_data, (uint_large)image_size, digest));
    samples[PBS_TRUSTED_HASH][sample] = (int64)(p_benchmark_elapsed_get(start) * 1000.0);

    start = nexus_time_get_monotonic();
    p_benchmark_error_check(proteus_dynamic_library_load(library));
    samples[PBS_NATIVE_LOAD][sample] = (int64)(p_benchmark_elapsed_get(start) * 1000.0);

    p_benchmark_error_check(proteus_dynamic_library_unload(library));
    p_benchmark_error_check(proteus_dynamic_library_destroy(library));

    /* --- WHOLE LOAD --- */

    start = nexus_time_get_monotonic();
    p_benchmark_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
    samples[PBS_LOAD][sample] = (int64)(p_benchmark_elapsed_get(start) * 1000.0);

    p_benchmark_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  }

  for (stage = 0; stage < PBS_COUNT; stage++) {
    view.data         = (byte *)samples[stage];
    view.element_size = NEXUS_SIZEOF(int64);
    view.capacity     = P_BENCHMARK_ITERATIONS;

    nexus_data_array_sort(&view, p_benchmark_sample_compare, NULL);

    best[stage] = (real64)samples[stage][0] / 1000.0;
  }

  load_median = samples[PBS_LOAD][P_BENCHMARK_MIDDLE];

  p_benchmark_error_check(nexus_stdio_stdout_write_formatted(
      "%10.3f %10.1f %10.1f %10.1f %10.1f %10.1f %10.1f %10.1f %13.1f\n", (real64)image_size / (1024.0 * 1024.0), best[PBS_CAPTURE], best[PBS_HASH],
      best[PBS_VERIFY], best[PBS_NATIVE_LOAD], best[PBS_LOAD] - best[PBS_CAPTURE] - best[PBS_HASH] - best[PBS_VERIFY] - best[PBS_NATIVE_LOAD],
      best[PBS_LOAD], (real64)load_median / 1000.0, best[PBS_TRUSTED_HASH]));
}

int main(void) {
  static const char *const plugin_paths[] = {P_BENCHMARK_PLUGIN_0_PATH, P_BENCHMARK_PLUGIN_1_PATH, P_BENCHMARK_PLUGIN_4_PATH,
                                             P_BENCHMARK_PLUGIN_16_PATH, P_BENCHMARK_PLUGIN_64_PATH};

  EchoRuntime               *echo;
  ProteusRuntime            *runtime;
  PPluginLoader             *loader;
  PPluginLoaderConfiguration configuration;
  byte                       seed[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE];
  byte                       public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];
  uint_large                 i;

  p_benchmark_error_check(echo_runtime_create(NULL, &echo));
  p_benchmark_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  /* Writing the per-load log lines is the host's cost, not the load's. */
  p_benchmark_error_check(echo_system_level_set(proteus_runtime_echo_system_get(runtime), ELL_ERROR, ESLP_OVERRIDE));

  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);

  nexus_memory_bytes_copy(PROTEUS_BENCHMARK_SEED_TEXT, seed, sizeof(seed));
  p_benchmark_error_check(nexus_signature_ed25519_public_key_get(seed, public_key));
  proteus_plugin_loader_trusted_signer_add(loader, public_key, "proteus.benchmark.load");

  p_benchmark_error_check(nexus_stdio_stdout_write_formatted("Signed plugin load, fastest of %u runs, microseconds\n"
                                                             "%10s %10s %10s %10s %10s %10s %10s %10s %13s\n",
                                                             (unsigned int)P_BENCHMARK_ITERATIONS, "image MiB", "capture", "hash", "verify", "native",
                                                             "rest", "load", "median", "trusted hash"));

  for (i = 0; i < NEXUS_SIZEOF(plugin_paths) / NEXUS_SIZEOF(plugin_paths[0]); i++) {
    p_benchmark_plugin_measure(runtime, loader, plugin_paths[i]);
    p_benchmark_error_check(nexus_stdio_stdout_flush());
  }

  proteus_plugin_loader_destroy(loader);
  proteus_runtime_destroy(runtime);
  p_benchmark_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}
