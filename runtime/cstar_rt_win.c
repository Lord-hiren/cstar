/* cstar_rt_win.c — the Windows half of the runtime's operating-system layer.
 *
 * Defines the cs_os_* functions declared near the top of cstar_rt.c (their
 * POSIX versions live there), plus cs_http_perform while the HTTP builtins
 * are not ported. This file is not a translation unit of its own: cstar_rt.c
 * includes it as its very last line, and only when _WIN32 is defined, so
 * <windows.h> and its macros reach nothing else in the runtime.
 *
 * What it guarantees (SPEC §10, "On Windows"): a program's bytes are the
 * same as on Linux — binary standard streams (no "\n" -> "\r\n" and no
 * Ctrl+Z end-of-file on input), UTF-8 text on a console, UTF-8 paths in
 * open(), 64-bit file offsets.
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <wchar.h>

/* ---- process start --------------------------------------------------- */

static UINT cs_win_saved_cp = 0; /* the console's code page before ours */

static void cs_win_restore_cp(void) {
  if (cs_win_saved_cp != 0) SetConsoleOutputCP(cs_win_saved_cp);
}

/* Binary std streams, so the program's bytes pass unchanged in both
 * directions; and a UTF-8 console code page while the program runs (print
 * writes UTF-8), restored at exit. cs_init calls this before it registers
 * the output flush, so at exit the flush runs first, then the restore. */
static void cs_os_init(void) {
  UINT cp;
  _setmode(0, _O_BINARY);
  _setmode(1, _O_BINARY);
  _setmode(2, _O_BINARY);
  cp = GetConsoleOutputCP(); /* 0 without a console */
  if (cp != 0 && cp != CP_UTF8 && SetConsoleOutputCP(CP_UTF8)) {
    cs_win_saved_cp = cp;
    atexit(cs_win_restore_cp);
  }
}

/* ---- standard output --------------------------------------------------- */

static ptrdiff_t cs_os_write_stdout(const char* p, size_t n) {
  unsigned int chunk = n > 0x40000000u ? 0x40000000u : (unsigned int)n;
  return (ptrdiff_t)_write(1, p, chunk);
}

/* A real console (not a pipe, a file or NUL, which _isatty also reports):
 * print then flushes per line, as on a Linux terminal. */
static int cs_os_stdout_is_tty(void) {
  DWORD mode;
  HANDLE h = (HANDLE)_get_osfhandle(1);
  return h != INVALID_HANDLE_VALUE && GetConsoleMode(h, &mode) ? 1 : 0;
}

/* ---- clocks ---------------------------------------------------------------- */

/* Wall clock: 100 ns FILETIME ticks since 1601, shifted to the Unix epoch. */
static double cs_os_time(void) {
  FILETIME ft;
  ULARGE_INTEGER u;
  unsigned long long t;
  GetSystemTimePreciseAsFileTime(&ft);
  u.LowPart = ft.dwLowDateTime;
  u.HighPart = ft.dwHighDateTime;
  t = u.QuadPart - 116444736000000000ULL;
  return (double)(t / 10000000ULL) + (double)(t % 10000000ULL) * 1e-7;
}

/* Monotonic: the performance counter (never goes backwards). */
static double cs_os_clock(void) {
  static LARGE_INTEGER freq;
  LARGE_INTEGER c;
  if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
  QueryPerformanceCounter(&c);
  return (double)(c.QuadPart / freq.QuadPart) +
         (double)(c.QuadPart % freq.QuadPart) / (double)freq.QuadPart;
}

/* ---- files ------------------------------------------------------------------- */

/* UTF-8 -> UTF-16 (malloc'd); NULL with errno set when out of memory. */
static wchar_t* cs_win_widen(const char* s) {
  int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
  wchar_t* w;
  if (n <= 0) {
    errno = EINVAL;
    return NULL;
  }
  w = (wchar_t*)malloc((size_t)n * sizeof(wchar_t));
  if (w == NULL) {
    errno = ENOMEM;
    return NULL;
  }
  MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n);
  return w;
}

/* fopen with a UTF-8 path (the narrow fopen would use the ANSI code page).
 * Writing to an existing directory fails with EISDIR, as on Linux (Windows
 * itself reports EACCES). */
static FILE* cs_os_fopen(const char* utf8_path, const char* mode) {
  wchar_t wmode[8];
  wchar_t* wpath;
  FILE* f;
  int e;
  size_t i;
  for (i = 0; mode[i] != '\0' && i < 7u; i++)
    wmode[i] = (wchar_t)(unsigned char)mode[i];
  wmode[i] = L'\0';
  wpath = cs_win_widen(utf8_path);
  if (wpath == NULL) return NULL;
  f = _wfopen(wpath, wmode);
  e = errno;
  if (f == NULL && e == EACCES && mode[0] != 'r') {
    DWORD attrs = GetFileAttributesW(wpath);
    if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY))
      e = EISDIR;
  }
  free(wpath);
  errno = e;
  return f;
}

static long long cs_os_file_remaining(FILE* f) {
  struct _stat64 st;
  __int64 pos;
  if (_fstat64(_fileno(f), &st) != 0) return -1;
  if ((st.st_mode & _S_IFMT) != _S_IFREG) return -1;
  pos = _ftelli64(f);
  if (pos < 0) return -1;
  return (long long)st.st_size - (long long)pos;
}

static int cs_os_fseek(FILE* f, int64_t off, int whence) {
  return _fseeki64(f, (__int64)off, whence);
}

static int64_t cs_os_ftell(FILE* f) { return (int64_t)_ftelli64(f); }

static int cs_os_getc_unlocked(FILE* f) { return _getc_nolock(f); }

/* getdelim(…, '\n', …) — the CRT has none. One stream lock for the whole
 * line, then lock-free getc; NUL bytes inside the line are kept. */
static ptrdiff_t cs_os_getline(char** lb, size_t* lcap, FILE* f) {
  size_t len = 0;
  int c = EOF;
  _lock_file(f);
  for (;;) {
    c = _getc_nolock(f);
    if (c == EOF) break;
    if (len + 2u > *lcap) {
      size_t ncap = *lcap < 128u ? 128u : *lcap * 2u;
      char* np = (char*)realloc(*lb, ncap);
      if (np == NULL) {
        _unlock_file(f);
        errno = ENOMEM;
        return -1;
      }
      *lb = np;
      *lcap = ncap;
    }
    (*lb)[len++] = (char)c;
    if (c == '\n') break;
  }
  _unlock_file(f);
  if (len == 0u) return -1; /* EOF with nothing read */
  (*lb)[len] = '\0';
  return (ptrdiff_t)len;
}

/* _aligned_malloc blocks must be released with _aligned_free. */
static void* cs_os_aligned_alloc(size_t align, size_t sz) {
  return _aligned_malloc(sz, align);
}

static void cs_os_aligned_free(void* p) { _aligned_free(p); }

/* ---- HTTP builtins (not ported yet: SPEC §10) ------------------------------ */

/* The arguments were checked by the caller (§5.11.8); the result has the
 * documented connection-failure shape, status 0. */
static cs_value cs_http_perform(cs_value url, bool method_post,
                                cs_value body, cs_value headers, int line) {
  static const char msg[] =
      "0\nHTTP is not available on Windows yet (cstar v0.4)";
  cs_buf b;
  (void)url;
  (void)method_post;
  (void)body;
  (void)headers;
  b.p = NULL;
  b.len = 0;
  b.cap = 0;
  cs_buf_addn(&b, msg, sizeof msg - 1u, line);
  cs_buf_end(&b, line);
  return cs_text_from_buf(&b, line);
}
