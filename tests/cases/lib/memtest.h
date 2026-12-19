/* Helper for the gc_ cases that watch for leaks across many calls.
 * memtest_resident_pages: the process's resident memory in 4 KiB pages
 *   (Windows: the working set; Linux: field 2 of /proc/self/statm), or -1
 *   when it cannot be read. */
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
static inline long long memtest_resident_pages(void) {
  PROCESS_MEMORY_COUNTERS c;
  if (!K32GetProcessMemoryInfo(GetCurrentProcess(), &c, sizeof c)) return -1;
  return (long long)(c.WorkingSetSize / 4096);
}
#else
#include <stdio.h>
static inline long long memtest_resident_pages(void) {
  long long size = 0, resident = 0;
  FILE* f = fopen("/proc/self/statm", "r");
  if (f == NULL) return -1;
  int n = fscanf(f, "%lld %lld", &size, &resident);
  fclose(f);
  return n == 2 ? resident : -1;
}
#endif
