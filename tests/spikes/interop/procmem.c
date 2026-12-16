/* procmem.c — prototype of SPEC §15.6 other-process memory (plan 11-01).
 *
 * The cstar source this stands for:
 *
 *     p = proc_open(pid)
 *     data = p.read(addr, 8)          # bytes
 *     p.write(addr, b"\x2a\0\0\0\0\0\0\0")
 *     p.close()
 *
 * Linux: proc_open opens /proc/<pid>/mem read-only only to run the kernel's
 * ptrace access check (the same check process_vm_readv makes), so a missing
 * process or a refused permission is reported by proc_open on both OSes; the
 * reads and writes use process_vm_readv/process_vm_writev, which respect page
 * protections (a read-only page cannot be written).
 * Windows: OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE |
 * PROCESS_VM_OPERATION | PROCESS_QUERY_LIMITED_INFORMATION), then
 * ReadProcessMemory/WriteProcessMemory.
 *
 * Output names the target pid; run.sh replaces it with PID before the diff.
 */
#define _GNU_SOURCE
#include "proto.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

typedef struct proto_proc {
  int64_t pid;
  int open;
#ifdef _WIN32
  HANDLE h;
#endif
} proto_proc;

static void proto_proc_open(proto_proc* p, cs_value pid, int line) {
  int64_t id = proto_arg_int(pid, "proc_open", "pid", line);
  if (id <= 0 || id > INT32_MAX)
    cs_runtime_error_as("OSError", line, "no process with id %" PRId64, id);
#ifdef _WIN32
  p->h = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                         PROCESS_QUERY_LIMITED_INFORMATION,
                     FALSE, (DWORD)id);
  if (p->h == NULL) {
    DWORD e = GetLastError();
    if (e == ERROR_ACCESS_DENIED)
      cs_runtime_error_as("OSError", line, "permission denied for process %" PRId64, id);
    cs_runtime_error_as("OSError", line, "no process with id %" PRId64, id);
  }
#else
  {
    char path[64];
    int fd;
    snprintf(path, sizeof path, "/proc/%" PRId64 "/mem", id);
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
      if (errno == EACCES || errno == EPERM)
        cs_runtime_error_as("OSError", line,
                            "permission denied for process %" PRId64, id);
      cs_runtime_error_as("OSError", line, "no process with id %" PRId64, id);
    }
    close(fd);
  }
#endif
  p->pid = id;
  p->open = 1;
}

static void proto_proc_live(const proto_proc* p, const char* method, int line) {
  if (!p->open)
    cs_runtime_error_as("OSError", line, "%s() on a closed process", method);
}

static uint64_t proto_addr(cs_value a, const char* method, int line) {
  int64_t x = proto_arg_int(a, method, "address", line);
  if (x < 0)
    cs_runtime_error_as("ValueError", line,
                        "%s() address must not be negative, got %" PRId64,
                        method, x);
  return (uint64_t)x;
}

/* Returns a fresh bytes value of exactly n bytes, or raises. */
static cs_value proto_proc_read(proto_proc* p, cs_value addr, cs_value n,
                                int line) {
  uint64_t a;
  int64_t len;
  char* tmp;
  int ok;
  cs_value r;
  proto_proc_live(p, "read", line);
  a = proto_addr(addr, "read", line);
  len = proto_arg_int(n, "read", "n", line);
  if (len < 0)
    cs_runtime_error_as("ValueError", line,
                        "read() size must not be negative, got %" PRId64, len);
  if (len == 0) return CS_BYTES("");
  tmp = (char*)malloc((size_t)len);
  if (tmp == NULL) cs_runtime_error(line, "out of memory");
#ifdef _WIN32
  {
    SIZE_T got = 0;
    ok = ReadProcessMemory(p->h, (LPCVOID)(uintptr_t)a, tmp, (SIZE_T)len, &got) &&
         got == (SIZE_T)len;
    if (!ok && GetLastError() == ERROR_ACCESS_DENIED) {
      free(tmp);
      cs_runtime_error_as("OSError", line, "permission denied for process %" PRId64,
                          p->pid);
    }
  }
#else
  {
    struct iovec local = {tmp, (size_t)len};
    struct iovec remote = {(void*)(uintptr_t)a, (size_t)len};
    ssize_t got = process_vm_readv((pid_t)p->pid, &local, 1, &remote, 1, 0);
    if (got < 0 && (errno == EPERM || errno == EACCES)) {
      free(tmp);
      cs_runtime_error_as("OSError", line, "permission denied for process %" PRId64,
                          p->pid);
    }
    if (got < 0 && errno == ESRCH) {
      free(tmp);
      cs_runtime_error_as("OSError", line, "no process with id %" PRId64, p->pid);
    }
    ok = got == (ssize_t)len; /* a partial read is an error: all or nothing */
  }
#endif
  if (!ok) {
    free(tmp);
    cs_runtime_error_as("OSError", line,
                        "cannot read %" PRId64 " bytes at 0x%" PRIx64
                        " in process %" PRId64,
                        len, a, p->pid);
  }
  r = cs_add(cs_bytes_of(tmp, (size_t)len), CS_BYTES(""), line); /* GC copy */
  free(tmp);
  return r;
}

static void proto_proc_write(proto_proc* p, cs_value addr, cs_value data,
                             int line) {
  uint64_t a;
  size_t len;
  const uint8_t* src;
  int ok;
  proto_proc_live(p, "write", line);
  a = proto_addr(addr, "write", line);
  src = proto_arg_bytes(data, &len, "write", "data", line);
  if (len == 0) return;
#ifdef _WIN32
  {
    SIZE_T put = 0;
    ok = WriteProcessMemory(p->h, (LPVOID)(uintptr_t)a, src, len, &put) &&
         put == len;
  }
#else
  {
    struct iovec local = {(void*)src, len};
    struct iovec remote = {(void*)(uintptr_t)a, len};
    ssize_t put = process_vm_writev((pid_t)p->pid, &local, 1, &remote, 1, 0);
    if (put < 0 && (errno == EPERM || errno == EACCES))
      cs_runtime_error_as("OSError", line, "permission denied for process %" PRId64,
                          p->pid);
    ok = put == (ssize_t)len;
  }
#endif
  if (!ok)
    cs_runtime_error_as("OSError", line,
                        "cannot write %zu bytes at 0x%" PRIx64 " in process %" PRId64,
                        len, a, p->pid);
}

static void proto_proc_close(proto_proc* p) {
  if (!p->open) return; /* close() twice is fine, like a file */
#ifdef _WIN32
  CloseHandle(p->h);
#endif
  p->open = 0;
}

static void show_hex(cs_value b) {
  for (size_t i = 0; i < b.as.s.len; i++)
    printf("%02x", (unsigned char)b.as.s.p[i]);
  putchar('\n');
}

/* The value the other process holds. fork() keeps addresses, so the parent
 * knows where it is in the child (a real tool would find it another way). */
static volatile int64_t secret = INT64_C(0x1122334455667788);
static const int64_t readonly_value = 99;

int main(int argc, char** argv) {
  proto_proc p;
  cs_value got = cs_unset();
  cs_value* slots[1] = {&got};
  cs_frame f;
  int64_t child;
  cs_init(argc, argv, "procmem.cst", NULL, 0);
  cs_frame_begin(&f, slots, 1);
  memset(&p, 0, sizeof p);

#ifdef _WIN32
  /* Windows build: the process opens itself (runs anywhere, no helper). */
  child = (int64_t)GetCurrentProcessId();
#else
  int to_child[2], from_child[2];
  pid_t pid;
  if (pipe(to_child) != 0 || pipe(from_child) != 0) return 2;
  fflush(stdout);
  pid = fork();
  if (pid == 0) {
    char c;
    int64_t seen;
    /* Child: wait until the parent has written, then report the value. */
    if (read(to_child[0], &c, 1) != 1) _exit(3);
    seen = secret;
    if (write(from_child[1], &seen, sizeof seen) != (ssize_t)sizeof seen) _exit(4);
    _exit(0);
  }
  child = (int64_t)pid;
#endif

  puts("-- read and write another process");
  proto_proc_open(&p, cs_int(child), 10);
  got = proto_proc_read(&p, cs_int((int64_t)(uintptr_t)&secret), cs_int(8), 11);
  show_hex(got);
  proto_proc_write(&p, cs_int((int64_t)(uintptr_t)&secret),
                   CS_BYTES("\x2a\0\0\0\0\0\0\0"), 12);
  got = proto_proc_read(&p, cs_int((int64_t)(uintptr_t)&secret), cs_int(8), 13);
  show_hex(got);
  proto_show(proto_proc_read(&p, cs_int(0), cs_int(0), 14)); /* n == 0 */

  puts("-- errors");
  PROTO_TRY(proto_proc_read(&p, cs_int(0), cs_int(8), 20)); /* unmapped */
  PROTO_TRY(proto_proc_write(&p, cs_int((int64_t)(uintptr_t)&readonly_value),
                             CS_BYTES("\1\0\0\0\0\0\0\0"), 21));
  PROTO_TRY(proto_proc_read(&p, cs_int(-5), cs_int(8), 22));
  PROTO_TRY(proto_proc_read(&p, cs_int(4096), cs_int(-1), 23));
  PROTO_TRY(proto_proc_write(&p, cs_int(4096), CS_STR("text"), 24));
  proto_proc_close(&p);
  proto_proc_close(&p);
  PROTO_TRY(proto_proc_read(&p, cs_int(0), cs_int(8), 25));
  PROTO_TRY(proto_proc_open(&p, cs_int(0), 26));

#ifndef _WIN32
  {
    char go = 'g';
    int64_t seen = 0;
    int status;
    if (write(to_child[1], &go, 1) != 1) return 2;
    if (read(from_child[0], &seen, sizeof seen) != (ssize_t)sizeof seen) return 2;
    waitpid(pid, &status, 0);
    printf("child sees: %" PRId64 "\n", seen);
  }

  puts("-- a process that is gone");
  {
    pid_t dead = fork();
    if (dead == 0) _exit(0);
    waitpid(dead, NULL, 0);
    PROTO_TRY(proto_proc_open(&p, cs_int((int64_t)dead), 30));
  }

  puts("-- permission refused (unprivileged, not our descendant)");
  {
    pid_t probe;
    int64_t parent = (int64_t)getpid();
    fflush(stdout);
    probe = fork();
    if (probe == 0) {
      /* Root has CAP_SYS_PTRACE: drop to nobody first. As an ordinary user,
       * Yama (ptrace_scope 1) or plain uid rules refuse a parent anyway. */
      if (geteuid() == 0 && (setgid(65534) != 0 || setuid(65534) != 0)) _exit(5);
      PROTO_TRY(proto_proc_open(&p, cs_int(parent), 40));
      fflush(stdout);
      _exit(0);
    }
    waitpid(probe, NULL, 0);
  }
#endif

  cs_frame_end(&f);
  return 0;
}
