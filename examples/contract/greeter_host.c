/*
Usage: greeter_host <plugin> <signer-public-key-hex>

Loads one plugin signed by the given key, calls it, and unloads it.
*/
#include <nexus.h>
#include <echo.h>

#include <proteus.h>
#include <proteus_plugin_api.h>

#include "greeter_api.h"

static void greeter_host_log_write(void *context, const char *text) {
  NexusError *written;

  (void)context;

  written = nexus_stdio_stdout_write_formatted("plugin says: %s\n", text);
  (void)written;
}

/* TRUE on success; otherwise prints the error with its causes. */
static boolean greeter_host_check(NexusError *error) {
  NexusError *written;
  char        buffer[2048];

  if (error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return TRUE;
  }

  if (nexus_program_errors_error_print(error, buffer, NEXUS_SIZEOF(buffer)) >= NEXUS_SIZEOF(buffer)) {
    buffer[NEXUS_SIZEOF(buffer) - 1U] = '\0';
  }

  /* Nothing is left to do if stderr itself fails. */
  written = nexus_stdio_stderr_write_formatted("%s\n", buffer);
  (void)written;

  return FALSE;
}

int main(int argc, char **argv) {
  EchoRuntime    *echo;
  EchoSink       *sink;
  ProteusRuntime *runtime;

  PPluginLoaderConfiguration configuration;
  PPluginLoader             *loader;
  PPlugin                   *plugin;

  ExampleLog     log     = {NULL, greeter_host_log_write};
  ExampleGreeter greeter = {NULL, NULL};

  NexusPath path;
  int       result = 1;

  if (argc != 3) {
    (void)greeter_host_check(nexus_stdio_stderr_write_cstring("Usage: greeter_host <plugin> <signer-public-key-hex>\n"));

    return 1;
  }

  /* Proteus logs through Echo, which the host owns. */
  if (!greeter_host_check(echo_runtime_create(NULL, &echo)) ||
      !greeter_host_check(echo_sink_simple_terminal_create(NULL, NULL, NTP_MILLI_SECOND, &sink)) ||
      !greeter_host_check(echo_runtime_sink_register(echo, sink)) || !greeter_host_check(echo_runtime_start(echo))) {
    return 1;
  }

  runtime = proteus_runtime_create(echo, NULL);

  /* A zeroed configuration refuses anything that is not authenticated. */
  nexus_memory_object_clear(configuration);
  loader = proteus_plugin_loader_create(runtime, configuration);

  if (greeter_host_check(proteus_plugin_loader_trusted_signer_add_from_string(loader, argv[2], "com.example.*"))) {
    PROTEUS_PROVIDE(loader, ExampleLog, &log);
    PROTEUS_REQUIRE(loader, ExampleGreeter, NULL, PROTEUS_REQUIRED);

    path = nexus_filesystem_path_create(argv[1]);

    if (greeter_host_check(proteus_plugin_loader_plugin_load(loader, &path, &plugin))) {
      if (greeter_host_check(PROTEUS_BIND(loader, plugin, ExampleGreeter, &greeter))) {
        greeter.greet(greeter.context, "world");
        result = 0;
      }

      /* Destroy unloads first and zeroes the bound table. */
      if (!greeter_host_check(proteus_plugin_loader_plugin_destroy(loader, plugin))) {
        return 1; /* The loader may not be destroyed while it owns a plugin. */
      }
    }
  }

  proteus_plugin_loader_destroy(loader);
  proteus_runtime_destroy(runtime);

  if (!greeter_host_check(echo_runtime_close(echo))) {
    return 1;
  }

  echo_runtime_destroy(echo);

  return result;
}
