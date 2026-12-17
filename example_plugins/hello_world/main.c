#include <nexus.h>
#include <proteus_plugin_api.h>

static NexusError *hello_world_load(void **out_user_data) {
  *out_user_data = NULL;

  return nexus_stdio_stdout_write_cstring("Hello, world! Plugin loaded.\n");
}

static NexusError *hello_world_unload(void *user_data) {
  (void)user_data;

  return nexus_stdio_stdout_write_cstring("Goodbye, world! Plugin unloaded.\n");
}

PROTEUS_PLUGIN_DEFINE("Hello World", "proteus.test.hello_world", NEXUS_VERSION_PACK(0, 1, 0, 0), hello_world_load, hello_world_unload);