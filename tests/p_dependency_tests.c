#include <elf.h>

#include <nexus.h>
#include <echo.h>

#include <proteus.h>

#include "./p_dependency_test_api.h"

#define P_DEPENDENCY_CHECK(condition)                                                                                                                \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

static uint_large p_dependency_tests_marks = 0U;

void p_dependency_tests_mark(void) {
  p_dependency_tests_marks++;
}

static void p_dependency_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

/* Summary: a loader that admits unsigned fixtures, to test dependencies alone. */
static PPluginLoader *p_dependency_loader_create(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_unauthenticated = TRUE;

  return proteus_plugin_loader_create(runtime, configuration);
}

/* Summary: allow what every Proteus plugin needs. */
static void p_dependency_base_allow(PPluginLoader *loader) {
  proteus_plugin_loader_dependency_allow(loader, "libc.so.6");
  proteus_plugin_loader_dependency_allow(loader, "libnexus.so");
  proteus_plugin_loader_dependency_allow(loader, "libecho.so");
}

static void p_dependency_load_refused_check(PPluginLoader *loader, const char *plugin_path, const char *named) {
  NexusPath   path   = nexus_filesystem_path_create(plugin_path);
  PPlugin    *plugin = NULL;
  NexusError *error;

  error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  P_DEPENDENCY_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_DISALLOWED_DEPENDENCY);
  P_DEPENDENCY_CHECK(nexus_strings_string_contains(error->message, named));
  P_DEPENDENCY_CHECK(plugin == NULL);
  P_DEPENDENCY_CHECK(p_dependency_tests_marks == 0U);
}

static void p_dependency_unlisted_refused(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_dependency_loader_create(runtime);

  p_dependency_base_allow(loader);

  p_dependency_load_refused_check(loader, P_DEPENDENCY_NEEDS_PATH, "libproteus_dependency_needed.so");

  proteus_plugin_loader_destroy(loader);
}

static void p_dependency_load_admitted_check(PPluginLoader *loader, const char *plugin_path) {
  NexusPath path   = nexus_filesystem_path_create(plugin_path);
  PPlugin  *plugin = NULL;

  p_dependency_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
  p_dependency_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
}

/* Summary: a filter library is loaded like a needed one, so it is listed too. */
static void p_dependency_auxiliary_refused(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_dependency_loader_create(runtime);

  p_dependency_base_allow(loader);
  proteus_plugin_loader_dependency_allow(loader, "libproteus_dependency_needed.so");

  p_dependency_load_refused_check(loader, P_DEPENDENCY_AUXILIARY_PATH, "p_dependency_filtee.so");

  proteus_plugin_loader_destroy(loader);
}

/*
Summary: a copy whose PT_DYNAMIC file offset points at a second table that names
no dependencies. The native loader goes by the virtual address, so it would
still load them.
*/
static void p_dependency_disguised_copy_write(const char *source_path, const char *target_path) {
  NexusPath        source = nexus_filesystem_path_create(source_path);
  NexusPath        target = nexus_filesystem_path_create(target_path);
  NexusFileHandle *file;
  void            *data;
  uint_large       size;
  uint_large       mapped_size;
  uint_large       written;
  uint_large       table_offset;
  byte            *copy;
  Elf64_Ehdr       header;
  Elf64_Phdr       segment;
  Elf64_Dyn        entry;
  uint_large       i;
  uint_large       j;

  p_dependency_error_check(nexus_filesystem_file_open(&source, NFM_READ_BINARY, &file));
  p_dependency_error_check(nexus_filesystem_file_size_get(file, &size));
  p_dependency_error_check(nexus_memory_map(file, size, NMP_READ, NMS_PRIVATE, &data, &mapped_size));

  table_offset = (size + 15U) & ~(uint_large)15U;
  copy         = (byte *)nexus_memory_allocate(table_offset + size);

  nexus_memory_bytes_clear(copy, table_offset + size);
  nexus_memory_bytes_copy(data, copy, size);

  p_dependency_error_check(nexus_memory_unmap(data, mapped_size));
  p_dependency_error_check(nexus_filesystem_file_close(file));

  nexus_memory_bytes_copy(copy, &header, NEXUS_SIZEOF(header));

  for (i = 0; i < header.e_phnum; i++) {
    byte *segment_data = copy + header.e_phoff + (i * header.e_phentsize);

    nexus_memory_bytes_copy(segment_data, &segment, NEXUS_SIZEOF(segment));

    if (segment.p_type != PT_DYNAMIC) {
      continue;
    }

    for (j = 0; j < segment.p_filesz / NEXUS_SIZEOF(entry); j++) {
      nexus_memory_bytes_copy(copy + segment.p_offset + (j * NEXUS_SIZEOF(entry)), &entry, NEXUS_SIZEOF(entry));

      if (entry.d_tag == DT_NEEDED || entry.d_tag == DT_AUXILIARY) {
        entry.d_tag = DT_DEBUG;
      }

      nexus_memory_bytes_copy(&entry, copy + table_offset + (j * NEXUS_SIZEOF(entry)), NEXUS_SIZEOF(entry));
    }

    segment.p_offset = table_offset;
    size             = table_offset + segment.p_filesz;
    nexus_memory_bytes_copy(&segment, segment_data, NEXUS_SIZEOF(segment));
  }

  p_dependency_error_check(nexus_filesystem_file_open(&target, NFM_WRITE_BINARY, &file));
  p_dependency_error_check(nexus_filesystem_file_write(file, copy, size, &written));
  p_dependency_error_check(nexus_filesystem_file_close(file));
  P_DEPENDENCY_CHECK(written == size);

  nexus_memory_deallocate(copy);
}

static void p_dependency_disguised_table_refused(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_dependency_loader_create(runtime);
  NexusPath      path   = nexus_filesystem_path_create(P_DEPENDENCY_DISGUISED_PATH);
  PPlugin       *plugin = NULL;
  NexusError    *error;

  p_dependency_disguised_copy_write(P_DEPENDENCY_AUXILIARY_PATH, P_DEPENDENCY_DISGUISED_PATH);
  p_dependency_base_allow(loader);

  error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  P_DEPENDENCY_CHECK(error->code == GLOBAL_NEXUS_ERROR_FORWARD);
  P_DEPENDENCY_CHECK(error->contained_error->code == GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY);
  P_DEPENDENCY_CHECK(plugin == NULL);
  P_DEPENDENCY_CHECK(p_dependency_tests_marks == 0U);

  proteus_plugin_loader_destroy(loader);
}

/* Summary: the same fixture does load, and leaves its marks, once allowed. */
static void p_dependency_listed_admitted(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_dependency_loader_create(runtime);

  p_dependency_base_allow(loader);
  proteus_plugin_loader_dependency_allow(loader, "libproteus_dependency_needed.so");
  proteus_plugin_loader_dependency_allow(loader, "libproteus_dependency_needed.so");

  p_dependency_load_admitted_check(loader, P_DEPENDENCY_NEEDS_PATH);

  P_DEPENDENCY_CHECK(p_dependency_tests_marks == 2U);

  proteus_plugin_loader_destroy(loader);
}

static void p_dependency_no_list_admits(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_dependency_loader_create(runtime);

  p_dependency_load_admitted_check(loader, P_DEPENDENCY_NEEDS_PATH);

  proteus_plugin_loader_destroy(loader);
}

/* The signed trust of pedantic_mode comes first, so the fixture is trusted by signer. */
static void p_dependency_pedantic_requires_list(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;
  byte                       seed[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE + 1U] = PROTEUS_TEST_SEED_TEXT;
  byte                       public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];

  nexus_memory_object_clear(configuration);
  configuration.pedantic_mode = TRUE;
  loader                      = proteus_plugin_loader_create(runtime, configuration);

  p_dependency_error_check(nexus_signature_ed25519_public_key_get(seed, public_key));
  proteus_plugin_loader_trusted_signer_add(loader, public_key, "proteus.test.dependency");

  p_dependency_load_refused_check(loader, P_DEPENDENCY_NEEDS_PATH, "pedantic_mode requires a list");

  proteus_plugin_loader_destroy(loader);
}

int main(void) {
  EchoRuntime    *echo;
  ProteusRuntime *runtime;

  p_dependency_error_check(echo_runtime_create(NULL, &echo));
  p_dependency_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  /* Refusals first: they expect that no fixture code has run yet. */
  p_dependency_unlisted_refused(runtime);
  p_dependency_auxiliary_refused(runtime);
  p_dependency_pedantic_requires_list(runtime);
  p_dependency_disguised_table_refused(runtime);
  p_dependency_listed_admitted(runtime);
  p_dependency_no_list_admits(runtime);

  proteus_runtime_destroy(runtime);
  p_dependency_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}
