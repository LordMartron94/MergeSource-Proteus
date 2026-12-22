#pragma once
#include <nexus.h>

typedef enum PToctoucOperation {
  PTO_LOAD = 1,
  PTO_PROBE,
  PTO_CLOSE,
  PTO_MAP,
  PTO_UNMAP,
  PTO_FILE_CLOSE,
  PTO_MOUNT_QUERY
} PToctoucOperation;

extern int32 proteus_toctouc_tests_control(PToctoucOperation operation, const char *path);
extern void  proteus_toctouc_tests_mark(int32 phase, int32 identity);
