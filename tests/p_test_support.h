/*
What the test programs share.
*/
#pragma once

#include <nexus.h>

#include <proteus.h>

#include "./p_replacement_interfaces.h" /* The journal. */

static NEXUS_MAYBE_UNUSED void p_test_error_check(NexusError *error) {
  if (error->code != GLOBAL_NEXUS_ERROR_SUCCESS) {
    NEXUS_PROGRAM_PANIC_ERROR(error);
  }
}

/*
Summary: allow what every test plugin links against.
Description:
  A sanitizer build also links each plugin against the GCC sanitizer runtimes.
  They are allowed there only, so an ordinary build's tests still refuse them.
*/
static NEXUS_MAYBE_UNUSED void p_test_base_dependencies_allow(PPluginLoader *loader) {
  proteus_plugin_loader_dependency_allow(loader, "libc.so.6");
  proteus_plugin_loader_dependency_allow(loader, "libnexus.so");
  proteus_plugin_loader_dependency_allow(loader, "libecho.so");
#ifdef __SANITIZE_ADDRESS__
  proteus_plugin_loader_dependency_allow(loader, "libasan.so.8");
  proteus_plugin_loader_dependency_allow(loader, "libubsan.so.1");
#endif
}

/*
Summary: a loader that admits unsigned fixtures, for tests of other checks.
*/
static NEXUS_MAYBE_UNUSED PPluginLoader *p_test_unauthenticated_loader_create(ProteusRuntime *runtime) {
  PPluginLoaderConfiguration configuration;

  nexus_memory_object_clear(configuration);
  configuration.security_policy.allow_unauthenticated = TRUE;

  return proteus_plugin_loader_create(runtime, configuration);
}

/*
Summary: a host that publishes the journal and keeps what the plugins report to it.
*/
typedef struct PTestHost {
  PPluginLoader *loader;
  PTestJournal   journal;

  char       written[256]; /* What the plugins reported, in order. */
  uint_large length;
} PTestHost;

static NEXUS_MAYBE_UNUSED void p_test_host_note(void *context, const char *event) {
  PTestHost *host = (PTestHost *)context;
  uint_large size = nexus_strings_string_length_get(event);

  NEXUS_PROGRAM_PRECONDITION_ALWAYS(host->length + size < NEXUS_SIZEOF(host->written), "the journal is full");
  nexus_memory_bytes_copy(event, host->written + host->length, size);
  host->length += size;
}

static NEXUS_MAYBE_UNUSED void p_test_host_create(ProteusRuntime *runtime, PTestHost *host) {
  nexus_memory_object_clear(*host);
  host->journal.context = host;
  host->journal.note    = p_test_host_note;
  host->loader          = p_test_unauthenticated_loader_create(runtime);
  PROTEUS_PROVIDE(host->loader, PTestJournal, &host->journal);
}

static NEXUS_MAYBE_UNUSED PPlugin *p_test_admit(PTestHost *host, const char *plugin_path) {
  PPlugin  *plugin;
  NexusPath path = nexus_filesystem_path_create(plugin_path);

  p_test_error_check(proteus_plugin_loader_plugin_admit(host->loader, &path, &plugin));

  return plugin;
}
