/* Helpers for the proc_ cases (SPEC §15.6).
 * proctest_two_pages: two adjacent pages, the first read-write and the
 *   second inaccessible, so a range can start mapped and run off it.
 * proctest_handles: the number of OS handles this process holds open
 *   (Windows: GetProcessHandleCount; Linux: entries of /proc/self/fd). */
#ifdef _WIN32
#include <windows.h>
static inline void* proctest_two_pages(void) {
  char* p = (char*)VirtualAlloc(NULL, 8192, MEM_RESERVE, PAGE_NOACCESS);
  if (p == NULL) return NULL;
  if (VirtualAlloc(p, 4096, MEM_COMMIT, PAGE_READWRITE) == NULL) return NULL;
  return p;
}
static inline long long proctest_handles(void) {
  DWORD n = 0;
  if (!GetProcessHandleCount(GetCurrentProcess(), &n)) return -1;
  return (long long)n;
}
#else
#include <dirent.h>
#include <sys/mman.h>
/* Programs compile with -std=c11, and glibc before 2.39 hides MAP_ANONYMOUS
 * outside _DEFAULT_SOURCE (found on Ubuntu 22.04 and Debian 12). The value
 * is the Linux one on every architecture cstar supports. */
#ifndef MAP_ANONYMOUS
#define MAP_ANONYMOUS 0x20
#endif
static inline void* proctest_two_pages(void) {
  char* p = (char*)mmap(NULL, 8192, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (p == MAP_FAILED) return NULL;
  if (mprotect(p + 4096, 4096, PROT_NONE) != 0) return NULL;
  return p;
}
static inline long long proctest_handles(void) {
  long long n = 0;
  DIR* d = opendir("/proc/self/fd");
  if (d == NULL) return -1;
  while (readdir(d) != NULL) n++;
  closedir(d);
  return n;
}
#endif
