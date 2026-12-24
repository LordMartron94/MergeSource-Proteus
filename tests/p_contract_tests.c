#include <elf.h>

#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "./p_contract_interfaces.h"
#include "./p_test_support.h"

#define P_CONTRACT_CHECK(condition)                                                                                                                  \
  do {                                                                                                                                               \
    if (!(condition)) {                                                                                                                              \
      NEXUS_PROGRAM_PANIC("test failed: %s", #condition);                                                                                            \
    }                                                                                                                                                \
  } while (0)

static uint32 p_contract_constructed = 0U;

typedef struct PContractHost {
  uint32 written;
  char   last[64];
} PContractHost;

void p_contract_tests_mark(void) {
  p_contract_constructed++;
}

static void p_contract_write(void *context, int32 level, const char *text) {
  PContractHost *host = (PContractHost *)context;

  (void)level;
  host->written++;
  nexus_memory_bytes_clear(host->last, NEXUS_SIZEOF(host->last));
  nexus_memory_bytes_copy(text, host->last, nexus_strings_string_length_get(text));
}

/*
One entry of each shape a wrapper has to handle.
*/
typedef struct PTestPair {
  int32 first;
  int32 second;
} PTestPair;

#define P_TEST_WRAPPED_FUNCTIONS(F, I)                                                                                                               \
  F(I, void, reset)                                                                                                                                  \
  F(I, void, put, int32, value)                                                                                                                      \
  F(I, int32, get)                                                                                                                                   \
  F(I, void *, self)                                                                                                                                 \
  F(I, const char *, text, const char *, from)                                                                                                       \
  F(I, PTestPair, pair, int32, first, int32, second)                                                                                                 \
  F(I, int32, sum, int32, one, int32, two, int32, three, int32, four, int32, five, int32, six, int32, seven, int32, eight)
#define P_TEST_WRAPPED_TYPES(STRUCT, OPAQUE) OPAQUE(PTestPair)
PROTEUS_INTERFACE_DEFINE(PTestWrapped, "test.wrapped", 1, 0, P_TEST_WRAPPED_FUNCTIONS, P_TEST_WRAPPED_TYPES)

static void p_wrapped_reset(void *context) {
  *(int32 *)context = 0;
}

static void p_wrapped_put(void *context, int32 value) {
  *(int32 *)context = value;
}

static int32 p_wrapped_get(void *context) {
  return *(const int32 *)context;
}

static void *p_wrapped_self(void *context) {
  return context;
}

static const char *p_wrapped_text(void *context, const char *from) {
  (void)context;

  return from + 1;
}

static PTestPair p_wrapped_pair(void *context, int32 first, int32 second) {
  PTestPair pair;

  (void)context;
  pair.first  = first;
  pair.second = second;

  return pair;
}

static int32 p_wrapped_sum(void *context, int32 one, int32 two, int32 three, int32 four, int32 five, int32 six, int32 seven, int32 eight) {
  int32 weighted = one + (2 * two) + (3 * three) + (4 * four) + (5 * five) + (6 * six) + (7 * seven) + (8 * eight);

  return *(const int32 *)context + weighted;
}

/*
Each wrapper passes the table's context and its arguments, in order, and hands
back the result.
*/
static void p_contract_wrappers(void) {
  int32        value = 7;
  PTestWrapped table = {NULL, p_wrapped_reset, p_wrapped_put, p_wrapped_get, p_wrapped_self, p_wrapped_text, p_wrapped_pair, p_wrapped_sum};
  const char  *word  = "word";
  PTestPair    pair;

  table.context = &value;

  PTestWrapped_reset(&table);
  P_CONTRACT_CHECK(value == 0);
  PTestWrapped_put(&table, 3);
  P_CONTRACT_CHECK(PTestWrapped_get(&table) == 3);
  P_CONTRACT_CHECK(PTestWrapped_self(&table) == &value);
  P_CONTRACT_CHECK(PTestWrapped_text(&table, word) == word + 1);
  pair = PTestWrapped_pair(&table, 4, 5);
  P_CONTRACT_CHECK(pair.first == 4 && pair.second == 5);
  P_CONTRACT_CHECK(PTestWrapped_sum(&table, 1, 1, 1, 1, 1, 1, 1, 1) == 39);
}

static void p_contract_call_each_other(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PTestGreeter   greeter;
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);
  PPlugin       *plugin;
  NexusPath      path = nexus_filesystem_path_create(P_CONTRACT_PLUGIN_PATH);

  log.context = &host;
  PROTEUS_PROVIDE(loader, PTestLog, &log);
  PROTEUS_REQUIRE(loader, PTestGreeter, NULL, PROTEUS_REQUIRED);

  /* The plugin was built against this header, 1.1. */
  p_test_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));

  P_CONTRACT_CHECK(greeter.greet(greeter.context, "world") == 5);
  P_CONTRACT_CHECK(host.written == 1U);
  P_CONTRACT_CHECK(nexus_strings_string_equals(host.last, "world"));

  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  P_CONTRACT_CHECK(greeter.greet == NULL && greeter.imports_get == NULL && greeter.context == NULL);

  proteus_plugin_loader_destroy(loader);
}

/*
A host that provides the log and expects the greeter, optionally or not.
*/
static PPluginLoader *p_contract_host_create(ProteusRuntime *runtime, const PTestLog *log) {
  PPluginLoader *loader = p_test_unauthenticated_loader_create(runtime);

  PROTEUS_PROVIDE(loader, PTestLog, log);
  PROTEUS_REQUIRE(loader, PTestGreeter, NULL, PROTEUS_REQUIRED);

  return loader;
}

/*
The load and the admission are refused with the code, and no code of the plugin
has run.
*/
static void p_contract_refusal_check(PPluginLoader *loader, const char *plugin_path, NexusErrorCode code) {
  PPlugin    *plugin      = NULL;
  NexusPath   path        = nexus_filesystem_path_create(plugin_path);
  uint32      constructed = p_contract_constructed;
  NexusError *error       = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  P_CONTRACT_CHECK(error->code == code);
  P_CONTRACT_CHECK(plugin == NULL);

  error = proteus_plugin_loader_plugin_admit(loader, &path, &plugin);

  P_CONTRACT_CHECK(error->code == code);
  P_CONTRACT_CHECK(plugin == NULL);
  P_CONTRACT_CHECK(p_contract_constructed == constructed);
}

static PPlugin *p_contract_load(PPluginLoader *loader, const char *plugin_path) {
  PPlugin  *plugin;
  NexusPath path        = nexus_filesystem_path_create(plugin_path);
  uint32    constructed = p_contract_constructed;

  p_test_error_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin));
  /* The mark that the refusals rely on does move when the plugin runs. */
  P_CONTRACT_CHECK(p_contract_constructed == constructed + 1U);

  return plugin;
}

/*
A required interface the host never declared is admitted, and refused at start
before any code of the plugin has run.
*/
static void p_contract_undeclared_check(PPluginLoader *loader, const char *plugin_path) {
  PPlugin    *plugin      = NULL;
  NexusPath   path        = nexus_filesystem_path_create(plugin_path);
  uint32      constructed = p_contract_constructed;
  NexusError *error       = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  P_CONTRACT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE && plugin == NULL);

  p_test_error_check(proteus_plugin_loader_plugin_admit(loader, &path, &plugin));
  error = proteus_plugin_loader_plugin_start(loader, plugin);

  P_CONTRACT_CHECK(error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  P_CONTRACT_CHECK(p_contract_constructed == constructed);
}

static void p_contract_refusals(ProteusRuntime *runtime) {
  PContractHost            host      = {0};
  PTestLog                 log       = {NULL, p_contract_write};
  ProteusVersionConstraint exact_old = PROTEUS_VERSION_EXACT(PROTEUS_VERSION(1, 0, 0));
  PPluginLoader           *loader;

  log.context = &host;

  /* The plugin requires something the host does not offer. */
  loader = p_contract_host_create(runtime, &log);
  p_contract_undeclared_check(loader, P_CONTRACT_NEEDS_CLOCK_PATH);
  /* Expecting it of plugins declares it, so admission refuses it too. */
  PROTEUS_REQUIRE(loader, PTestClock, NULL, PROTEUS_OPTIONAL);
  p_contract_refusal_check(loader, P_CONTRACT_NEEDS_CLOCK_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  p_contract_refusal_check(loader, P_CONTRACT_LOG_MAJOR_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  p_contract_refusal_check(loader, P_CONTRACT_BAD_CONSTRAINT_PATH, GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT);
  /* The host requires greeter 1.1; this plugin has 1.0. */
  p_contract_refusal_check(loader, P_CONTRACT_OLDER_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  /* The host's own constraint replaces the default. */
  PROTEUS_REQUIRE(loader, PTestGreeter, &exact_old, PROTEUS_REQUIRED);
  p_contract_refusal_check(loader, P_CONTRACT_PLUGIN_PATH, GLOBAL_PROTEUS_LIBRARY_INCOMPATIBLE_INTERFACE);
  proteus_plugin_loader_destroy(loader);

  /* The host requires something the plugin does not provide. */
  loader = p_contract_host_create(runtime, &log);
  PROTEUS_REQUIRE(loader, PTestClock, NULL, PROTEUS_REQUIRED);
  p_contract_refusal_check(loader, P_CONTRACT_PLUGIN_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  proteus_plugin_loader_destroy(loader);

  /* A host that offers nothing. */
  loader = p_test_unauthenticated_loader_create(runtime);
  p_contract_undeclared_check(loader, P_CONTRACT_PLUGIN_PATH);
  proteus_plugin_loader_destroy(loader);
}

static void p_contract_optional(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PTestGreeter   greeter;
  PTestClock     clock;
  PPluginLoader *loader;
  PPlugin       *plugin;

  log.context = &host;
  loader      = p_contract_host_create(runtime, &log);
  PROTEUS_REQUIRE(loader, PTestClock, NULL, PROTEUS_OPTIONAL);
  plugin = p_contract_load(loader, P_CONTRACT_WANTS_CLOCK_PATH);
  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));

  /* The plugin's import of the absent clock is zeroed. */
  P_CONTRACT_CHECK(greeter.imports_get(greeter.context) == P_TEST_LOG_WRITE_PRESENT);

  /* So is the host's table for the clock the plugin does not provide. */
  nexus_memory_bytes_set(&clock, NEXUS_SIZEOF(clock), 0xA5);
  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestClock, &clock));
  P_CONTRACT_CHECK(clock.context == NULL && clock.now == NULL);

  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);
}

static void p_contract_unknown_functions(ProteusRuntime *runtime) {
  PContractHost            host  = {0};
  PTestLog                 log   = {NULL, p_contract_write};
  ProteusVersionConstraint first = PROTEUS_VERSION_COMPATIBLE(PROTEUS_VERSION(1, 0, 0));
  PTestGreeter             greeter;
  PPluginLoader           *loader;
  PPlugin                 *plugin;

  log.context = &host;

  /* A newer plugin: the host has no flush to give and never sees extra. */
  loader = p_contract_host_create(runtime, &log);
  plugin = p_contract_load(loader, P_CONTRACT_NEWER_PATH);
  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));
  P_CONTRACT_CHECK(greeter.imports_get(greeter.context) == P_TEST_LOG_WRITE_PRESENT);
  P_CONTRACT_CHECK(greeter.greet(greeter.context, "new") == 3);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);

  /* An older plugin: what it lacks is NULL for the host. */
  loader = p_contract_host_create(runtime, &log);
  PROTEUS_REQUIRE(loader, PTestGreeter, &first, PROTEUS_REQUIRED);
  plugin = p_contract_load(loader, P_CONTRACT_OLDER_PATH);
  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &greeter));
  P_CONTRACT_CHECK(greeter.greet(greeter.context, "old") == 3);
  P_CONTRACT_CHECK(greeter.imports_get == NULL);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);
}

typedef struct PContractGuardedGreeter {
  PTestGreeter table;
  void        *after[2];
} PContractGuardedGreeter;

/*
A table is copied no further than the functions both sides know.
*/
static void p_contract_common_functions(ProteusRuntime *runtime) {
  PContractHost               host = {0};
  PTestLog                    log  = {NULL, p_contract_write};
  ProteusInterfaceDeclaration longer;
  PPluginLoader              *loader;
  PPlugin                    *plugin;
  void                       *wide_log[4];
  PContractGuardedGreeter     guarded;

  log.context = &host;

  /* The plugin's export is longer than the host's table. */
  loader = p_contract_host_create(runtime, &log);
  plugin = p_contract_load(loader, P_CONTRACT_NEWER_PATH);
  nexus_memory_object_clear(guarded);
  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &guarded.table));
  P_CONTRACT_CHECK(guarded.after[0] == NULL && guarded.after[1] == NULL);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);

  /*
  The host's log is longer than the older plugin's import of it: a later minor
  version, built without schemas. The fixture checks what follows its import.
  */
  longer                = proteus_interface_PTestLog.declaration;
  longer.record_size    = (uint32)NEXUS_SIZEOF(longer);
  longer.function_count = 3U;
  wide_log[0]           = log.context;
  nexus_memory_bytes_copy((const void *)&log.write, (void *)&wide_log[1], NEXUS_SIZEOF(log.write));
  wide_log[2] = &host;
  wide_log[3] = &host;

  loader = p_test_unauthenticated_loader_create(runtime);
  proteus_plugin_loader_interface_provide(loader, &longer, (const void *)wide_log);
  PROTEUS_REQUIRE(loader, PTestGreeter, NULL, PROTEUS_OPTIONAL);
  plugin = p_contract_load(loader, P_CONTRACT_OLDER_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);
}

static void p_contract_bound_tables(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PTestGreeter   first;
  PTestGreeter   second;
  PPluginLoader *loader;
  PPlugin       *plugin;
  PPlugin       *other;

  log.context = &host;
  loader      = p_contract_host_create(runtime, &log);
  plugin      = p_contract_load(loader, P_CONTRACT_PLUGIN_PATH);
  other       = p_contract_load(loader, P_CONTRACT_NEWER_PATH);

  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &first));
  p_test_error_check(PROTEUS_BIND(loader, plugin, PTestGreeter, &second));
  /* Bound again to another plugin, a table follows that one. */
  p_test_error_check(PROTEUS_BIND(loader, other, PTestGreeter, &second));

  p_test_error_check(proteus_plugin_loader_plugin_unload(loader, plugin));
  P_CONTRACT_CHECK(first.greet == NULL && first.imports_get == NULL);
  P_CONTRACT_CHECK(second.greet(second.context, "kept") == 4);

  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, other));
  P_CONTRACT_CHECK(second.greet == NULL);

  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);
}

/*
A host that offers the log and the shapes, and expects the greeter.
*/
static PPluginLoader *p_contract_shapes_host_create(ProteusRuntime *runtime, const PTestLog *log) {
  PTestShapes    shapes = {NULL, NULL, NULL};
  PPluginLoader *loader = p_contract_host_create(runtime, log);

  PROTEUS_PROVIDE(loader, PTestShapes, &shapes);

  return loader;
}

static void p_contract_schema_refusals(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PPluginLoader *loader;
  PPlugin       *plugin;

  log.context = &host;
  loader      = p_contract_shapes_host_create(runtime, &log);

  plugin = p_contract_load(loader, P_CONTRACT_SHAPES_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));

  /* Whitespace in a spelling says nothing. */
  plugin = p_contract_load(loader, P_CONTRACT_SPACING_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));

  p_contract_refusal_check(loader, P_CONTRACT_PARAMETER_TYPE_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  p_contract_refusal_check(loader, P_CONTRACT_RETURN_TYPE_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  p_contract_refusal_check(loader, P_CONTRACT_PARAMETER_COUNT_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  p_contract_refusal_check(loader, P_CONTRACT_SCALAR_SIZE_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  p_contract_refusal_check(loader, P_CONTRACT_FUNCTION_NAME_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  /* A listed struct is compared field by field. */
  p_contract_refusal_check(loader, P_CONTRACT_FIELD_ORDER_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  p_contract_refusal_check(loader, P_CONTRACT_FIELD_TYPE_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);
  /* Turning function schemas off leaves the struct layouts. */
  p_contract_refusal_check(loader, P_CONTRACT_NO_SCHEMA_FIELD_ORDER_PATH, GLOBAL_PROTEUS_LIBRARY_SCHEMA_MISMATCH);

  proteus_plugin_loader_destroy(loader);
}

/*
Trusts the signed fixtures and lists what they link against.
*/
static PPluginLoader *p_contract_pedantic_host_create(ProteusRuntime *runtime, const PTestLog *log) {
  PPluginLoaderConfiguration configuration;
  PTestShapes                shapes                                              = {NULL, NULL, NULL};
  byte                       seed[NEXUS_SIGNATURE_ED25519_PRIVATE_KEY_SIZE + 1U] = PROTEUS_TEST_SEED_TEXT;
  byte                       public_key[NEXUS_SIGNATURE_ED25519_PUBLIC_KEY_SIZE];
  PPluginLoader             *loader;

  nexus_memory_object_clear(configuration);
  configuration.pedantic_mode = TRUE;
  loader                      = proteus_plugin_loader_create(runtime, configuration);

  p_test_error_check(nexus_signature_ed25519_public_key_get(seed, public_key));
  proteus_plugin_loader_trusted_signer_add(loader, public_key, "proteus.test.contract");
  proteus_plugin_loader_dependency_allow(loader, "libc.so.6");
  proteus_plugin_loader_dependency_allow(loader, "libnexus.so");
  proteus_plugin_loader_dependency_allow(loader, "libecho.so");

  PROTEUS_PROVIDE(loader, PTestLog, log);
  PROTEUS_PROVIDE(loader, PTestShapes, &shapes);
  PROTEUS_REQUIRE(loader, PTestGreeter, NULL, PROTEUS_REQUIRED);

  return loader;
}

static void p_contract_pedantic_schemas(ProteusRuntime *runtime) {
  PContractHost               host = {0};
  PTestLog                    log  = {NULL, p_contract_write};
  ProteusInterfaceDeclaration bare;
  PPluginLoader              *loader;
  PPlugin                    *plugin;

  log.context = &host;

  /* Outside pedantic_mode a schema that one side lacks is not missed. */
  loader = p_contract_shapes_host_create(runtime, &log);
  plugin = p_contract_load(loader, P_CONTRACT_NO_SCHEMA_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  plugin = p_contract_load(loader, P_CONTRACT_UNLISTED_TYPE_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  proteus_plugin_loader_destroy(loader);

  loader = p_contract_pedantic_host_create(runtime, &log);
  plugin = p_contract_load(loader, P_CONTRACT_SHAPES_PATH);
  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));
  p_contract_refusal_check(loader, P_CONTRACT_NO_SCHEMA_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_SCHEMA);
  /* A type that is not a scalar must be listed. */
  p_contract_refusal_check(loader, P_CONTRACT_UNLISTED_TYPE_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_SCHEMA);
  proteus_plugin_loader_destroy(loader);

  /* A host built without schemas: the same record, cut after the declaration. */
  bare             = proteus_interface_PTestLog.declaration;
  bare.record_size = (uint32)NEXUS_SIZEOF(bare);
  loader           = p_contract_pedantic_host_create(runtime, &log);
  proteus_plugin_loader_interface_provide(loader, &bare, &log);
  p_contract_refusal_check(loader, P_CONTRACT_SHAPES_PATH, GLOBAL_PROTEUS_LIBRARY_MISSING_SCHEMA);
  proteus_plugin_loader_destroy(loader);
}

/*
The parts of an image that the loader parses, and that the tests damage.
*/
typedef enum PContractRegion {
  PCR_INTERFACE_LIST,
  PCR_SHAPES_RECORD,
  PCR_LOG_RECORD,
  PCR_GREETER_RECORD,
  PCR_METADATA,
  PCR_SIGNATURE,
  PCR_DYNAMIC_TABLE,
  PCR_SYMBOL_TABLE,
  PCR_HASH_TABLE,
  PCR_STRING_TABLE,
  PCR_COUNT
} PContractRegion;

/*
The bytes of one fixture and where those parts are in them.
*/
typedef struct PContractImage {
  byte      *bytes;
  byte      *mutated;
  uint_large size;

  uint_large offsets[PCR_COUNT];
  uint_large sizes[PCR_COUNT];
} PContractImage;

/*
Summary: the ELF tables, which the section headers locate.
*/
static void p_contract_image_tables_find(PContractImage *image) {
  Elf64_Ehdr header;
  Elf64_Shdr section;
  Elf64_Shdr strings;
  uint_large i;

  nexus_memory_bytes_copy(image->bytes, &header, NEXUS_SIZEOF(header));

  for (i = 0; i < header.e_shnum; i++) {
    nexus_memory_bytes_copy(image->bytes + header.e_shoff + (i * header.e_shentsize), &section, NEXUS_SIZEOF(section));

    if (section.sh_type == SHT_DYNAMIC) {
      image->offsets[PCR_DYNAMIC_TABLE] = section.sh_offset;
      image->sizes[PCR_DYNAMIC_TABLE]   = section.sh_size;
    } else if (section.sh_type == SHT_HASH || section.sh_type == SHT_GNU_HASH) {
      image->offsets[PCR_HASH_TABLE] = section.sh_offset;
      image->sizes[PCR_HASH_TABLE]   = section.sh_size;
    } else if (section.sh_type == SHT_DYNSYM) {
      image->offsets[PCR_SYMBOL_TABLE] = section.sh_offset;
      image->sizes[PCR_SYMBOL_TABLE]   = section.sh_size;
      /* A symbol table links to its strings. */
      nexus_memory_bytes_copy(image->bytes + header.e_shoff + ((uint_large)section.sh_link * header.e_shentsize), &strings, NEXUS_SIZEOF(strings));
      image->offsets[PCR_STRING_TABLE] = strings.sh_offset;
      image->sizes[PCR_STRING_TABLE]   = strings.sh_size;
    }
  }
}

static PContractImage p_contract_image_read(ProteusRuntime *runtime, const char *plugin_path) {
  static const char *const symbols[] = {PROTEUS_PLUGIN_INTERFACES_SYMBOL,
                                        PROTEUS_INTERFACE_SYMBOL_PREFIX "PTestShapes",
                                        PROTEUS_INTERFACE_SYMBOL_PREFIX "PTestLog",
                                        PROTEUS_INTERFACE_SYMBOL_PREFIX "PTestGreeter",
                                        PROTEUS_PLUGIN_METADATA_SYMBOL,
                                        PROTEUS_PLUGIN_SIGNATURE_SYMBOL};

  NexusPath        path = nexus_filesystem_path_create(plugin_path);
  PDynamicLibrary *library;
  PContractImage   image;
  const void      *data;
  uint_large       i;
  uint_large       offset;

  nexus_memory_object_clear(image);
  p_test_error_check(nexus_filesystem_bytes_read_allocated(&path, &image.bytes, &image.size));
  image.mutated = (byte *)nexus_memory_allocate(image.size);

  p_test_error_check(proteus_dynamic_library_create(runtime, &path, PROTEUS_IMAGE_SIZE_DEFAULT_MAXIMUM, FALSE, &library));

  for (i = 0; i < NEXUS_SIZEOF(symbols) / NEXUS_SIZEOF(symbols[0]); i++) {
    p_test_error_check(proteus_dynamic_library_symbol_inspect(library, symbols[i], &data, &image.sizes[i]));

    for (offset = 0; offset + image.sizes[i] <= image.size; offset++) {
      if (nexus_memory_bytes_equal(image.bytes + offset, data, image.sizes[i])) {
        break;
      }
    }

    P_CONTRACT_CHECK(offset + image.sizes[i] <= image.size);
    image.offsets[i] = offset;
  }

  p_test_error_check(proteus_dynamic_library_destroy(library));
  p_contract_image_tables_find(&image);

  for (i = 0; i < PCR_COUNT; i++) {
    P_CONTRACT_CHECK(image.sizes[i] != 0U);
  }

  nexus_memory_bytes_copy(image.bytes, image.mutated, image.size);

  return image;
}

static void p_contract_image_destroy(PContractImage *image) {
  nexus_memory_deallocate(image->bytes);
  nexus_memory_deallocate(image->mutated);
}

/*
Summary: offer the mutated bytes to the loader; NULL when they are admitted.
*/
static NexusError *p_contract_mutated_load(PPluginLoader *loader, const PContractImage *image) {
  NexusPath   path   = nexus_filesystem_path_create(P_CONTRACT_MUTATED_PATH);
  PPlugin    *plugin = NULL;
  NexusError *error;

  p_test_error_check(nexus_filesystem_bytes_write(&path, image->mutated, image->size));

  error = proteus_plugin_loader_plugin_load(loader, &path, &plugin);

  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    P_CONTRACT_CHECK(plugin == NULL);

    return error;
  }

  p_test_error_check(proteus_plugin_loader_plugin_destroy(loader, plugin));

  return NULL;
}

/*
Summary: write bytes into the shapes record, expect a refusal, and restore.
*/
static void p_contract_hostile_check(PPluginLoader *loader, PContractImage *image, uint_large record_offset, const void *bytes, uint_large size) {
  byte       *target = image->mutated + image->offsets[PCR_SHAPES_RECORD] + record_offset;
  NexusError *error;

  nexus_memory_bytes_copy(bytes, target, size);
  error = p_contract_mutated_load(loader, image);
  P_CONTRACT_CHECK(error != NULL && error->code == GLOBAL_PROTEUS_LIBRARY_INVALID_CONTRACT);
  nexus_memory_bytes_copy(image->bytes + image->offsets[PCR_SHAPES_RECORD] + record_offset, target, size);
}

/*
Where a field of the shapes record's schema entry lies in the record.
*/
#define P_CONTRACT_ENTRY_OFFSET(index, field)                                                                                                        \
  (NEXUS_SIZEOF(ProteusInterfaceDeclaration) + ((index) * NEXUS_SIZEOF(ProteusSchemaEntry)) + NEXUS_OFFSETOF(ProteusSchemaEntry, field))

static void p_contract_hostile_declarations(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PPluginLoader *loader;
  PContractImage image = p_contract_image_read(runtime, P_CONTRACT_HOSTILE_PATH);
  uint32         huge  = 0xFFFFFFFFU;
  uint32         many  = PROTEUS_INTERFACE_FUNCTIONS_MAXIMUM;
  uint32         kind  = PSK_FIELD;
  uint32         end   = PSK_END;
  char           unterminated[PROTEUS_SCHEMA_TEXT_CAPACITY];

  log.context = &host;
  loader      = p_contract_shapes_host_create(runtime, &log);
  nexus_memory_bytes_set(unterminated, NEXUS_SIZEOF(unterminated), 'x');

  /* Untouched, the copy is admitted: each refusal below is its own doing. */
  P_CONTRACT_CHECK(p_contract_mutated_load(loader, &image) == NULL);

  /* Entries: draw, its two parameters, count, its one, the struct and two fields, two opaque types, the end. */
  p_contract_hostile_check(loader, &image, P_CONTRACT_ENTRY_OFFSET(0U, count), &huge, NEXUS_SIZEOF(huge));
  p_contract_hostile_check(loader, &image, NEXUS_OFFSETOF(ProteusInterfaceDeclaration, function_count), &many, NEXUS_SIZEOF(many));
  p_contract_hostile_check(loader, &image, P_CONTRACT_ENTRY_OFFSET(1U, spelling), unterminated, NEXUS_SIZEOF(unterminated));
  p_contract_hostile_check(loader, &image, P_CONTRACT_ENTRY_OFFSET(1U, kind), &kind, NEXUS_SIZEOF(kind));
  p_contract_hostile_check(loader, &image, P_CONTRACT_ENTRY_OFFSET(3U, kind), &end, NEXUS_SIZEOF(end));
  p_contract_hostile_check(loader, &image, P_CONTRACT_ENTRY_OFFSET(5U, count), &huge, NEXUS_SIZEOF(huge));
  p_contract_hostile_check(loader, &image, P_CONTRACT_ENTRY_OFFSET(8U, name), unterminated, NEXUS_SIZEOF(unterminated));
  p_contract_hostile_check(loader, &image, P_CONTRACT_ENTRY_OFFSET(10U, kind), &kind, NEXUS_SIZEOF(kind));

  proteus_plugin_loader_destroy(loader);
  p_contract_image_destroy(&image);
}

#define P_CONTRACT_FUZZ_ROUNDS 3000U

/*
Summary: a copy of the image with a few bytes or words of one region changed.
*/
static void p_contract_image_damage(PContractImage *image, PContractRegion region, uint64 *state) {
  static const uint32 extremes[5] = {0U, 1U, 0x7FFFFFFFU, 0x80000000U, 0xFFFFFFFFU};

  uint32 writes = 1U + (uint32)(nexus_random_splitmix64_next(state) % 4U);

  nexus_memory_bytes_copy(image->bytes, image->mutated, image->size);

  for (; writes > 0U; writes--) {
    uint_large at     = nexus_random_splitmix64_next(state) % image->sizes[region];
    byte      *target = image->mutated + image->offsets[region] + at;

    if ((nexus_random_splitmix64_next(state) % 2U) == 0U && at + 4U <= image->sizes[region]) {
      nexus_memory_bytes_copy(&extremes[nexus_random_splitmix64_next(state) % 5U], target, 4U);
    } else {
      *target = (byte)nexus_random_splitmix64_next(state);
    }
  }
}

/*
Summary: admit copies with a damaged interface list or records.
Description:
  Whatever the bytes say, the load ends in a plugin or an error. The seed is
  fixed, so a failing round can be run again.
*/
static void p_contract_fuzz_declarations(ProteusRuntime *runtime) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PPluginLoader *loader;
  PContractImage image   = p_contract_image_read(runtime, P_CONTRACT_HOSTILE_PATH);
  uint64         state   = 0x5EED1234U;
  uint32         refused = 0U;
  uint32         round;

  log.context = &host;
  loader      = p_contract_shapes_host_create(runtime, &log);

  for (round = 0; round < P_CONTRACT_FUZZ_ROUNDS; round++) {
    p_contract_image_damage(&image, (PContractRegion)(nexus_random_splitmix64_next(&state) % PCR_METADATA), &state);

    if (p_contract_mutated_load(loader, &image) != NULL) {
      refused++;
    }

    /* The errors of thousands of refusals would fill Nexus's pool. */
    nexus_program_errors_pool_reset();
  }

  /* The damage reaches the checks: much of it is refused. */
  P_CONTRACT_CHECK(refused > P_CONTRACT_FUZZ_ROUNDS / 10U);

  proteus_plugin_loader_destroy(loader);
  p_contract_image_destroy(&image);
}

/*
Summary: the same for the metadata, the signature record and the ELF tables.
Description:
  Damaged tables would crash the native loader, which is not under test, so the
  host requires an interface the plugin lacks: every check before loading runs
  and the image is never loaded.
*/
static void p_contract_fuzz_image(ProteusRuntime *runtime, const char *plugin_path) {
  PContractHost  host = {0};
  PTestLog       log  = {NULL, p_contract_write};
  PPluginLoader *loader;
  PContractImage image   = p_contract_image_read(runtime, plugin_path);
  uint64         state   = 0x5EED5678U;
  uint32         damaged = 0U;
  uint32         round;

  log.context = &host;
  loader      = p_contract_shapes_host_create(runtime, &log);
  PROTEUS_REQUIRE(loader, PTestClock, NULL, PROTEUS_REQUIRED);
  proteus_plugin_loader_dependency_allow(loader, "libc.so.6");
  proteus_plugin_loader_dependency_allow(loader, "libnexus.so");
  proteus_plugin_loader_dependency_allow(loader, "libecho.so");

  /* Untouched, the copy passes everything up to that requirement. */
  nexus_program_errors_pool_reset();
  {
    NexusError *error = p_contract_mutated_load(loader, &image);

    P_CONTRACT_CHECK(error != NULL && error->code == GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE);
  }

  for (round = 0; round < P_CONTRACT_FUZZ_ROUNDS; round++) {
    PContractRegion region = (PContractRegion)(PCR_METADATA + (nexus_random_splitmix64_next(&state) % (PCR_COUNT - PCR_METADATA)));
    NexusError     *error;

    p_contract_image_damage(&image, region, &state);
    error = p_contract_mutated_load(loader, &image);
    P_CONTRACT_CHECK(error != NULL);

    if (error->code != GLOBAL_PROTEUS_LIBRARY_MISSING_INTERFACE) {
      damaged++;
    }

    nexus_program_errors_pool_reset();
  }

  P_CONTRACT_CHECK(damaged > P_CONTRACT_FUZZ_ROUNDS / 10U);

  proteus_plugin_loader_destroy(loader);
  p_contract_image_destroy(&image);
}

int main(void) {
  EchoRuntime    *echo;
  EchoSink       *sink;
  ProteusRuntime *runtime;

  p_test_error_check(echo_runtime_create(NULL, &echo));
  p_test_error_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink));
  p_test_error_check(echo_runtime_sink_register(echo, sink));
  p_test_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  p_contract_wrappers();
  p_contract_call_each_other(runtime);
  p_contract_refusals(runtime);
  p_contract_optional(runtime);
  p_contract_unknown_functions(runtime);
  p_contract_common_functions(runtime);
  p_contract_bound_tables(runtime);
  p_contract_schema_refusals(runtime);
  p_contract_pedantic_schemas(runtime);
  p_contract_hostile_declarations(runtime);

  proteus_runtime_destroy(runtime);
  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  /* Thousands of refusals are not worth logging. */
  p_test_error_check(echo_runtime_create(NULL, &echo));
  p_test_error_check(echo_runtime_start(echo));
  runtime = proteus_runtime_create(echo, NULL);

  p_contract_fuzz_declarations(runtime);
  p_contract_fuzz_image(runtime, P_CONTRACT_HOSTILE_PATH);
  p_contract_fuzz_image(runtime, P_CONTRACT_HOSTILE_SYSV_PATH);

  proteus_runtime_destroy(runtime);
  p_test_error_check(echo_runtime_close(echo));
  echo_runtime_destroy(echo);

  return 0;
}
