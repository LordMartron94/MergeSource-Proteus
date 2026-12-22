#include <nexus.h>

#include "../p_dependency_test_api.h"

extern int32 p_needed_value_get(void);

__attribute__((constructor)) static void p_needed_construct(void) {
  p_dependency_tests_mark();
}

int32 p_needed_value_get(void) {
  return 73;
}
