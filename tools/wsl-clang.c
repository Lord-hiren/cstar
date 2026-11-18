/* tools/wsl-clang.c — a TEST-ONLY clang.exe for Windows that forwards to the
 * llvm-mingw cross compiler inside WSL.
 *
 * Why: `cstar.exe run` needs a C compiler on PATH. Until the SDK bundles a
 * Windows clang (v0.4 Phase 7), this stand-in lets the native Windows driver
 * run its whole real path — gen.c in %TEMP%, the runtime object cache in
 * %LOCALAPPDATA%, linking, running the program as a child, exit codes and
 * cleanup — while the compiler itself runs in WSL. Nothing is installed on
 * Windows: `make test-windows` builds it as build-win/wsl-clang/clang.exe
 * and tests/run_tests_windows.sh puts that folder first on PATH.
 *
 * What it does: takes its UTF-16 command line, rewrites every Windows
 * drive path ("C:\x\y", "C:/x/y", also after -I / -L) to the WSL form
 * ("/mnt/c/x/y"), runs
 *     wsl.exe -d <distro> -e <compiler> <arguments...>
 * with the same stdin/stdout/stderr, and exits with the compiler's exit
 * code. Defaults: distro Ubuntu-24.04, compiler
 * /root/toolchains/llvm-mingw/bin/x86_64-w64-mingw32-clang; override with
 * CSTAR_WSL_DISTRO, CSTAR_WSL_CLANG and CSTAR_WSL_EXE (the wsl.exe path).
 */
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shellapi.h>

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

/* A growable UTF-16 string. */
typedef struct {
  wchar_t* p;
  size_t len, cap;
} wbuf;

static void wb_addn(wbuf* b, const wchar_t* s, size_t n) {
  if (b->len + n + 1 > b->cap) {
    size_t cap = b->cap ? b->cap : 256;
    while (b->len + n + 1 > cap) cap *= 2;
    b->p = (wchar_t*)realloc(b->p, cap * sizeof(wchar_t));
    if (b->p == NULL) ExitProcess(127);
    b->cap = cap;
  }
  memcpy(b->p + b->len, s, n * sizeof(wchar_t));
  b->len += n;
  b->p[b->len] = L'\0';
}

static void wb_add(wbuf* b, const wchar_t* s) { wb_addn(b, s, wcslen(s)); }

static void wb_addc(wbuf* b, wchar_t c) { wb_addn(b, &c, 1); }

static int is_drive_path(const wchar_t* s) {
  return ((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'a' && s[0] <= L'z')) &&
         s[1] == L':' && (s[2] == L'\\' || s[2] == L'/');
}

/* `arg` with a drive path (bare, or after -I / -L) in WSL form. */
static void translate(wbuf* out, const wchar_t* arg) {
  const wchar_t* rest = arg;
  if ((arg[0] == L'-' && (arg[1] == L'I' || arg[1] == L'L')) &&
      is_drive_path(arg + 2)) {
    wb_addn(out, arg, 2);
    rest = arg + 2;
  }
  if (!is_drive_path(rest)) {
    wb_add(out, rest);
    return;
  }
  wb_add(out, L"/mnt/");
  wb_addc(out, (wchar_t)(rest[0] | 0x20)); /* the drive letter, lower case */
  for (rest += 2; *rest != L'\0'; ++rest) wb_addc(out, *rest == L'\\' ? L'/' : *rest);
}

/* Appends `arg` quoted so that wsl.exe's command-line parser reads it back
 * unchanged (the C runtime's rules: backslashes double only before a quote). */
static void append_quoted(wbuf* cmd, const wchar_t* arg) {
  size_t i;
  if (arg[0] != L'\0' && wcspbrk(arg, L" \t\n\v\"") == NULL) {
    wb_add(cmd, arg);
    return;
  }
  wb_addc(cmd, L'"');
  for (i = 0;; ++i) {
    size_t backslashes = 0;
    while (arg[i] == L'\\') {
      ++i;
      ++backslashes;
    }
    if (arg[i] == L'\0') {
      while (backslashes--) wb_add(cmd, L"\\\\");
      break;
    }
    if (arg[i] == L'"') {
      while (backslashes--) wb_add(cmd, L"\\\\");
      wb_add(cmd, L"\\\"");
    } else {
      while (backslashes--) wb_addc(cmd, L'\\');
      wb_addc(cmd, arg[i]);
    }
  }
  wb_addc(cmd, L'"');
}

/* An environment variable, or `fallback` when it is unset or empty. */
static const wchar_t* env_or(const wchar_t* name, const wchar_t* fallback,
                             wchar_t* buf, DWORD cap) {
  DWORD n = GetEnvironmentVariableW(name, buf, cap);
  return (n > 0 && n < cap) ? buf : fallback;
}

int main(void) {
  int argc = 0, i;
  wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  wchar_t distro_b[256], clang_b[1024], wsl_b[MAX_PATH + 16], sysdir[MAX_PATH];
  const wchar_t *distro, *clang, *wsl;
  wbuf cmd = {NULL, 0, 0}, tmp = {NULL, 0, 0};
  STARTUPINFOW si;
  PROCESS_INFORMATION pi;
  DWORD code = 1;
  HANDLE dup[3] = {NULL, NULL, NULL};
  const DWORD ids[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};

  if (argv == NULL) return 127;
  if (GetSystemDirectoryW(sysdir, MAX_PATH) == 0) wcscpy(sysdir, L"C:\\Windows\\System32");
  wcscpy(wsl_b, sysdir);
  wcscat(wsl_b, L"\\wsl.exe");
  distro = env_or(L"CSTAR_WSL_DISTRO", L"Ubuntu-24.04", distro_b, 256);
  clang = env_or(L"CSTAR_WSL_CLANG",
                 L"/root/toolchains/llvm-mingw/bin/x86_64-w64-mingw32-clang",
                 clang_b, 1024);
  {
    static wchar_t wsl_env[MAX_PATH + 16];
    wsl = env_or(L"CSTAR_WSL_EXE", wsl_b, wsl_env, MAX_PATH + 16);
  }

  append_quoted(&cmd, wsl);
  wb_add(&cmd, L" -d ");
  append_quoted(&cmd, distro);
  wb_add(&cmd, L" -e ");
  append_quoted(&cmd, clang);
  for (i = 1; i < argc; ++i) {
    tmp.len = 0;
    wb_add(&tmp, L"");
    translate(&tmp, argv[i]);
    wb_addc(&cmd, L' ');
    append_quoted(&cmd, tmp.p);
  }

  memset(&si, 0, sizeof si);
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  for (i = 0; i < 3; ++i) {
    HANDLE h = GetStdHandle(ids[i]);
    if (h != NULL && h != INVALID_HANDLE_VALUE &&
        !DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &dup[i], 0,
                         TRUE, DUPLICATE_SAME_ACCESS))
      dup[i] = NULL;
  }
  si.hStdInput = dup[0];
  si.hStdOutput = dup[1];
  si.hStdError = dup[2];
  if (!CreateProcessW(wsl, cmd.p, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi))
    return 127;
  for (i = 0; i < 3; ++i)
    if (dup[i] != NULL) CloseHandle(dup[i]);
  CloseHandle(pi.hThread);
  WaitForSingleObject(pi.hProcess, INFINITE);
  if (!GetExitCodeProcess(pi.hProcess, &code)) code = 1;
  CloseHandle(pi.hProcess);
  LocalFree(argv);
  return (int)code;
}
