#include <nexus.h>
#include <echo.h>
#include <proteus.h>
#include <proteus_plugin_api.h>
#include "../src/p_internal.h"
#include "./p_toctouc_test_api.h"
#include <dlfcn.h>

#define P_TOCTOUC_CHECK(condition)                                                                                                                   \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

static int32             p_toctouc_markers[3][3];
static PToctoucOperation p_toctouc_fault;
static boolean           p_toctouc_barrier;
static boolean           p_toctouc_baseline;
static uint32            p_toctouc_load_count;
static char              p_toctouc_alias[64];

static void p_toctouc_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

static void p_toctouc_barrier_wait(void) {
  byte       marker = 'R';
  byte       response;
  uint_large written;
  boolean    ended;

  p_toctouc_error_check(nexus_platform_descriptor_write(1, &marker, 1, &written));
  P_TOCTOUC_CHECK(written == 1);
  p_toctouc_error_check(nexus_stdio_stdin_read_byte(&response, &ended));
  P_TOCTOUC_CHECK(!ended && response == 'C');
}

void proteus_toctouc_tests_mark(int32 phase, int32 identity) {
  P_TOCTOUC_CHECK(phase >= 0 && phase < 3 && identity > 0 && identity < 3);
  p_toctouc_markers[phase][identity]++;
}

int32 proteus_toctouc_tests_control(PToctoucOperation operation, const char *path) {
  if (operation == PTO_LOAD) {
    p_toctouc_load_count++;

    if (!p_toctouc_baseline) {
      uint_large i;
      const char prefix[] = "/proc/self/fd/";

      P_TOCTOUC_CHECK(path != NULL);
      P_TOCTOUC_CHECK(nexus_memory_bytes_equal(path, prefix, sizeof(prefix) - 1U));

      for (i = 0; i + 1U < sizeof(p_toctouc_alias) && path[i] != '\0'; i++) {
        p_toctouc_alias[i] = path[i];
      }

      P_TOCTOUC_CHECK(i + 1U < sizeof(p_toctouc_alias));
      p_toctouc_alias[i] = '\0';
    }

    if (p_toctouc_barrier) {
      p_toctouc_barrier = FALSE;
      p_toctouc_barrier_wait();
    }
  }

  if (p_toctouc_fault == operation) {
    p_toctouc_fault = (PToctoucOperation)0;

    return 1;
  }

  return 0;
}

static NexusError *p_toctouc_descriptor_count(const NexusPath *entry, void *data) {
  uint32 *count = (uint32 *)data;

  (void)entry;
  (*count)++;

  return NEXUS_PROGRAM_ERROR_SUCCESS();
}

int main(int argc, char **argv) {
  const char                *mode;
  NexusPath                  path;
  NexusPath                  reference;
  NexusPath                  descriptor_directory;
  EchoRuntime               *echo;
  ProteusRuntime            *runtime;
  PPluginLoader             *loader;
  PPluginLoaderConfiguration configuration;
  PPlugin                   *plugin  = NULL;
  PDynamicLibrary           *library = NULL;
  PDynamicLibrary           *trusted;
  const void                *metadata_data;
  const void                *signature_data;
  const void                *mapped_data;
  uint_large                 metadata_size;
  uint_large                 signature_size;
  uint64                     mapped_size;
  ProteusPluginMetadata      metadata;
  ProteusPluginSignature     signature;
  byte                       seed[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE + 1U] = PROTEUS_TEST_SEED_TEXT;
  byte                       public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];
  byte                       digest[NEXUS_HASH_SHA256_SIZE];
  uint32                     before = 0;
  uint32                     after  = 0;
  uint32                     i;
  NexusError                *error;
  boolean                    rejected;
  boolean                    low_level;

  P_TOCTOUC_CHECK(argc == 5);
  mode                 = argv[1];
  path                 = nexus_filesystem_path_create(argv[2]);
  reference            = nexus_filesystem_path_create(argv[3]);
  descriptor_directory = nexus_filesystem_path_create("/proc/self/fd");
  p_toctouc_baseline   = nexus_strings_string_equals(mode, "baseline-rename");
  p_toctouc_load_count = 0;
  p_toctouc_fault      = (PToctoucOperation)0;
  p_toctouc_barrier    = FALSE;
  nexus_memory_object_clear(p_toctouc_markers);
  nexus_memory_object_clear(configuration);
  p_toctouc_error_check(echo_runtime_create(NULL, &echo));
  p_toctouc_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  /* Trust comes from a fixed build reference, never from the candidate path. */
  p_toctouc_error_check(proteus_dynamic_library_create(runtime, &reference, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &trusted));
  p_toctouc_error_check(proteus_dynamic_library_symbol_inspect(trusted, PROTEUS_PLUGIN_METADATA_SYMBOL, &metadata_data, &metadata_size));
  p_toctouc_error_check(proteus_dynamic_library_symbol_inspect(trusted, PROTEUS_PLUGIN_SIGNATURE_SYMBOL, &signature_data, &signature_size));
  P_TOCTOUC_CHECK(metadata_size == sizeof(metadata) && signature_size == sizeof(signature));
  nexus_memory_bytes_copy(metadata_data, &metadata, sizeof(metadata));
  nexus_memory_bytes_copy(signature_data, &signature, sizeof(signature));
  p_toctouc_error_check(nexus_signature_ed25519_public_key_get(seed, public_key));
  P_TOCTOUC_CHECK(nexus_memory_bytes_equal(signature.public_key, public_key, sizeof(public_key)));
  p_dynamic_library_mapped_data_get(trusted, &mapped_data, &mapped_size);
  p_toctouc_error_check(nexus_hash_sha256(mapped_data, (uint_large)mapped_size, digest));
  p_toctouc_error_check(proteus_dynamic_library_destroy(trusted));
  P_TOCTOUC_CHECK(p_toctouc_markers[0][1] == 0 && p_toctouc_markers[0][2] == 0);
  configuration.strict_mode                          = TRUE;
  configuration.security_policy.require_trusted_hash = TRUE;
  configuration.security_policy.require_signature    = TRUE;
  loader                                             = proteus_plugin_loader_create(runtime, configuration);
  proteus_plugin_loader_trusted_hash_add(loader, digest, metadata.plugin_identifier, metadata.plugin_version);
  proteus_plugin_loader_trusted_signer_add(loader, public_key, metadata.plugin_identifier);
  p_toctouc_error_check(nexus_filesystem_directory_visit(&descriptor_directory, p_toctouc_descriptor_count, &before));

  if (nexus_strings_string_equals(mode, "signature")) {
    NexusFileHandle *file;
    byte             bad_signature = 1;
    uint64           offset;

    p_toctouc_error_check(proteus_dynamic_library_create(runtime, &path, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &library));
    p_dynamic_library_mapped_data_get(library, &mapped_data, &mapped_size);
    p_toctouc_error_check(proteus_dynamic_library_symbol_inspect(library, PROTEUS_PLUGIN_SIGNATURE_SYMBOL, &signature_data, &signature_size));
    offset = (uint64)((const byte *)signature_data - (const byte *)mapped_data) + NEXUS_OFFSETOF(ProteusPluginSignature, signature);
    p_toctouc_error_check(proteus_dynamic_library_destroy(library));
    library = NULL;
    p_toctouc_error_check(nexus_filesystem_file_open(&path, NFM_READ_BINARY_PLUS, &file));
    p_toctouc_error_check(nexus_filesystem_file_write_at(file, &bad_signature, 1, offset));
    p_toctouc_error_check(nexus_filesystem_file_close(file));
  }

  if (nexus_strings_string_equals(mode, "pinned-loader") || nexus_strings_string_equals(mode, "pinned-callback")) {
    error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

    if (nexus_strings_string_equals(mode, "pinned-loader")) {
      p_toctouc_error_check(error);
      p_toctouc_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
      P_TOCTOUC_CHECK(p_toctouc_markers[2][1] == 1);
    } else {
      P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && plugin == NULL);
    }

    /* The loader must be destroyable although the image stays resident. */
    proteus_plugin_loader_destroy(loader);
    proteus_runtime_destroy(runtime);
    p_toctouc_error_check(echo_runtime_close(echo));
    echo_runtime_destroy(echo);

    return 0;
  }

  if (nexus_strings_string_equals(mode, "noexec")) {
    p_toctouc_fault = PTO_MOUNT_QUERY;
    error           = proteus_plugin_loader_plugin_load(loader, &path, &plugin);
    P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && plugin == NULL);
    P_TOCTOUC_CHECK(p_toctouc_fault == 0 && p_toctouc_load_count == 0);
  } else if (nexus_strings_string_equals(mode, "noexec-allowed")) {
    proteus_plugin_loader_destroy(loader);
    configuration.security_policy.allow_noexec_source = TRUE;
    loader                                            = proteus_plugin_loader_create(runtime, configuration);
    proteus_plugin_loader_trusted_hash_add(loader, digest, metadata.plugin_identifier, metadata.plugin_version);
    proteus_plugin_loader_trusted_signer_add(loader, public_key, metadata.plugin_identifier);

    /* The fault stays armed because the mount is never queried. */
    p_toctouc_fault = PTO_MOUNT_QUERY;
    p_toctouc_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
    P_TOCTOUC_CHECK(p_toctouc_fault == PTO_MOUNT_QUERY);
    p_toctouc_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
    p_toctouc_fault = (PToctoucOperation)0;
  } else if (nexus_strings_string_equals(mode, "oversize")) {
    proteus_plugin_loader_destroy(loader);
    configuration.maximum_image_size = 1U;
    loader                           = proteus_plugin_loader_create(runtime, configuration);

    error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);
    P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && plugin == NULL);
    P_TOCTOUC_CHECK(p_toctouc_load_count == 0);
  } else if (nexus_strings_string_equals(mode, "alias")) {
    NexusPath        foreign_path = nexus_filesystem_path_create(argv[4]);
    NexusFileHandle *foreign[8];

    /* Leave a different image resident under the descriptor names that the
       next snapshot can receive, then release those descriptors. */
    for (i = 0; i < 8; i++) {
      char alias[sizeof(p_toctouc_alias)];

      p_toctouc_error_check(nexus_filesystem_file_open(&foreign_path, NFM_READ_BINARY, &foreign[i]));
      (void)stbsp_snprintf(alias, (int)sizeof(alias), "/proc/self/fd/%d", (int)nexus_filesystem_file_descriptor_get(foreign[i]));
      P_TOCTOUC_CHECK(dlopen(alias, RTLD_NOW | RTLD_LOCAL) != NULL);
    }

    for (i = 0; i < 8; i++) {
      p_toctouc_error_check(nexus_filesystem_file_close(foreign[i]));
    }

    error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);
    P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && plugin == NULL);
    P_TOCTOUC_CHECK(p_toctouc_markers[1][1] == 0 && p_toctouc_markers[1][2] == 0);
  } else if (nexus_strings_string_equals(mode, "measure") || nexus_strings_string_equals(mode, "measure-large")) {
    int64  elapsed[32][3];
    uint64 bytes = 0;

    for (i = 0; i < 36; i++) {
      NexusTime start = nexus_time_get_monotonic();
      NexusTime captured;
      NexusTime loaded;
      NexusTime finished;

      p_toctouc_error_check(proteus_dynamic_library_create(runtime, &path, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &library));
      captured = nexus_time_get_monotonic();
      p_dynamic_library_mapped_data_get(library, &mapped_data, &bytes);
      p_toctouc_error_check(proteus_dynamic_library_load(library));
      loaded = nexus_time_get_monotonic();
      p_toctouc_error_check(proteus_dynamic_library_destroy(library));
      finished = nexus_time_get_monotonic();

      if (i >= 4) {
        elapsed[i - 4U][0] = nexus_time_duration_between(start, captured).nanoseconds;
        elapsed[i - 4U][1] = nexus_time_duration_between(captured, loaded).nanoseconds;
        elapsed[i - 4U][2] = nexus_time_duration_between(loaded, finished).nanoseconds;
      }
    }

    P_TOCTOUC_CHECK(p_toctouc_markers[0][1] == 36);
    p_toctouc_error_check(nexus_stdio_stdout_write_formatted("bytes=%llu warmup=4 samples=32 clock=monotonic units=ns\n", (unsigned long long)bytes));

    for (i = 0; i < 32; i++) {
      p_toctouc_error_check(
          nexus_stdio_stdout_write_formatted("%u,%lld,%lld,%lld\n", i, (long long)elapsed[i][0], (long long)elapsed[i][1], (long long)elapsed[i][2]));
    }
  } else if (nexus_strings_string_equals(mode, "cache")) {
    char    first_alias[sizeof(p_toctouc_alias)];
    boolean reused = FALSE;

    nexus_memory_object_clear(first_alias);

    for (i = 0; i < 32; i++) {
      NexusPath selected = nexus_filesystem_path_create(i % 2U == 0U ? argv[3] : argv[4]);
      int32     expected = i % 2U == 0U ? 1 : 2;
      int32     previous = p_toctouc_markers[0][expected];

      p_toctouc_error_check(proteus_dynamic_library_create(runtime, &selected, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &library));
      p_toctouc_error_check(proteus_dynamic_library_load(library));
      P_TOCTOUC_CHECK(p_toctouc_markers[0][expected] == previous + 1);

      if (i == 0U) {
        nexus_memory_bytes_copy(p_toctouc_alias, first_alias, sizeof(first_alias));
      } else if (nexus_strings_string_equals(first_alias, p_toctouc_alias)) {
        reused = TRUE;
      }

      p_toctouc_error_check(proteus_dynamic_library_destroy(library));
    }

    P_TOCTOUC_CHECK(reused);
    P_TOCTOUC_CHECK(p_toctouc_markers[0][1] == 16 && p_toctouc_markers[0][2] == 16);
  } else {
    low_level = nexus_strings_string_equals(mode, "split") || nexus_strings_string_equals(mode, "close") ||
                nexus_strings_string_equals(mode, "probe") || nexus_strings_string_equals(mode, "unmap") ||
                nexus_strings_string_equals(mode, "file-close") || nexus_strings_string_equals(mode, "pinned") ||
                nexus_strings_string_equals(mode, "inspection") || nexus_strings_string_equals(mode, "map");

    if (low_level) {
      if (nexus_strings_string_equals(mode, "map")) {
        p_toctouc_fault = PTO_MAP;
      }

      error = proteus_dynamic_library_create(runtime, &path, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &library);

      if (nexus_strings_string_equals(mode, "map")) {
        P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && library == NULL);
      } else {
        p_toctouc_error_check(error);

        if (nexus_strings_string_equals(mode, "split")) {
          p_toctouc_barrier_wait();
        }

        p_toctouc_error_check(proteus_dynamic_library_symbol_inspect(library, PROTEUS_PLUGIN_METADATA_SYMBOL, &metadata_data, &metadata_size));
        P_TOCTOUC_CHECK(nexus_memory_bytes_equal(metadata_data, &metadata, sizeof(metadata)));

        if (nexus_strings_string_equals(mode, "inspection")) {
          PDynamicLibraryPlatformData *platform;

          p_dynamic_library_mapped_data_get(library, &mapped_data, &mapped_size);
          p_toctouc_error_check(p_dynamic_library_platform_initialize(&path, (const byte *)mapped_data, mapped_size, NULL, &platform));
          error = p_dynamic_library_platform_load(platform);
          P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS);
          P_TOCTOUC_CHECK(p_toctouc_load_count == 0);
          p_dynamic_library_platform_deinitialize(platform);
        } else {
          p_toctouc_error_check(proteus_dynamic_library_load(library));
          P_TOCTOUC_CHECK(p_toctouc_markers[0][1] == 1 && p_toctouc_markers[0][2] == 0);
        }

        if (nexus_strings_string_equals(mode, "pinned")) {
          PDynamicLibrary *other;
          NexusPath        other_path = nexus_filesystem_path_create(argv[4]);
          uint32           retained   = 0;
          uint32           retries    = 0;

          error = proteus_dynamic_library_unload(library);
          P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS);
          p_toctouc_error_check(nexus_filesystem_directory_visit(&descriptor_directory, p_toctouc_descriptor_count, &retained));
          P_TOCTOUC_CHECK(retained == before + 1U);

          for (i = 0; i < 100; i++) {
            error = proteus_dynamic_library_destroy(library);
            P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS);
          }

          p_toctouc_error_check(nexus_filesystem_directory_visit(&descriptor_directory, p_toctouc_descriptor_count, &retries));
          P_TOCTOUC_CHECK(retries == retained);
          p_toctouc_error_check(proteus_dynamic_library_create(runtime, &other_path, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &other));
          p_toctouc_error_check(proteus_dynamic_library_load(other));
          P_TOCTOUC_CHECK(p_toctouc_markers[0][1] == 1 && p_toctouc_markers[0][2] == 1);
          p_toctouc_error_check(proteus_dynamic_library_destroy(other));

          /* A NODELETE owner is intentionally retained until process exit. */
          return 0;
        }

        if (nexus_strings_string_equals(mode, "close") || nexus_strings_string_equals(mode, "probe")) {
          p_toctouc_fault = nexus_strings_string_equals(mode, "close") ? PTO_CLOSE : PTO_PROBE;
          error           = proteus_dynamic_library_unload(library);
          P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && p_toctouc_fault == 0);
          p_toctouc_error_check(proteus_dynamic_library_unload(library));
        }

        if (nexus_strings_string_equals(mode, "unmap") || nexus_strings_string_equals(mode, "file-close")) {
          p_toctouc_fault = nexus_strings_string_equals(mode, "unmap") ? PTO_UNMAP : PTO_FILE_CLOSE;
          error           = proteus_dynamic_library_destroy(library);
          P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && p_toctouc_fault == 0);
          error = proteus_dynamic_library_load(library);
          P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS);
        }

        p_toctouc_error_check(proteus_dynamic_library_destroy(library));
      }
    } else {
      rejected          = nexus_strings_string_equals(mode, "reject") || nexus_strings_string_equals(mode, "invalid") ||
                          nexus_strings_string_equals(mode, "signature") || nexus_strings_string_equals(mode, "load") ||
                          nexus_strings_string_equals(mode, "origin") || nexus_strings_string_equals(mode, "callback") ||
                          nexus_strings_string_equals(mode, "callback-close");
      p_toctouc_barrier = nexus_strings_string_equals(mode, "rename") || nexus_strings_string_equals(mode, "symlink") ||
                          nexus_strings_string_equals(mode, "overwrite") || nexus_strings_string_equals(mode, "hardlink") ||
                          nexus_strings_string_equals(mode, "truncate") || nexus_strings_string_equals(mode, "grow") ||
                          nexus_strings_string_equals(mode, "remove") || p_toctouc_baseline;

      if (nexus_strings_string_equals(mode, "load")) {
        p_toctouc_fault = PTO_LOAD;
      } else if (nexus_strings_string_equals(mode, "callback-close")) {
        p_toctouc_fault = PTO_CLOSE;
      }

      error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

      if (rejected) {
        P_TOCTOUC_CHECK(error->code != GLOBAL_NEXUS_ERROR_SUCCESS && plugin == NULL);
        P_TOCTOUC_CHECK(p_toctouc_markers[0][2] == 0);

        if (nexus_strings_string_equals(mode, "callback") || nexus_strings_string_equals(mode, "callback-close")) {
          P_TOCTOUC_CHECK(p_toctouc_markers[0][1] == 1 && p_toctouc_markers[1][1] == 1);
        } else {
          P_TOCTOUC_CHECK(p_toctouc_markers[0][1] == 0);
        }
      } else {
        int32                 identity = p_toctouc_baseline ? 2 : 1;
        ProteusPluginMetadata admitted;

        p_toctouc_error_check(error);
        admitted = proteus_plugin_loader_plugin_metadata_get(loader, plugin);
        P_TOCTOUC_CHECK(nexus_memory_bytes_equal(&admitted, &metadata, sizeof(metadata)));
        P_TOCTOUC_CHECK(p_toctouc_markers[0][identity] == 1 && p_toctouc_markers[1][identity] == 1);
        P_TOCTOUC_CHECK(p_toctouc_markers[0][3 - identity] == 0);
        p_toctouc_error_check(proteus_plugin_loader_plugin_unload(loader, plugin));
        P_TOCTOUC_CHECK(p_toctouc_markers[2][identity] == 1);
        p_toctouc_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
      }
    }
  }

  proteus_plugin_loader_destroy(loader);
  p_toctouc_error_check(nexus_filesystem_directory_visit(&descriptor_directory, p_toctouc_descriptor_count, &after));
  P_TOCTOUC_CHECK(after == before);
  proteus_runtime_destroy(runtime);
  p_toctouc_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}
