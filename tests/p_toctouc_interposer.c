#include <nexus.h>
#include <proteus.h>
#include <dlfcn.h>
#include <sys/statvfs.h>
#include "./p_toctouc_test_api.h"

/* ELF symbol aliases keep test interception separate from production APIs. */
extern void       *p_toctouc_interposer_open(const char *path, int flags) __asm__("dlopen");
extern int         p_toctouc_interposer_close(void *handle) __asm__("dlclose");
extern NexusError *p_toctouc_interposer_map(NexusFileHandle *handle, uint_large size, NexusMemoryProtection protection, NexusMemorySharing sharing,
                                            void **out_data, uint_large *out_size) __asm__("nexus_memory_map");
extern int         p_toctouc_interposer_mount_query(int descriptor, struct statvfs *info) __asm__("fstatvfs");
extern NexusError *p_toctouc_interposer_unmap(void *data, uint_large size) __asm__("nexus_memory_unmap");
extern NexusError *p_toctouc_interposer_file_close(NexusFileHandle *handle) __asm__("nexus_filesystem_file_close");

/* POSIX dlsym supplies function addresses. Copy representation without an
   incompatible function/object-pointer cast. This Linux test asserts the ABI. */
#define P_TOCTOUC_RESOLVE(target, symbol)                                                                                                            \
  do {                                                                                                                                               \
    void *address = dlsym(RTLD_NEXT, symbol);                                                                                                        \
    NEXUS_PROGRAM_ASSERT(address != NULL, "interposed symbol must exist");                                                                           \
    NEXUS_PROGRAM_ASSERT(sizeof(target) == sizeof(address), "function pointer ABI");                                                                 \
    nexus_memory_bytes_copy((const void *)&address, (void *)&(target), sizeof(target));                                                              \
  } while (0)

static int32 p_toctouc_interposer_control(PToctoucOperation operation, const char *path) {
  int32 (*control)(PToctoucOperation, const char *);
  void *address = dlsym(RTLD_DEFAULT, "proteus_toctouc_tests_control");

  if (address == NULL) {
    (void)dlerror();

    return 0;
  }

  NEXUS_PROGRAM_ASSERT(sizeof(control) == sizeof(address), "function pointer ABI");
  nexus_memory_bytes_copy((const void *)&address, (void *)&control, sizeof(control));

  return control(operation, path);
}

void *p_toctouc_interposer_open(const char *path, int flags) {
  void *(*native_open)(const char *, int);
  int32 fail;

  P_TOCTOUC_RESOLVE(native_open, "dlopen");
  fail = p_toctouc_interposer_control((flags & RTLD_NOLOAD) != 0 ? PTO_PROBE : PTO_LOAD, path);

  if (fail != 0) {
    /* Set a real native-loader diagnostic for the production dlerror call. */
    return native_open("/proteus-toctouc-test-missing/image.so", RTLD_NOW | RTLD_LOCAL);
  }

  return native_open(path, flags);
}

int p_toctouc_interposer_close(void *handle) {
  int (*native_close)(void *);
  void *(*native_open)(const char *, int);

  P_TOCTOUC_RESOLVE(native_close, "dlclose");

  if (p_toctouc_interposer_control(PTO_CLOSE, NULL) != 0) {
    P_TOCTOUC_RESOLVE(native_open, "dlopen");
    (void)native_open("/proteus-toctouc-test-missing/image.so", RTLD_NOW | RTLD_LOCAL);

    return -1;
  }

  NEXUS_PROGRAM_ASSERT(handle != NULL, "never close an absent native reference");

  return native_close(handle);
}

NexusError *p_toctouc_interposer_map(NexusFileHandle *handle, uint_large size, NexusMemoryProtection protection, NexusMemorySharing sharing,
                                     void **out_data, uint_large *out_size) {
  NexusError *(*native_map)(NexusFileHandle *, uint_large, NexusMemoryProtection, NexusMemorySharing, void **, uint_large *);

  P_TOCTOUC_RESOLVE(native_map, "nexus_memory_map");

  if (p_toctouc_interposer_control(PTO_MAP, NULL) != 0) {
    *out_data = NULL;
    *out_size = 0;

    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_LOAD_FAILURE, "test map failure");
  }

  return native_map(handle, size, protection, sharing, out_data, out_size);
}

int p_toctouc_interposer_mount_query(int descriptor, struct statvfs *info) {
  int (*native_query)(int, struct statvfs *);
  int result;

  P_TOCTOUC_RESOLVE(native_query, "fstatvfs");
  result = native_query(descriptor, info);

  if (result == 0 && p_toctouc_interposer_control(PTO_MOUNT_QUERY, NULL) != 0) {
    info->f_flag |= ST_NOEXEC;
  }

  return result;
}

NexusError *p_toctouc_interposer_unmap(void *data, uint_large size) {
  NexusError *(*native_unmap)(void *, uint_large);

  P_TOCTOUC_RESOLVE(native_unmap, "nexus_memory_unmap");

  if (p_toctouc_interposer_control(PTO_UNMAP, NULL) != 0) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "test unmap failure");
  }

  return native_unmap(data, size);
}

NexusError *p_toctouc_interposer_file_close(NexusFileHandle *handle) {
  NexusError *(*native_close)(NexusFileHandle *);
  NexusError *error;
  int32       fail;

  P_TOCTOUC_RESOLVE(native_close, "nexus_filesystem_file_close");
  fail  = p_toctouc_interposer_control(PTO_FILE_CLOSE, NULL);
  error = native_close(handle);

  if (fail != 0 && error->code == GLOBAL_NEXUS_ERROR_SUCCESS) {
    return NEXUS_PROGRAM_ERROR_FAILURE(GLOBAL_PROTEUS_LIBRARY_UNLOAD_FAILURE, "test consumed-close failure");
  }

  return error;
}
