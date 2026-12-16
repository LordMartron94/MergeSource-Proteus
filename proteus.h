/*
Summary: Proteus owns dynamic executable module admission, linkage, lifecycle
  and replacement.
Layer: executable module management above Nexus and Echo.
See: DESIGN.md
*/
#pragma once

#include <nexus.h>
#include <echo.h>

/*
This header file is intended for applications using Proteus to load plugins.

For plugins developed for such software, use 'proteus_plugin_api.h' instead.
*/

/* ---------------------------------------------------------------------------- */
/* RUNTIME                                                                      */
/* ---------------------------------------------------------------------------- */

#ifndef PROTEUS_ECHO_LABEL
#  define PROTEUS_ECHO_LABEL "Proteus"
#endif

/*
Summary: ProteusRuntime owns Proteus's Echo system and logging context.
Ownership: borrows the caller's Echo runtime; destroy before Echo.
Thread-safety: synchronize runtime lifecycle and Echo configuration.
*/
typedef struct ProteusRuntime ProteusRuntime;

/*
Summary: proteus_runtime_create creates Proteus's runtime and Echo bindings.
Params:
  echo           borrowed; must outlive the returned runtime
  parent_system  optional borrowed parent registered in echo
Returns: the owned runtime.
Ownership: release with proteus_runtime_destroy; echo stays caller-owned.
Errors: NULL echo asserts. Echo registration or context creation failures
  panic with their original diagnostics; Nexus allocation panics on exhaustion.
Thread-safety: exclusive lifecycle access to the borrowed Echo configuration.
*/
extern NEXUS_NODISCARD ProteusRuntime *proteus_runtime_create(EchoRuntime *echo, EchoSystem *parent_system);

/*
Summary: proteus_runtime_destroy releases Proteus's runtime and Echo bindings.
Params: runtime  consumed; all users of its Echo bindings must be released
Ownership: consumes runtime and its Echo bindings; echo stays caller-owned.
Errors: NULL runtime asserts. Echo unregistration failures panic with their
  original diagnostics.
Thread-safety: exclusive lifecycle access; no users of its bindings may remain.
*/
extern void proteus_runtime_destroy(ProteusRuntime *runtime);

/*
Summary: proteus_runtime_echo_system_get retrieves Proteus's Echo system.
Returns: the borrowed system, valid until runtime destruction begins.
Ownership: caller must not unregister the returned system.
Errors: NULL runtime asserts.
Thread-safety: synchronize against runtime destruction.
*/
extern EchoSystem *proteus_runtime_echo_system_get(ProteusRuntime *runtime);

/*
Summary: proteus_runtime_echo_context_get retrieves Proteus's Echo context.
Returns: the borrowed context, valid until runtime destruction begins.
Ownership: caller must not destroy the returned context.
Errors: NULL runtime asserts.
Thread-safety: synchronize against runtime destruction.
*/
extern EchoContext *proteus_runtime_echo_context_get(ProteusRuntime *runtime);

/* ---------------------------------------------------------------------------- */
/* ENGINE                                                                       */
/* ---------------------------------------------------------------------------- */

#define PROTEUS_ERROR_LIBRARY_IDENTIFIER        NEXUS_PROGRAM_ERROR_LIBRARY_IDENTIFIER_CREATE('P', 'R', 'T', 'S')
#define PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER NEXUS_PROGRAM_ERROR_FACILITY_IDENTIFIER_CREATE('L', 'I', 'B', 'R')

#define PROTEUS_LIBRARY_ERROR_LIST(X, library, facility)                                                                                             \
  X(PROTEUS_LIBRARY_UNRECOGNIZED_FORMAT, 0U, 1U, library, facility)                                                                                  \
  X(PROTEUS_LIBRARY_INVALID_PATH, 0U, 2U, library, facility)                                                                                         \
  X(PROTEUS_LIBRARY_INVALID_LIBRARY, 0U, 3U, library, facility)                                                                                      \
  X(PROTEUS_LIBRARY_LOAD_FAILURE, 0U, 4U, library, facility)                                                                                         \
  X(PROTEUS_LIBRARY_UNLOAD_FAILURE, 0U, 5U, library, facility)

NEXUS_ERROR_FACILITY_DEFINE(NoesisLaurenError, PROTEUS_ERROR_LIBRARY_IDENTIFIER, PROTEUS_ERROR_LIBRARY_SYSTEM_IDENTIFIER, PROTEUS_LIBRARY_ERROR_LIST)

typedef struct PDynamicLibrary PDynamicLibrary;

/*
The following functions are the core low-level API.

Note that these do NOT guarantee safety or validate Proteus API/ABI compatibility.

These are essentially wrappers around dlopen and dlclose, with some structural validation.
*/

extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_create(ProteusRuntime *runtime, const NexusPath *path, PDynamicLibrary **out_library);
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_destroy(PDynamicLibrary *library);

extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_load(PDynamicLibrary *library);
extern NEXUS_NODISCARD NexusError *proteus_dynamic_library_unload(PDynamicLibrary *library);