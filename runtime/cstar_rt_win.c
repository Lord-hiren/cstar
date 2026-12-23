/* cstar_rt_win.c — the Windows half of the runtime's operating-system layer.
 *
 * Defines the cs_os_* functions declared near the top of cstar_rt.c (their
 * POSIX versions live there), plus cs_http_perform, the HTTP builtins'
 * WinHTTP client (libcurl on Linux), and the TCP builtins on Winsock. This file is not a translation unit of
 * its own: cstar_rt.c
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
#include <winsock2.h> /* TCP (SPEC §5.11.12); must come before <windows.h> */
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h> /* CommandLineToArgvW: args() (SPEC §5.11.10) */
#include <winhttp.h>

#include <fcntl.h>
#include <io.h>
#include <sys/stat.h>
#include <wchar.h>

/* ---- process start --------------------------------------------------- */

static UINT cs_win_saved_cp = 0; /* the console's code page before ours */

static void cs_win_restore_cp(void) {
  if (cs_win_saved_cp != 0) SetConsoleOutputCP(cs_win_saved_cp);
}

/* UTF-16 -> UTF-8 (malloc'd, NUL-terminated, length in *len); NULL when
 * out of memory. */
static char* cs_win_narrow(const wchar_t* w, size_t wn, size_t* len) {
  int n = 0;
  char* s;
  if (wn > 0u)
    n = WideCharToMultiByte(CP_UTF8, 0, w, (int)wn, NULL, 0, NULL, NULL);
  s = (char*)malloc((size_t)n + 1u);
  if (s == NULL) return NULL;
  if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, (int)wn, s, n, NULL, NULL);
  s[n] = '\0';
  if (len != NULL) *len = (size_t)n;
  return s;
}

/* args() (SPEC §5.11.10, §10): the narrow argv main() received is in the
 * ANSI code page and loses characters, so the arguments are read again from
 * the wide command line — split by CommandLineToArgvW, as the driver splits
 * its own (platform_win.cpp init_process) and as its append_quoted expects —
 * and stored as UTF-8 in place of argv. The strings live until exit. If any
 * step fails, the narrow argv stays. */
static void cs_win_utf8_argv(void) {
  int n = 0, i;
  LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &n);
  char** out;
  if (wargv == NULL) return;
  out = (char**)malloc(((size_t)n + 1u) * sizeof(char*));
  if (out == NULL) {
    LocalFree(wargv);
    return;
  }
  for (i = 0; i < n; i++) {
    out[i] = cs_win_narrow(wargv[i], wcslen(wargv[i]), NULL);
    if (out[i] == NULL) {
      while (i > 0) free(out[--i]);
      free(out);
      LocalFree(wargv);
      return;
    }
  }
  out[n] = NULL;
  LocalFree(wargv);
  cs_state_argc = n;
  cs_state_argv = out;
}

/* Binary std streams, so the program's bytes pass unchanged in both
 * directions; and a UTF-8 console code page while the program runs (print
 * writes UTF-8), restored at exit. cs_init calls this before it registers
 * the output flush, so at exit the flush runs first, then the restore. The
 * stored arguments become UTF-8 (cs_win_utf8_argv). */
static void cs_os_init(void) {
  UINT cp;
  cs_win_utf8_argv();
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

/* GetFinalPathNameByHandleW gives every part its on-disk case, so two real
 * paths compare byte for byte. Only disk files and folders have one: a
 * device name (CON, NUL, …) fails here. */
static char* cs_os_realpath(const char* utf8_path) {
  wchar_t* wpath = cs_win_widen(utf8_path);
  wchar_t* buf = NULL;
  HANDLE h;
  DWORD n, cap = MAX_PATH, err = 0;
  char* out = NULL;
  size_t skip = 0;
  if (wpath == NULL) {
    errno = ENOENT;
    return NULL;
  }
  h = CreateFileW(wpath, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                  OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
  free(wpath);
  if (h == INVALID_HANDLE_VALUE) {
    err = GetLastError();
    errno = err == ERROR_ACCESS_DENIED ? EACCES : ENOENT;
    return NULL;
  }
  if (GetFileType(h) != FILE_TYPE_DISK) {
    CloseHandle(h);
    errno = ENOENT;
    return NULL;
  }
  for (;;) {
    wchar_t* nb = (wchar_t*)realloc(buf, (size_t)cap * sizeof *buf);
    if (nb == NULL) break;
    buf = nb;
    n = GetFinalPathNameByHandleW(h, buf, cap, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
    if (n == 0) break;
    if (n < cap) {
      if (n >= 8u && wcsncmp(buf, L"\\\\?\\UNC\\", 8u) == 0) {
        skip = 6u; /* \\?\UNC\server\share → \\server\share */
        buf[6] = L'\\';
      } else if (n >= 4u && wcsncmp(buf, L"\\\\?\\", 4u) == 0) {
        skip = 4u;
      }
      out = cs_win_narrow(buf + skip, (size_t)n - skip, NULL);
      break;
    }
    cap = n + 1u;
  }
  CloseHandle(h);
  free(buf);
  if (out == NULL) errno = ENOENT;
  return out;
}

static int cs_os_file_info(const char* utf8_path, int64_t* size, int64_t* mtime) {
  struct _stat64 st;
  wchar_t* wpath = cs_win_widen(utf8_path);
  int r;
  if (wpath == NULL) return 0;
  r = _wstat64(wpath, &st);
  free(wpath);
  if (r != 0) return 0;
  if ((st.st_mode & _S_IFMT) == _S_IFDIR) return 2;
  if ((st.st_mode & _S_IFMT) != _S_IFREG) return 3;
  *size = (int64_t)st.st_size;
  *mtime = (int64_t)st.st_mtime;
  return 1;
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

/* sz bytes at a multiple of sz, or NULL: VirtualAlloc places every
 * reservation at a multiple of 64 KiB, the only size asked for. */
static void* cs_os_page_alloc(size_t sz) {
  return VirtualAlloc(NULL, sz, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
}

static void cs_os_page_free(void* p, size_t sz) {
  (void)sz;
  VirtualFree(p, 0, MEM_RELEASE);
}

/* ---- HTTP builtins: WinHTTP (SPEC §5.11.8, §10) ----------------------------
 *
 * The same contract as the libcurl client in cstar_rt.c: "STATUS\nBODY";
 * the caller's header lines (a trailing '\r' dropped, blank lines skipped),
 * then Content-Type: application/json for a POST with a text body and no
 * caller Content-Type, then Accept and User-Agent; redirects not followed;
 * no decompression; one session for the whole process, so connections are
 * pooled and reused. A failure before any body byte gives status 0 and
 * WinHTTP's error text; bytes already received are returned instead. */

#ifndef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
#define WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY 4
#endif
#ifndef WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL
#define WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL 133
#endif
#ifndef WINHTTP_PROTOCOL_FLAG_HTTP2
#define WINHTTP_PROTOCOL_FLAG_HTTP2 0x1
#endif
#ifndef WINHTTP_PROTOCOL_FLAG_HTTP3
#define WINHTTP_PROTOCOL_FLAG_HTTP3 0x2
#endif

static HINTERNET cs_win_http_session = NULL;

/* The process-wide session, opened on first use. No agent string: the
 * User-Agent is sent as a header, exactly as on Linux. Proxy settings are
 * Windows' (automatic where supported). 30 s for each of resolve, connect,
 * send and receive. HTTP/3 where Windows accepts it, else HTTP/2. */
static HINTERNET cs_win_http_get_session(void) {
  HINTERNET s;
  DWORD proto;
  if (cs_win_http_session != NULL) return cs_win_http_session;
  s = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                  WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (s == NULL)
    s = WinHttpOpen(NULL, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
  if (s == NULL) return NULL;
  WinHttpSetTimeouts(s, 30000, 30000, 30000, 30000);
  proto = WINHTTP_PROTOCOL_FLAG_HTTP2 | WINHTTP_PROTOCOL_FLAG_HTTP3;
  if (!WinHttpSetOption(s, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &proto,
                        sizeof proto)) {
    proto = WINHTTP_PROTOCOL_FLAG_HTTP2;
    WinHttpSetOption(s, WINHTTP_OPTION_ENABLE_HTTP_PROTOCOL, &proto,
                     sizeof proto);
  }
  cs_win_http_session = s;
  return s;
}

/* `n` UTF-8 bytes -> a malloc'd, NUL-terminated UTF-16 string. */
static wchar_t* cs_win_widen_n(const char* s, size_t n) {
  int wn = 0;
  wchar_t* w;
  if (n > 0u) {
    wn = MultiByteToWideChar(CP_UTF8, 0, s, (int)n, NULL, 0);
    if (wn <= 0) return NULL;
  }
  w = (wchar_t*)malloc(((size_t)wn + 1u) * sizeof(wchar_t));
  if (w == NULL) return NULL;
  if (wn > 0) MultiByteToWideChar(CP_UTF8, 0, s, (int)n, w, wn);
  w[wn] = L'\0';
  return w;
}

/* WinHTTP's own text for `err` (UTF-8, trailing whitespace and '.' kept as
 * Windows writes them except the final line break), appended to `b`. */
static void cs_win_http_error_text(cs_buf* b, DWORD err, int line) {
  wchar_t wmsg[512];
  char msg[1024];
  DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_HMODULE |
                               FORMAT_MESSAGE_FROM_SYSTEM |
                               FORMAT_MESSAGE_IGNORE_INSERTS,
                           GetModuleHandleW(L"winhttp.dll"), err, 0, wmsg,
                           (DWORD)(sizeof wmsg / sizeof wmsg[0]), NULL);
  int k = 0;
  while (n > 0 && (wmsg[n - 1] == L'\r' || wmsg[n - 1] == L'\n' ||
                   wmsg[n - 1] == L' '))
    n--;
  if (n > 0)
    k = WideCharToMultiByte(CP_UTF8, 0, wmsg, (int)n, msg, (int)sizeof msg,
                            NULL, NULL);
  if (k <= 0) k = snprintf(msg, sizeof msg, "WinHTTP error %lu", (unsigned long)err);
  cs_buf_addn(b, msg, (size_t)k, line);
}

/* Adds one header line ("Name: value", UTF-8) to the request; a line
 * WinHTTP rejects is skipped (libcurl would send it as it is). */
static void cs_win_http_add_header(HINTERNET req, const char* p, size_t n) {
  wchar_t* w = cs_win_widen_n(p, n);
  if (w == NULL) return;
  WinHttpAddRequestHeaders(req, w, (DWORD)-1L, WINHTTP_ADDREQ_FLAG_ADD);
  free(w);
}

static bool cs_win_http_is_content_type(const char* p, size_t n) {
  static const char ct[] = "content-type:";
  size_t i;
  if (n < sizeof ct - 1u) return false;
  for (i = 0; i < sizeof ct - 1u; i++) {
    char c = p[i];
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    if (c != ct[i]) return false;
  }
  return true;
}

static cs_value cs_http_perform(cs_value url, bool method_post,
                                cs_value body, cs_value headers, int line) {
  const bool post_with_body = method_post && body.tag != CS_NONE;
  HINTERNET session = cs_win_http_get_session();
  HINTERNET conn = NULL, req = NULL;
  wchar_t* wurl = NULL;
  wchar_t* host = NULL;
  wchar_t* object = NULL;
  URL_COMPONENTS uc;
  DWORD err = 0, status = 0;
  cs_buf rb, resp;
  char stbuf[24];
  int k;

  rb.p = NULL; rb.len = 0; rb.cap = 0;
  resp.p = NULL; resp.len = 0; resp.cap = 0;
  if (session == NULL) {
    err = GetLastError();
    goto done;
  }
  wurl = cs_win_widen_n(url.as.s.p, url.as.s.len);
  if (wurl == NULL) {
    err = ERROR_NOT_ENOUGH_MEMORY;
    goto done;
  }
  memset(&uc, 0, sizeof uc);
  uc.dwStructSize = sizeof uc;
  uc.dwSchemeLength = (DWORD)-1;
  uc.dwHostNameLength = (DWORD)-1;
  uc.dwUrlPathLength = (DWORD)-1;
  uc.dwExtraInfoLength = (DWORD)-1;
  if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) {
    err = GetLastError();
    goto done;
  }
  /* WinHTTP speaks HTTP only: an ftp:// (or other) URL would otherwise be
   * sent as an HTTP request to that scheme's port. */
  if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) {
    err = ERROR_WINHTTP_UNRECOGNIZED_SCHEME;
    goto done;
  }
  host = (wchar_t*)malloc(((size_t)uc.dwHostNameLength + 1u) * sizeof(wchar_t));
  object = (wchar_t*)malloc(((size_t)uc.dwUrlPathLength + uc.dwExtraInfoLength + 2u) *
                            sizeof(wchar_t));
  if (host == NULL || object == NULL) {
    err = ERROR_NOT_ENOUGH_MEMORY;
    goto done;
  }
  memcpy(host, uc.lpszHostName, uc.dwHostNameLength * sizeof(wchar_t));
  host[uc.dwHostNameLength] = L'\0';
  if (uc.dwUrlPathLength == 0) { /* "http://host" or "http://host?q" */
    object[0] = L'/';
    memcpy(object + 1, uc.lpszExtraInfo, uc.dwExtraInfoLength * sizeof(wchar_t));
    object[1 + uc.dwExtraInfoLength] = L'\0';
  } else { /* path and query are adjacent in the URL */
    memcpy(object, uc.lpszUrlPath,
           (uc.dwUrlPathLength + uc.dwExtraInfoLength) * sizeof(wchar_t));
    object[uc.dwUrlPathLength + uc.dwExtraInfoLength] = L'\0';
  }

  conn = WinHttpConnect(session, host, uc.nPort, 0);
  if (conn == NULL) {
    err = GetLastError();
    goto done;
  }
  req = WinHttpOpenRequest(conn, method_post ? L"POST" : L"GET", object, NULL,
                           WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                           uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0);
  if (req == NULL) {
    err = GetLastError();
    goto done;
  }
  {
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(req, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
  }
  { /* headers, in libcurl's order */
    bool have_ct = false;
    if (headers.tag == CS_STRING) {
      const char* p = headers.as.s.p;
      size_t len = headers.as.s.len, i = 0;
      while (i < len) {
        size_t j = i, e;
        while (j < len && p[j] != '\n') j++;
        e = j;
        if (e > i && p[e - 1] == '\r') e--;
        if (e > i) {
          if (cs_win_http_is_content_type(p + i, e - i)) have_ct = true;
          cs_win_http_add_header(req, p + i, e - i);
        }
        i = j + 1;
      }
    }
    if (post_with_body && !have_ct) {
      static const char dct[] = "Content-Type: application/json";
      cs_win_http_add_header(req, dct, sizeof dct - 1u);
    }
    {
      static const char acc[] = "Accept: application/json";
      static const char ua[] = "User-Agent: jev-pipeline/1.0 (cstar)";
      cs_win_http_add_header(req, acc, sizeof acc - 1u);
      cs_win_http_add_header(req, ua, sizeof ua - 1u);
    }
  }
  {
    LPVOID data = post_with_body ? (LPVOID)body.as.s.p : WINHTTP_NO_REQUEST_DATA;
    DWORD dlen = post_with_body ? (DWORD)body.as.s.len : 0;
    if (!WinHttpSendRequest(req, WINHTTP_NO_ADDITIONAL_HEADERS, 0, data, dlen,
                            dlen, 0) ||
        !WinHttpReceiveResponse(req, NULL)) {
      err = GetLastError();
      goto done;
    }
  }
  {
    DWORD sz = sizeof status;
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz,
                             WINHTTP_NO_HEADER_INDEX))
      status = 0;
  }
  for (;;) {
    DWORD avail = 0, got = 0;
    char chunk[16384];
    if (!WinHttpQueryDataAvailable(req, &avail)) {
      err = GetLastError();
      break;
    }
    if (avail == 0) break;
    if (avail > sizeof chunk) avail = sizeof chunk;
    if (!WinHttpReadData(req, chunk, avail, &got)) {
      err = GetLastError();
      break;
    }
    if (got == 0) break;
    cs_buf_addn(&resp, chunk, got, line);
  }

done:
  if (req != NULL) WinHttpCloseHandle(req);
  if (conn != NULL) WinHttpCloseHandle(conn);
  free(object);
  free(host);
  free(wurl);
  k = snprintf(stbuf, sizeof stbuf, "%lu", (unsigned long)status);
  cs_buf_addn(&rb, stbuf, (size_t)k, line);
  cs_buf_addc(&rb, '\n', line);
  if (err != 0 && resp.len == 0u) {
    cs_win_http_error_text(&rb, err, line);
  } else if (resp.len > 0u) {
    cs_buf_addn(&rb, resp.p, resp.len, line);
  }
  free(resp.p);
  cs_buf_end(&rb, line);
  return cs_text_from_buf(&rb, line);
}

/* ---- environment (env(), SPEC §5.11.10) -------------------------------- */

/* The variable from the wide environment, as UTF-8 — names are matched the
 * Windows way, without regard to case. GetEnvironmentVariableW returns 0
 * both for an unset variable and for an empty value; GetLastError tells
 * them apart. The value may change size between the two calls, so retry. */
static char* cs_os_getenv(const char* name, size_t* len) {
  wchar_t* wname = cs_win_widen(name);
  wchar_t* buf = NULL;
  DWORD cap = 0, got;
  char* out;
  if (wname == NULL) return NULL;
  for (;;) {
    SetLastError(ERROR_SUCCESS);
    got = GetEnvironmentVariableW(wname, buf, cap);
    if (got == 0) {
      if (GetLastError() == ERROR_ENVVAR_NOT_FOUND) {
        free(buf);
        free(wname);
        return NULL;
      }
      break; /* set, and empty */
    }
    if (got < cap) break; /* fitted: got is the length without the NUL */
    free(buf);
    cap = got; /* got is the size needed, NUL included */
    buf = (wchar_t*)malloc((size_t)cap * sizeof(wchar_t));
    if (buf == NULL) {
      free(wname);
      cs_runtime_error(0, "out of memory");
    }
  }
  out = cs_win_narrow(buf != NULL ? buf : L"", got, len);
  free(buf);
  free(wname);
  if (out == NULL) cs_runtime_error(0, "out of memory");
  return out;
}

/* ---- extern libraries (SPEC §15.4) ------------------------------------------ */

/* LoadLibraryExW searches the program's folder and System32
 * (LOAD_LIBRARY_SEARCH_DEFAULT_DIRS) — never the current folder or PATH. A
 * name with a folder part is a full path (the driver made relative ones
 * absolute), so its own folder is searched for its dependencies too. The
 * loader wants backslashes in a path. */
static void* cs_os_lib_open(const char* utf8_name) {
  DWORD flags = LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
  wchar_t* w = cs_win_widen(utf8_name);
  wchar_t* q;
  HMODULE h;
  if (w == NULL) return NULL;
  for (q = w; *q != L'\0'; q++) {
    if (*q == L'/') *q = L'\\';
    if (*q == L'\\') flags |= LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR;
  }
  h = LoadLibraryExW(w, NULL, flags);
  free(w);
  return (void*)h;
}

/* GetProcAddress returns a function pointer type; memcpy carries it into a
 * void* without a cast between function and object pointers. */
static void* cs_os_lib_sym(void* handle, const char* name) {
  FARPROC f = GetProcAddress((HMODULE)handle, name);
  void* p;
  memcpy(&p, &f, sizeof p);
  return p;
}

/* ---- other-process memory (SPEC §15.6) ---------------------------------- */

static int cs_os_proc_open(int64_t pid, void** h) {
  HANDLE p = OpenProcess(PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION |
                             PROCESS_QUERY_LIMITED_INFORMATION,
                         FALSE, (DWORD)pid);
  *h = NULL;
  if (p == NULL)
    return GetLastError() == ERROR_ACCESS_DENIED ? CS_PROC_DENIED : CS_PROC_NOSUCH;
  *h = (void*)p;
  return CS_PROC_OK;
}

static int cs_os_proc_read(void* h, int64_t pid, uint64_t addr, void* dst, size_t n) {
  SIZE_T got = 0;
  (void)pid;
  if (ReadProcessMemory((HANDLE)h, (LPCVOID)(uintptr_t)addr, dst, (SIZE_T)n, &got) &&
      got == (SIZE_T)n)
    return CS_PROC_OK;
  return GetLastError() == ERROR_ACCESS_DENIED ? CS_PROC_DENIED : CS_PROC_FAULT;
}

static int cs_os_proc_write(void* h, int64_t pid, uint64_t addr, const void* src,
                            size_t n) {
  SIZE_T put = 0;
  (void)pid;
  if (WriteProcessMemory((HANDLE)h, (LPVOID)(uintptr_t)addr, src, (SIZE_T)n, &put) &&
      put == (SIZE_T)n)
    return CS_PROC_OK;
  return GetLastError() == ERROR_ACCESS_DENIED ? CS_PROC_DENIED : CS_PROC_FAULT;
}

static void cs_os_proc_close(void* h) {
  if (h != NULL) CloseHandle((HANDLE)h);
}

/* ---- TCP (SPEC §5.11.12), Winsock ------------------------------------------ *
 * Winsock starts at the first TCP call. Sockets are non-blocking from birth
 * (Windows has no MSG_DONTWAIT) and not inherited; every wait is a select()
 * on the one socket (WSAPoll misses failed connects on older Windows 10). */

#ifndef WSA_FLAG_NO_HANDLE_INHERIT
#define WSA_FLAG_NO_HANDLE_INHERIT 0x80
#endif

static bool cs_win_net_up = false;

static void cs_win_net_init(void) {
  WSADATA wd;
  if (!cs_win_net_up && WSAStartup(MAKEWORD(2, 2), &wd) == 0) cs_win_net_up = true;
}

static int cs_net_map_wsa(int e) {
  switch (e) {
    case WSAECONNREFUSED: return CS_NET_REFUSED;
    case WSAECONNRESET:
    case WSAECONNABORTED:
    case WSAESHUTDOWN:
    case WSAENETRESET: return CS_NET_RESET;
    case WSAETIMEDOUT: return CS_NET_TIMEDOUT;
    case WSAENETUNREACH:
    case WSAENETDOWN: return CS_NET_NETUNREACH;
    case WSAEHOSTUNREACH:
    case WSAEHOSTDOWN: return CS_NET_HOSTUNREACH;
    case WSAEADDRINUSE: return CS_NET_INUSE;
    case WSAEADDRNOTAVAIL: return CS_NET_ADDRNOTAVAIL;
    case WSAEACCES: return CS_NET_ACCES;
    case WSAEMFILE: return CS_NET_MFILE;
    default: return CS_NET_OTHER;
  }
}

static int cs_net_fail(int* oserr) {
  *oserr = WSAGetLastError();
  return cs_net_map_wsa(*oserr);
}

static int cs_net_to_sa(const cs_netaddr* a, struct sockaddr_storage* ss) {
  memset(ss, 0, sizeof *ss);
  if (a->fam == 6) {
    struct sockaddr_in6* s6 = (struct sockaddr_in6*)ss;
    s6->sin6_family = AF_INET6;
    s6->sin6_port = htons(a->port);
    memcpy(&s6->sin6_addr, a->a, 16u);
    return (int)sizeof *s6;
  } else {
    struct sockaddr_in* s4 = (struct sockaddr_in*)ss;
    s4->sin_family = AF_INET;
    s4->sin_port = htons(a->port);
    memcpy(&s4->sin_addr, a->a, 4u);
    return (int)sizeof *s4;
  }
}

static void cs_net_from_sa(const struct sockaddr* sa, cs_netaddr* a) {
  memset(a, 0, sizeof *a);
  if (sa->sa_family == AF_INET6) {
    const struct sockaddr_in6* s6 = (const struct sockaddr_in6*)sa;
    a->fam = 6;
    memcpy(a->a, &s6->sin6_addr, 16u);
    a->port = ntohs(s6->sin6_port);
  } else if (sa->sa_family == AF_INET) {
    const struct sockaddr_in* s4 = (const struct sockaddr_in*)sa;
    a->fam = 4;
    memcpy(a->a, &s4->sin_addr, 4u);
    a->port = ntohs(s4->sin_port);
  }
}

static void cs_net_name(SOCKET s, bool peer, cs_netaddr* a) {
  struct sockaddr_storage ss;
  int sl = (int)sizeof ss;
  memset(a, 0, sizeof *a);
  if ((peer ? getpeername(s, (struct sockaddr*)&ss, &sl)
            : getsockname(s, (struct sockaddr*)&ss, &sl)) == 0)
    cs_net_from_sa((const struct sockaddr*)&ss, a);
}

/* 'r' read, 'w' write, 'c' connect (write or failure): 1 ready, 0 timed out. */
static int cs_net_wait(SOCKET s, char what, double deadline) {
  for (;;) {
    fd_set rs, ws, es;
    struct timeval tv, *tvp = NULL;
    int r;
    if (deadline >= 0) {
      double left = deadline - cs_os_clock();
      if (left <= 0) return 0;
      if (left > 1e8) left = 1e8;
      tv.tv_sec = (long)left;
      tv.tv_usec = (long)((left - (double)tv.tv_sec) * 1e6) + 1;
      if (tv.tv_usec >= 1000000) {
        tv.tv_sec++;
        tv.tv_usec -= 1000000;
      }
      tvp = &tv;
    }
    FD_ZERO(&rs);
    FD_ZERO(&ws);
    FD_ZERO(&es);
    if (what == 'r') FD_SET(s, &rs);
    if (what != 'r') FD_SET(s, &ws);
    if (what == 'c') FD_SET(s, &es);
    r = select(0, &rs, &ws, &es, tvp);
    if (r != 0) return 1; /* ready, or an error the operation reports */
  }
}

static double cs_net_deadline(double timeout) {
  return timeout < 0 ? -1.0 : cs_os_clock() + timeout;
}

static int cs_os_net_resolve(const char* host, bool passive, cs_netaddr* out, int max) {
  ADDRINFOW hints, *res = NULL, *ai;
  wchar_t* wh;
  int n = 0, r;
  cs_win_net_init();
  wh = cs_win_widen(host);
  if (wh == NULL) return 0;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = passive ? AI_PASSIVE : 0;
  r = GetAddrInfoW(wh, NULL, &hints, &res);
  free(wh);
  if (r != 0) return 0;
  for (ai = res; ai != NULL && n < max; ai = ai->ai_next)
    if (ai->ai_family == AF_INET || ai->ai_family == AF_INET6)
      cs_net_from_sa(ai->ai_addr, &out[n++]);
  FreeAddrInfoW(res);
  return n;
}

static SOCKET cs_net_socket(int fam, int* oserr) {
  u_long one = 1;
  SOCKET s;
  cs_win_net_init();
  s = WSASocketW(fam == 6 ? AF_INET6 : AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0,
                 WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
  if (s == INVALID_SOCKET) {
    *oserr = WSAGetLastError();
    return s;
  }
  if (ioctlsocket(s, FIONBIO, &one) != 0) {
    *oserr = WSAGetLastError();
    closesocket(s);
    return INVALID_SOCKET;
  }
  return s;
}

static int cs_os_net_connect(const cs_netaddr* a, double timeout, intptr_t* h,
                             cs_netaddr* local, int* oserr) {
  struct sockaddr_storage ss;
  int sl = cs_net_to_sa(a, &ss);
  double deadline = cs_net_deadline(timeout);
  SOCKET s = cs_net_socket(a->fam, oserr);
  if (s == INVALID_SOCKET) return cs_net_map_wsa(*oserr);
  if (connect(s, (struct sockaddr*)&ss, sl) != 0) {
    int err = 0, el = (int)sizeof err;
    if (WSAGetLastError() != WSAEWOULDBLOCK) {
      int r = cs_net_fail(oserr);
      closesocket(s);
      return r;
    }
    if (!cs_net_wait(s, 'c', deadline)) {
      closesocket(s);
      *oserr = WSAETIMEDOUT;
      return CS_NET_TIMEDOUT;
    }
    if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &el) != 0) err = WSAGetLastError();
    if (err != 0) {
      closesocket(s);
      *oserr = err;
      return cs_net_map_wsa(err);
    }
  }
  cs_net_name(s, false, local);
  *h = (intptr_t)s;
  return CS_NET_OK;
}

static int cs_os_net_listen(const cs_netaddr* a, int backlog, intptr_t* h,
                            cs_netaddr* bound, int* oserr) {
  struct sockaddr_storage ss;
  int sl = cs_net_to_sa(a, &ss);
  BOOL one = TRUE;
  DWORD v6only = 1;
  SOCKET s = cs_net_socket(a->fam, oserr);
  if (s == INVALID_SOCKET) return cs_net_map_wsa(*oserr);
  (void)setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&one, (int)sizeof one);
  if (a->fam == 6)
    (void)setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&v6only, (int)sizeof v6only);
  if (bind(s, (struct sockaddr*)&ss, sl) != 0 || listen(s, backlog) != 0) {
    int r = cs_net_fail(oserr);
    closesocket(s);
    return r;
  }
  cs_net_name(s, false, bound);
  *h = (intptr_t)s;
  return CS_NET_OK;
}

static int cs_os_net_accept(intptr_t lh, double timeout, intptr_t* h, cs_netaddr* local,
                            cs_netaddr* peer, int* oserr) {
  double deadline = cs_net_deadline(timeout);
  for (;;) {
    SOCKET s = accept((SOCKET)lh, NULL, NULL);
    if (s != INVALID_SOCKET) {
      u_long one = 1;
      (void)SetHandleInformation((HANDLE)s, HANDLE_FLAG_INHERIT, 0);
      (void)ioctlsocket(s, FIONBIO, &one); /* inherited from the listener too */
      cs_net_name(s, false, local);
      cs_net_name(s, true, peer);
      *h = (intptr_t)s;
      return CS_NET_OK;
    }
    if (WSAGetLastError() == WSAECONNRESET) continue; /* gone before accept */
    if (WSAGetLastError() != WSAEWOULDBLOCK) return cs_net_fail(oserr);
    if (!cs_net_wait((SOCKET)lh, 'r', deadline)) {
      *oserr = WSAETIMEDOUT;
      return CS_NET_TIMEDOUT;
    }
  }
}

#define CS_NET_SEND_CHUNK (64 * 1024)

static int cs_os_net_send(intptr_t h, const char* p, size_t n, double timeout, int* oserr) {
  double deadline = cs_net_deadline(timeout);
  while (n > 0) {
    /* Winsock accepts a whole non-blocking send() whenever the bytes it already holds are
       below SO_SNDBUF, however large the request: one 64 MiB call to a peer that never reads
       "succeeds" at once and no timeout can happen (seen in CI, bi_tcp_errors). Small calls
       make the buffer limit apply as on POSIX, so a full peer blocks and times out. */
    int chunk = n > (size_t)CS_NET_SEND_CHUNK ? CS_NET_SEND_CHUNK : (int)n;
    int w = send((SOCKET)h, p, chunk, 0);
    if (w != SOCKET_ERROR) {
      p += w;
      n -= (size_t)w;
      continue;
    }
    if (WSAGetLastError() != WSAEWOULDBLOCK) return cs_net_fail(oserr);
    if (!cs_net_wait((SOCKET)h, 'w', deadline)) {
      *oserr = WSAETIMEDOUT;
      return CS_NET_TIMEDOUT;
    }
  }
  return CS_NET_OK;
}

static int cs_os_net_recv(intptr_t h, char* p, size_t n, double timeout, size_t* got,
                          int* oserr) {
  double deadline = cs_net_deadline(timeout);
  int chunk = n > (size_t)(1 << 30) ? (1 << 30) : (int)n;
  for (;;) {
    int r = recv((SOCKET)h, p, chunk, 0);
    if (r != SOCKET_ERROR) {
      *got = (size_t)r;
      return CS_NET_OK;
    }
    if (WSAGetLastError() != WSAEWOULDBLOCK) return cs_net_fail(oserr);
    if (!cs_net_wait((SOCKET)h, 'r', deadline)) {
      *oserr = WSAETIMEDOUT;
      return CS_NET_TIMEDOUT;
    }
  }
}

static void cs_os_net_shutdown(intptr_t h) { (void)shutdown((SOCKET)h, SD_SEND); }

static void cs_os_net_close(intptr_t h) { (void)closesocket((SOCKET)h); }

static size_t cs_os_net_ntop(const cs_netaddr* a, char* out, size_t cap) {
  if (a->fam == 0 ||
      inet_ntop(a->fam == 6 ? AF_INET6 : AF_INET, (void*)a->a, out, cap) == NULL) {
    out[0] = '\0';
    return 0;
  }
  return strlen(out);
}

/* SPEC §5.11.13: sends what Winsock takes now, in CS_NET_SEND_CHUNK calls
 * (see cs_os_net_send: a bigger call would be taken whole). */
static int cs_os_net_send_some(intptr_t h, const char* p, size_t n, size_t* sent,
                               int* oserr) {
  size_t done = 0;
  while (done < n) {
    size_t left = n - done;
    int chunk = left > (size_t)CS_NET_SEND_CHUNK ? CS_NET_SEND_CHUNK : (int)left;
    int w = send((SOCKET)h, p + done, chunk, 0);
    if (w != SOCKET_ERROR) {
      done += (size_t)w;
      continue;
    }
    if (WSAGetLastError() == WSAEWOULDBLOCK) break;
    *sent = done;
    return cs_net_fail(oserr);
  }
  *sent = done;
  return CS_NET_OK;
}

/* SPEC §5.11.13: WSAPoll over the entries' current events (no kernel-side
 * set to keep in step, so registering is a no-op). */
static int cs_os_loop_set(intptr_t h, cs_loop_ent* e, unsigned old_ev, unsigned new_ev) {
  (void)h;
  (void)e;
  (void)old_ev;
  (void)new_ev;
  return 0;
}

static WSAPOLLFD* cs_lp_pfd = NULL;
static cs_loop_ent** cs_lp_pent = NULL;
static size_t cs_lp_pcap = 0;

static int cs_os_loop_wait(cs_loop_ent* const* ents, size_t n, double timeout,
                           cs_loop_ready* out, size_t cap, size_t* nready, int* oserr) {
  size_t i, k = 0, m = 0;
  int ms, r;
  *nready = 0;
  if (n > cs_lp_pcap) {
    WSAPOLLFD* np = (WSAPOLLFD*)realloc(cs_lp_pfd, n * sizeof *np);
    cs_loop_ent** ne;
    if (np == NULL) cs_runtime_error(cs_lp_line, "out of memory");
    cs_lp_pfd = np;
    ne = (cs_loop_ent**)realloc(cs_lp_pent, n * sizeof *ne);
    if (ne == NULL) cs_runtime_error(cs_lp_line, "out of memory");
    cs_lp_pent = ne;
    cs_lp_pcap = n;
  }
  for (i = 0; i < n; i++) {
    const cs_loop_ent* e = ents[i];
    if (e->os_ev == 0) continue;
    cs_lp_pfd[k].fd = (SOCKET)e->o->as.sock.h;
    cs_lp_pfd[k].events = (SHORT)(((e->os_ev & CS_EV_R) ? POLLRDNORM : 0) |
                                  ((e->os_ev & CS_EV_W) ? POLLWRNORM : 0));
    cs_lp_pfd[k].revents = 0;
    cs_lp_pent[k] = ents[i];
    k++;
  }
  /* rounded up, so a timer is due when the wait ends (no early spin) */
  ms = timeout < 0 ? -1 : timeout > 2e6 ? 2000000000 : (int)ceil(timeout * 1000.0);
  if (k == 0) { /* timers only */
    if (ms > 0) Sleep((DWORD)ms);
    return CS_NET_OK;
  }
  r = WSAPoll(cs_lp_pfd, (ULONG)k, ms);
  if (r == SOCKET_ERROR) {
    if (WSAGetLastError() == WSAEINTR) return CS_NET_OK; /* the caller turns again */
    return cs_net_fail(oserr); /* SPEC §5.11.13: run_loop() raises it, never spins */
  }
  if (r == 0) return CS_NET_OK;
  for (i = 0; i < k && m < cap; i++) {
    SHORT f = cs_lp_pfd[i].revents;
    unsigned ev = 0;
    if (f == 0) continue;
    if (f & (POLLRDNORM | POLLHUP | POLLERR | POLLNVAL)) ev |= CS_EV_R;
    if (f & (POLLWRNORM | POLLHUP | POLLERR)) ev |= CS_EV_W;
    out[m].e = cs_lp_pent[i];
    out[m].ev = ev;
    m++;
  }
  *nready = m;
  return CS_NET_OK;
}
