/* tests/procmem/target.c — the other process of the procmem checks
 * (tests/run_tests.sh, tests/run_tests_windows.sh; SPEC §15.6).
 *
 * Prints "<pid> <address of secret>" (decimal) and waits for one line on
 * stdin; then prints the value secret holds by then, so the harness sees
 * what another process wrote into it, and exits. With the argument `allow`
 * on Linux it first lets any process of the same user read and write it
 * (PR_SET_PTRACER_ANY), which Yama's ptrace_scope = 1 otherwise refuses to
 * a process that is not its ancestor. */
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#define target_pid() ((long)_getpid())
#else
#include <sys/prctl.h>
#include <unistd.h>
#define target_pid() ((long)getpid())
#endif

static volatile int64_t secret = INT64_C(0x1122334455667788);

int main(int argc, char** argv) {
  char line[64];
  if (argc > 1 && strcmp(argv[1], "allow") == 0) {
#ifndef _WIN32
    if (prctl(PR_SET_PTRACER, PR_SET_PTRACER_ANY, 0, 0, 0) != 0) {
      perror("prctl");
      return 1;
    }
#endif
  }
  printf("%ld %" PRIu64 "\n", target_pid(), (uint64_t)(uintptr_t)&secret);
  fflush(stdout);
  if (fgets(line, sizeof line, stdin) == NULL) return 0;
  printf("%" PRId64 "\n", (int64_t)secret);
  fflush(stdout);
  return 0;
}
