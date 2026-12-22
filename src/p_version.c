#include <nexus.h>

#include "../proteus_plugin_api.h"
#include "./p_internal.h"

boolean p_version_constraint_validate(const ProteusVersionConstraint *constraint) {
  NEXUS_PROGRAM_PRECONDITION(constraint != NULL, "constraint must not be NULL");

  return constraint->form >= PVF_COMPATIBLE && constraint->form <= PVF_RANGE && constraint->excluded_count <= PROTEUS_VERSION_EXCLUSIONS_MAXIMUM &&
         (constraint->form != PVF_RANGE || constraint->minimum <= constraint->maximum);
}

boolean p_version_constraint_check(const ProteusVersionConstraint *constraint, NexusSemanticVersion version) {
  uint32 i;

  NEXUS_PROGRAM_PRECONDITION(constraint != NULL, "constraint must not be NULL");
  NEXUS_PROGRAM_PRECONDITION(constraint->excluded_count <= PROTEUS_VERSION_EXCLUSIONS_MAXIMUM, "too many excluded versions");

  for (i = 0U; i < constraint->excluded_count; i++) {
    if (version == constraint->excluded[i]) {
      return FALSE;
    }
  }

  switch (constraint->form) {
  case PVF_COMPATIBLE:
    /* The bits above minor and patch are the variant and the major version. */
    return version >= constraint->minimum && (version >> 32) == (constraint->minimum >> 32);

  case PVF_EXACT:
    return version == constraint->minimum;

  case PVF_MINIMUM:
    return version >= constraint->minimum;

  case PVF_RANGE:
    return version >= constraint->minimum && version <= constraint->maximum;

  default:
    NEXUS_PROGRAM_PANIC("unknown version constraint form");
  }
}
