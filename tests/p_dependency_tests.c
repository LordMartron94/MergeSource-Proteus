#include <elf.h>

#include <nexus.h>
#include <echo.h>

#include <proteus.h>

#include "./p_dependency_test_api.h"
#include "./p_test_support.h"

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

/*
Summary: allow what every Proteus plugin needs.
*/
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

  error = proteus_plugin_loader_plugin_admit(loader, &path, &plugin);
  P_DEPENDENCY_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_DISALLOWED_DEPENDENCY);
  P_DEPENDENCY_CHECK(plugin == NULL);
  P_DEPENDENCY_CHECK(p_dependency_tests_marks == 0U);
}

static void p_dependency_unlisted_refused(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);

  p_dependency_base_allow(loader);

  p_dependency_load_refused_check(loader, P_DEPENDENCY_NEEDS_PATH, "libproteus_dependency_needed.so");

  proteus_plugin_loader_destroy(loader);
}

static void p_dependency_load_admitted_check(PPluginLoader *loader, const char *plugin_path) {
  NexusPath path   = nexus_filesystem_path_create(plugin_path);
  PPlugin  *plugin = NULL;

  p_test_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
}

/*
Summary: a filter library is loaded like a needed one, so it is listed too.
*/
static void p_dependency_auxiliary_refused(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);

  p_dependency_base_allow(loader);
  proteus_plugin_loader_dependency_allow(loader, "libproteus_dependency_needed.so");

  p_dependency_load_refused_check(loader, P_DEPENDENCY_AUXILIARY_PATH, "p_dependency_filtee.so");

  proteus_plugin_loader_destroy(loader);
}

/*
Summary: a copy whose PT_DYNAMIC offset names a table without dependencies.
Description:
  The native loader goes by the virtual address, so it would still load them.
*/
static void p_dependency_disguised_copy_write(const char *source_path, const char *target_path) {
  NexusPath  source = nexus_filesystem_path_create(source_path);
  NexusPath  target = nexus_filesystem_path_create(target_path);
  byte      *original;
  uint_large size;
  uint_large table_offset;
  byte      *copy;
  Elf64_Ehdr header;
  Elf64_Phdr segment;
  Elf64_Dyn  entry;
  uint_large i;
  uint_large j;

  p_test_error_check(nexus_filesystem_bytes_read_allocated(&source, &original, &size));

  table_offset = (size + 15U) & ~(uint_large)15U;
  copy         = (byte *)nexus_memory_allocate(table_offset + size);

  nexus_memory_bytes_clear(copy, table_offset + size);
  nexus_memory_bytes_copy(original, copy, size);
  nexus_memory_deallocate(original);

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

  p_test_error_check(nexus_filesystem_bytes_write(&target, copy, size));

  nexus_memory_deallocate(copy);
}

static void p_dependency_disguised_table_refused(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);
  NexusPath      path   = nexus_filesystem_path_create(P_DEPENDENCY_DISGUISED_PATH);
  PPlugin       *plugin = NULL;
  NexusError    *error;

  p_dependency_disguised_copy_write(P_DEPENDENCY_AUXILIARY_PATH, P_DEPENDENCY_DISGUISED_PATH);
  p_dependency_base_allow(loader);

  error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  P_DEPENDENCY_CHECK(error->code == GLOBAL_NEXUS_ERROR_FORWARD);
  P_DEPENDENCY_CHECK(error->contained_error->code == GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY);
  P_DEPENDENCY_CHECK(plugin == NULL);

  error = proteus_plugin_loader_plugin_admit(loader, &path, &plugin);
  P_DEPENDENCY_CHECK(error->code == GLOBAL_NEXUS_ERROR_FORWARD);
  P_DEPENDENCY_CHECK(error->contained_error->code == GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY);
  P_DEPENDENCY_CHECK(plugin == NULL);
  P_DEPENDENCY_CHECK(p_dependency_tests_marks == 0U);

  proteus_plugin_loader_destroy(loader);
}

/*
Where the bytes of a virtual address are in the file.
*/
static uint_large p_dependency_offset_get(const byte *image, const Elf64_Ehdr *header, uint_large address, uint_large *out_segment) {
  Elf64_Phdr segment;
  uint_large i;

  for (i = 0; i < header->e_phnum; i++) {
    nexus_memory_bytes_copy(image + header->e_phoff + (i * header->e_phentsize), &segment, NEXUS_SIZEOF(segment));

    if (segment.p_type == PT_LOAD && address >= segment.p_vaddr && address - segment.p_vaddr < segment.p_filesz) {
      *out_segment = i;

      return segment.p_offset + (address - segment.p_vaddr);
    }
  }

  NEXUS_PROGRAM_PANIC("the address is in no segment");
}

/*
Summary: a copy whose mapped names differ from those in the file.
Description:
  The file's string table names only the allowed libc, and an added PT_LOAD makes
  the native loader map the real names over it. The added segment's own bytes are
  far from the table, so the two overlap only as whole pages.
*/
static void p_dependency_overlaid_copy_write(const char *source_path, const char *target_path) {
  static const char *const hidden[2] = {"libproteus_dependency_needed.so", "p_dependency_filtee.so"};

  NexusPath  source = nexus_filesystem_path_create(source_path);
  NexusPath  target = nexus_filesystem_path_create(target_path);
  byte      *original;
  byte      *copy;
  uint_large size;
  uint_large page_offset;

  uint_large table_address = 0;
  uint_large table_size    = 0;
  uint_large table_offset;
  uint_large table_segment;
  uint_large spare_segment = 0; /* A program header the added segment may take. */

  uint_large i;
  uint_large j;

  Elf64_Ehdr header;
  Elf64_Phdr segment;
  Elf64_Phdr overlay;
  Elf64_Dyn  entry;

  p_test_error_check(nexus_filesystem_bytes_read_allocated(&source, &original, &size));
  nexus_memory_bytes_copy(original, &header, NEXUS_SIZEOF(header));

  for (i = 0; i < header.e_phnum; i++) {
    nexus_memory_bytes_copy(original + header.e_phoff + (i * header.e_phentsize), &segment, NEXUS_SIZEOF(segment));

    /* gcc links a PT_NOTE after the table's segment; clang may link none, and only unwinding misses the other. */
    if (segment.p_type == PT_NOTE || segment.p_type == PT_GNU_EH_FRAME) {
      spare_segment = i;
    }

    if (segment.p_type != PT_DYNAMIC) {
      continue;
    }

    for (j = 0; j < segment.p_filesz / NEXUS_SIZEOF(entry); j++) {
      nexus_memory_bytes_copy(original + segment.p_offset + (j * NEXUS_SIZEOF(entry)), &entry, NEXUS_SIZEOF(entry));

      if (entry.d_tag == DT_STRTAB) {
        table_address = entry.d_un.d_ptr;
      } else if (entry.d_tag == DT_STRSZ) {
        table_size = entry.d_un.d_val;
      }
    }
  }

  table_offset = p_dependency_offset_get(original, &header, table_address, &table_segment);
  /* The added segment starts in the last bytes of the page that the table is in. */
  P_DEPENDENCY_CHECK((table_address & 4095U) + table_size < 4080U);
  P_DEPENDENCY_CHECK(spare_segment > table_segment);

  P_DEPENDENCY_CHECK((table_offset & ~(uint_large)4095U) + 4096U <= size);

  page_offset = (size + 4095U) & ~(uint_large)4095U;
  copy        = (byte *)nexus_memory_allocate(page_offset + 4096U);

  nexus_memory_bytes_clear(copy, page_offset + 4096U);
  nexus_memory_bytes_copy(original, copy, size);
  nexus_memory_bytes_copy(original + (table_offset & ~(uint_large)4095U), copy + page_offset, 4096U);

  for (i = 0; i < 2U; i++) {
    uint_large length = nexus_strings_string_length_get(hidden[i]);

    for (j = 0; j + length < table_size; j++) {
      if (nexus_memory_bytes_equal(copy + table_offset + j, hidden[i], length + 1U)) {
        nexus_memory_bytes_clear(copy + table_offset + j, length);
        nexus_memory_bytes_copy("libc.so.6", copy + table_offset + j, NEXUS_SIZEOF("libc.so.6"));
        break;
      }
    }

    P_DEPENDENCY_CHECK(j + length < table_size);
  }

  /* The loader wants segments in address order: it goes right after the table's. */
  for (i = spare_segment; i > table_segment + 1U; i--) {
    nexus_memory_bytes_copy(original + header.e_phoff + ((i - 1U) * header.e_phentsize), copy + header.e_phoff + (i * header.e_phentsize),
                            header.e_phentsize);
  }

  nexus_memory_object_clear(overlay);
  overlay.p_type   = PT_LOAD;
  overlay.p_flags  = PF_R;
  overlay.p_offset = page_offset + 4080U;
  overlay.p_vaddr  = (table_address & ~(uint_large)4095U) + 4080U;
  overlay.p_paddr  = overlay.p_vaddr;
  overlay.p_filesz = 16U;
  overlay.p_memsz  = 16U;
  overlay.p_align  = 4096U;
  nexus_memory_bytes_copy(&overlay, copy + header.e_phoff + ((table_segment + 1U) * header.e_phentsize), NEXUS_SIZEOF(overlay));

  p_test_error_check(nexus_filesystem_bytes_write(&target, copy, page_offset + 4096U));

  nexus_memory_deallocate(copy);
  nexus_memory_deallocate(original);
}

/*
A list is only as good as the names read from the file: a layout whose segments
share a page is refused, because what is mapped there is not what was read.
*/
static void p_dependency_overlaid_table_refused(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);
  NexusPath      path   = nexus_filesystem_path_create(P_DEPENDENCY_DISGUISED_PATH);
  PPlugin       *plugin = NULL;
  NexusError    *error;

  p_dependency_overlaid_copy_write(P_DEPENDENCY_AUXILIARY_PATH, P_DEPENDENCY_DISGUISED_PATH);
  p_dependency_base_allow(loader);

  error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  P_DEPENDENCY_CHECK(p_dependency_tests_marks == 0U);
  P_DEPENDENCY_CHECK(error->code == GLOBAL_NEXUS_ERROR_FORWARD);
  P_DEPENDENCY_CHECK(error->contained_error->code == GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY);
  P_DEPENDENCY_CHECK(plugin == NULL);

  error = proteus_plugin_loader_plugin_admit(loader, &path, &plugin);
  P_DEPENDENCY_CHECK(error->code == GLOBAL_NEXUS_ERROR_FORWARD);
  P_DEPENDENCY_CHECK(error->contained_error->code == GLOBAL_PROTEUS_LIBRARY_INVALID_LIBRARY);
  P_DEPENDENCY_CHECK(plugin == NULL);

  proteus_plugin_loader_destroy(loader);
}

/*
Summary: the same fixture does load, and leaves its marks, once allowed.
*/
static void p_dependency_listed_admitted(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);

  p_dependency_base_allow(loader);
  proteus_plugin_loader_dependency_allow(loader, "libproteus_dependency_needed.so");
  proteus_plugin_loader_dependency_allow(loader, "libproteus_dependency_needed.so");

  p_dependency_load_admitted_check(loader, P_DEPENDENCY_NEEDS_PATH);

  P_DEPENDENCY_CHECK(p_dependency_tests_marks == 2U);

  proteus_plugin_loader_destroy(loader);
}

static void p_dependency_no_list_admits(ProteusRuntime *runtime) {
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);

  p_dependency_load_admitted_check(loader, P_DEPENDENCY_NEEDS_PATH);

  proteus_plugin_loader_destroy(loader);
}

/*
The signed trust of pedantic_mode comes first, so the fixture is trusted by signer.
*/
static void p_dependency_pedantic_requires_list(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;
  byte                       seed[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE + 1U] = PROTEUS_TEST_SEED_TEXT;
  byte                       public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];

  nexus_memory_object_clear(configuration);
  configuration.pedantic_mode = TRUE;
  loader                      = proteus_plugin_loader_create(runtime, configuration);

  p_test_error_check(nexus_signature_ed25519_public_key_get(seed, public_key));
  proteus_plugin_loader_trusted_signer_add(loader, public_key, "proteus.test.dependency");

  p_dependency_load_refused_check(loader, P_DEPENDENCY_NEEDS_PATH, "pedantic_mode requires a list");

  proteus_plugin_loader_destroy(loader);
}

int main(void) {
  EchoRuntime    *echo;
  ProteusRuntime *runtime;

  p_test_error_check(echo_runtime_create(NULL, &echo));
  p_test_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  /* Refusals first: they expect that no fixture code has run yet. */
  p_dependency_unlisted_refused(runtime);
  p_dependency_auxiliary_refused(runtime);
  p_dependency_pedantic_requires_list(runtime);
  p_dependency_disguised_table_refused(runtime);
  p_dependency_overlaid_table_refused(runtime);
  p_dependency_listed_admitted(runtime);
  p_dependency_no_list_admits(runtime);

  proteus_runtime_destroy(runtime);
  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}
