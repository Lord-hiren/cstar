// src/platform_win.cpp — the Windows (Win32) implementation of
// src/platform.h. The only file in the driver that includes Windows headers.
//
// Strings cross the interface as UTF-8 and are converted to UTF-16 at every
// Win32 call. Win32 error codes are mapped to errno values, so the driver's
// messages (strerror(errno)) read the same as on Linux.
#include "platform.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <fcntl.h>
#include <io.h>

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cstar {
namespace platform {

namespace {

// ---- UTF-8 <-> UTF-16 ----------------------------------------------------------

std::wstring widen(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                              nullptr, 0);
  if (n <= 0) return std::wstring();
  std::wstring w(static_cast<std::size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &w[0],
                      n);
  return w;
}

// A path for the file functions. Windows limits one to 260 characters unless it
// is absolute and starts with "\\?\" (then nothing in it is interpreted, so it is
// made absolute first). Short paths stay as they are.
std::wstring widen_path(const std::string& path) {
  const std::wstring w = widen(path);
  if (w.size() < 200 || w.compare(0, 4, L"\\\\?\\") == 0) return w;
  const DWORD n = GetFullPathNameW(w.c_str(), 0, nullptr, nullptr);
  if (n == 0) return w;
  std::wstring full(n, L'\0');
  const DWORD got = GetFullPathNameW(w.c_str(), n, &full[0], nullptr);
  if (got == 0 || got >= n) return w;
  full.resize(got);
  if (full.compare(0, 2, L"\\\\") == 0)
    return L"\\\\?\\UNC\\" + full.substr(2);
  return L"\\\\?\\" + full;
}

std::string narrow(const wchar_t* w, std::size_t len) {
  if (len == 0) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(len), nullptr, 0,
                              nullptr, nullptr);
  if (n <= 0) return std::string();
  std::string s(static_cast<std::size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w, static_cast<int>(len), &s[0], n, nullptr,
                      nullptr);
  return s;
}

std::string narrow(const std::wstring& w) { return narrow(w.data(), w.size()); }

// ---- Win32 errors -> errno -------------------------------------------------------

int errno_from_win32(DWORD e) {
  switch (e) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_DRIVE:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
    case ERROR_BAD_NETPATH:
    case ERROR_BAD_NET_NAME:
    case ERROR_NOT_READY:
    case ERROR_DIRECTORY:  // "the directory name is invalid"
      return ENOENT;
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
    case ERROR_LOCK_VIOLATION:
    case ERROR_WRITE_PROTECT:
      return EACCES;
    case ERROR_ALREADY_EXISTS:
    case ERROR_FILE_EXISTS:
      return EEXIST;
    case ERROR_NOT_ENOUGH_MEMORY:
    case ERROR_OUTOFMEMORY:
      return ENOMEM;
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL:
      return ENOSPC;
    case ERROR_DIR_NOT_EMPTY:
      return ENOTEMPTY;
    case ERROR_FILENAME_EXCED_RANGE:
      return ENAMETOOLONG;
    case ERROR_BAD_EXE_FORMAT:
    case ERROR_EXE_MARKED_INVALID:
    case ERROR_EXE_MACHINE_TYPE_MISMATCH:
      return ENOEXEC;
    case ERROR_TOO_MANY_OPEN_FILES:
      return EMFILE;
    default:
      return EIO;
  }
}

void set_errno_from_last_error() { errno = errno_from_win32(GetLastError()); }

bool is_sep(char c) { return c == '/' || c == '\\'; }

bool is_drive_letter(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

DWORD attributes(const std::string& path) {
  return GetFileAttributesW(widen_path(path).c_str());
}

// Opens `path` for `access` (any sharing; directories too) to test it.
bool can_open(const std::string& path, DWORD access) {
  HANDLE h = CreateFileW(widen_path(path).c_str(), access,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                         nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  CloseHandle(h);
  return true;
}

// ---- the console code page --------------------------------------------------

UINT g_saved_output_cp = 0;

void restore_console_output_cp() {
  if (g_saved_output_cp != 0) SetConsoleOutputCP(g_saved_output_cp);
}

}  // namespace

// ---- process start ------------------------------------------------------------

// UTF-8 arguments from the UTF-16 command line (the narrow argv is in the
// ANSI code page and loses characters). stdout/stderr switch to binary mode
// so "\n" is written as is, like on Linux; a console shows the UTF-8 output
// correctly while the driver (and the program it runs) is alive, and gets
// its code page back at exit.
std::vector<std::string> init_process(int argc, char** argv) {
  std::vector<std::string> out;
  int n = 0;
  LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &n);
  if (wargv != nullptr) {
    for (int i = 0; i < n; ++i) out.push_back(narrow(wargv[i], wcslen(wargv[i])));
    LocalFree(wargv);
  } else {
    out.assign(argv, argv + argc);
  }
  _setmode(_fileno(stdout), _O_BINARY);
  _setmode(_fileno(stderr), _O_BINARY);
  UINT cp = GetConsoleOutputCP();  // 0 without a console
  if (cp != 0 && cp != CP_UTF8 && SetConsoleOutputCP(CP_UTF8)) {
    g_saved_output_cp = cp;
    std::atexit(restore_console_output_cp);
  }
  return out;
}

// ---- path conventions -----------------------------------------------------------

char path_list_separator() { return ';'; }

bool is_path_separator(char c) { return is_sep(c); }

// "C:\x" / "C:/x", "\\server\share" and "\x" (the current drive's root).
// A drive-relative "C:x" is not absolute.
bool is_absolute_path(const std::string& path) {
  if (path.empty()) return false;
  if (is_sep(path[0])) return true;
  return path.size() >= 3 && is_drive_letter(path[0]) && path[1] == ':' &&
         is_sep(path[2]);
}

const char* exe_suffix() { return ".exe"; }

bool get_env(const char* name, std::string& value) {
  std::wstring wname = widen(name);
  DWORD n = GetEnvironmentVariableW(wname.c_str(), nullptr, 0);
  if (n == 0) return false;  // not set
  std::wstring buf(n, L'\0');
  DWORD got = GetEnvironmentVariableW(wname.c_str(), &buf[0], n);
  if (got >= n) return false;  // changed between the calls
  buf.resize(got);
  value = narrow(buf);
  return true;
}

// ---- files and directories --------------------------------------------------

bool read_file(const std::string& path, std::string& out) {
  std::wstring w = widen_path(path);
  DWORD attrs = GetFileAttributesW(w.c_str());
  if (attrs == INVALID_FILE_ATTRIBUTES) {
    set_errno_from_last_error();
    return false;
  }
  if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
    errno = EISDIR;
    return false;
  }
  HANDLE h = CreateFileW(w.c_str(), GENERIC_READ,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    set_errno_from_last_error();
    return false;
  }
  if (GetFileType(h) != FILE_TYPE_DISK) {  // a device such as NUL or CON
    CloseHandle(h);
    errno = EINVAL;
    return false;
  }
  std::vector<char> buf(65536);
  for (;;) {
    DWORD n = 0;
    if (!ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr)) {
      int e = errno_from_win32(GetLastError());
      CloseHandle(h);
      errno = e;
      return false;
    }
    if (n == 0) break;
    out.append(buf.data(), n);
  }
  CloseHandle(h);
  return true;
}

static bool write_created(const std::string& path, DWORD how, DWORD flags,
                          const void* data, std::size_t len) {
  const std::wstring w = widen_path(path);
  HANDLE h = CreateFileW(w.c_str(), GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, how,
                         FILE_ATTRIBUTE_NORMAL | flags, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    set_errno_from_last_error();
    return false;
  }
  const char* p = static_cast<const char*>(data);
  std::size_t left = len;
  while (left > 0) {
    DWORD chunk = left > (1u << 30) ? (1u << 30) : static_cast<DWORD>(left);
    DWORD n = 0;
    if (!WriteFile(h, p, chunk, &n, nullptr) || n == 0) {
      int e = errno_from_win32(GetLastError());
      CloseHandle(h);
      if (how == CREATE_NEW) DeleteFileW(w.c_str());  // no part of it stays
      errno = e;
      return false;
    }
    p += n;
    left -= n;
  }
  if (!CloseHandle(h)) {
    set_errno_from_last_error();
    return false;
  }
  return true;
}

bool write_file(const std::string& path, const void* data, std::size_t len) {
  return write_created(path, CREATE_ALWAYS, 0, data, len);
}

bool write_new_file(const std::string& path, const void* data,
                    std::size_t len) {
  if (file_kind(path, nullptr) != FileKind::None) remove_file(path);
  return create_file(path, data, len);
}

bool create_file(const std::string& path, const void* data, std::size_t len) {
  // Fails when the name is there; because of the flag, also for a link.
  return write_created(path, CREATE_NEW, FILE_FLAG_OPEN_REPARSE_POINT, data,
                       len);
}

bool copy_permissions(const std::string&, const std::string&) { return true; }

// mkdir -p across '\' and '/'. The root ("C:\", "\", "\\server\share\")
// is never created. A created directory inherits its parent's permissions
// (under %LOCALAPPDATA% and %TEMP% that is the user alone).
bool ensure_dir(const std::string& path) {
  if (path.empty()) {
    errno = ENOENT;
    return false;
  }
  std::string acc;
  std::size_t i = 0;
  if (path.size() >= 2 && is_sep(path[0]) && is_sep(path[1])) {
    // UNC: skip "\\server\share\".
    std::size_t p = 2;
    for (int comps = 0; comps < 2 && p < path.size(); ++comps) {
      while (p < path.size() && !is_sep(path[p])) ++p;
      if (p < path.size()) ++p;
    }
    acc = path.substr(0, p);
    i = p;
  } else if (path.size() >= 2 && is_drive_letter(path[0]) && path[1] == ':') {
    acc = path.substr(0, 2);
    i = 2;
    if (i < path.size() && is_sep(path[i])) acc += path[i++];
  } else if (is_sep(path[0])) {
    acc = path.substr(0, 1);
    i = 1;
  }
  while (i < path.size()) {
    std::size_t j = i;
    while (j < path.size() && !is_sep(path[j])) ++j;
    if (j > i) {
      // "C:" (drive-relative) takes the component directly.
      bool bare_drive = acc.size() == 2 && acc[1] == ':';
      if (!acc.empty() && !is_sep(acc.back()) && !bare_drive) acc += '\\';
      acc.append(path, i, j - i);
      std::wstring w = widen_path(acc);
      if (!CreateDirectoryW(w.c_str(), nullptr)) {
        DWORD e = GetLastError();
        DWORD a = GetFileAttributesW(w.c_str());
        if (a == INVALID_FILE_ATTRIBUTES) {
          errno = errno_from_win32(e);
          return false;
        }
        if (!(a & FILE_ATTRIBUTE_DIRECTORY)) {
          errno = EEXIST;  // as POSIX mkdir: the name exists as a file
          return false;
        }
      }
    }
    i = j + 1;
  }
  return true;
}

bool make_dir(const std::string& path) {
  if (CreateDirectoryW(widen_path(path).c_str(), nullptr)) return true;
  set_errno_from_last_error();
  return false;
}

bool is_regular_file(const std::string& path) {
  DWORD a = attributes(path);
  return a != INVALID_FILE_ATTRIBUTES &&
         !(a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE));
}

bool is_directory(const std::string& path) {
  DWORD a = attributes(path);
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool is_readable(const std::string& path) {
  return can_open(path, GENERIC_READ);
}

// A regular file the user may execute (Windows has no execute bit; the
// FILE_EXECUTE right is what CreateProcess needs).
bool is_executable(const std::string& path) {
  return is_regular_file(path) && can_open(path, FILE_EXECUTE);
}

// A program that has just ended, or a file that a virus scanner is reading,
// can't be deleted for a moment.
void remove_file(const std::string& path) {
  const std::wstring w = widen_path(path);
  // git makes its files read-only, and those can't be deleted.
  const DWORD a = GetFileAttributesW(w.c_str());
  if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY))
    SetFileAttributesW(w.c_str(), a & ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY));
  for (int i = 0; i < 40 && !DeleteFileW(w.c_str()); ++i) {
    const DWORD e = GetLastError();
    if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION) return;
    Sleep(5);
  }
}

void remove_dir(const std::string& path) {
  RemoveDirectoryW(widen_path(path).c_str());
}

// Same-volume rename that replaces `to`; fails (errno set) while `to` is in
// use, e.g. a cached program that is running.
bool rename_replace(const std::string& from, const std::string& to) {
  if (!MoveFileExW(widen_path(from).c_str(), widen_path(to).c_str(),
                   MOVEFILE_REPLACE_EXISTING)) {
    set_errno_from_last_error();
    return false;
  }
  return true;
}

// The final path of the open file (links resolved, the volume's case),
// written as "C:\dir\file" or "\\server\share\file".
std::string canonical_path(const std::string& path) {
  if (path.empty()) {
    errno = ENOENT;
    return std::string();
  }
  HANDLE h = CreateFileW(widen_path(path).c_str(), 0,
                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                         nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS,
                         nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    set_errno_from_last_error();
    return std::string();
  }
  const DWORD flags = FILE_NAME_NORMALIZED | VOLUME_NAME_DOS;
  DWORD n = GetFinalPathNameByHandleW(h, nullptr, 0, flags);
  std::wstring buf;
  if (n > 0) {
    buf.assign(n, L'\0');
    DWORD got = GetFinalPathNameByHandleW(h, &buf[0], n, flags);
    buf.resize(got < n ? got : 0);
  }
  if (buf.empty()) set_errno_from_last_error();
  CloseHandle(h);
  if (buf.empty()) return std::string();
  if (buf.compare(0, 8, L"\\\\?\\UNC\\") == 0) {
    buf = L"\\\\" + buf.substr(8);
  } else if (buf.compare(0, 4, L"\\\\?\\") == 0) {
    buf = buf.substr(4);
  }
  return narrow(buf);
}

FileKind file_kind(const std::string& path, long long* size) {
  WIN32_FIND_DATAW found;
  HANDLE h = FindFirstFileW(widen_path(path).c_str(), &found);
  if (h == INVALID_HANDLE_VALUE) return FileKind::None;
  FindClose(h);
  // Other reparse points (compressed or cloud files) read like normal files.
  if ((found.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
      (found.dwReserved0 == IO_REPARSE_TAG_SYMLINK ||
       found.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT))
    return FileKind::Link;
  if (found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
    return FileKind::Directory;
  if (found.dwFileAttributes & FILE_ATTRIBUTE_DEVICE) return FileKind::Other;
  if (size != nullptr)
    *size = static_cast<long long>(found.nFileSizeHigh) << 32 |
            found.nFileSizeLow;
  return FileKind::File;
}

bool has_trusted_owner(const std::string&, const std::string&) { return true; }

std::string current_dir() {
  DWORD n = GetCurrentDirectoryW(0, nullptr);
  if (n == 0) return std::string();
  std::wstring buf(n, L'\0');
  DWORD got = GetCurrentDirectoryW(n, &buf[0]);
  if (got == 0 || got >= n) return std::string();
  buf.resize(got);
  return narrow(buf);
}

// ---- locations -----------------------------------------------------------------

namespace {

// %TMP% / %TEMP% / %USERPROFILE% / the Windows directory, in GetTempPathW's
// order, without the trailing separator.
std::string temp_base() {
  DWORD n = GetTempPathW(0, nullptr);
  if (n == 0) return std::string();
  std::wstring buf(n, L'\0');
  DWORD got = GetTempPathW(n, &buf[0]);
  if (got == 0 || got >= n) return std::string();
  buf.resize(got);
  std::string base = narrow(buf);
  while (base.size() > 1 && is_sep(base.back()) &&
         !(base.size() == 3 && base[1] == ':')) {
    base.pop_back();
  }
  return base;
}

std::uint64_t splitmix64(std::uint64_t& state) {
  std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

}  // namespace

// A fresh `cstar-XXXXXX` directory under the user's temp folder. %TEMP% is
// private to the user, so the name only has to be unique: CreateDirectoryW
// fails on an existing name and the next candidate is tried.
std::string make_temp_dir() {
  std::string base = temp_base();
  if (base.empty()) {
    set_errno_from_last_error();
    return std::string();
  }
  if (!ensure_dir(base)) return std::string();
  LARGE_INTEGER qpc;
  QueryPerformanceCounter(&qpc);
  std::uint64_t state = static_cast<std::uint64_t>(qpc.QuadPart) ^
                        (static_cast<std::uint64_t>(GetCurrentProcessId()) << 32) ^
                        GetTickCount64();
  static const char kChars[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789";
  for (int attempt = 0; attempt < 100; ++attempt) {
    std::uint64_t r = splitmix64(state);
    std::string name = "cstar-";
    for (int k = 0; k < 6; ++k) {
      name += kChars[r % 62];
      r /= 62;
    }
    std::string dir = base + (is_sep(base.back()) ? "" : "\\") + name;
    if (CreateDirectoryW(widen(dir).c_str(), nullptr)) return dir;
    DWORD e = GetLastError();
    if (e != ERROR_ALREADY_EXISTS) {
      errno = errno_from_win32(e);
      return std::string();
    }
  }
  errno = EEXIST;
  return std::string();
}

// %XDG_CACHE_HOME%\cstar when set (as on Linux), else %LOCALAPPDATA%\cstar
// (falling back to %USERPROFILE%\AppData\Local).
std::string cache_dir() {
  std::string base;
  if (get_env("XDG_CACHE_HOME", base) && !base.empty()) return base + "\\cstar";
  if (get_env("LOCALAPPDATA", base) && !base.empty()) return base + "\\cstar";
  if (get_env("USERPROFILE", base) && !base.empty()) {
    return base + "\\AppData\\Local\\cstar";
  }
  return std::string();
}

std::string process_tag() { return std::to_string(GetCurrentProcessId()); }

// ---- toolchain identity -------------------------------------------------------

namespace {

// The running cstar.exe's full path; empty when it cannot be read.
std::wstring module_path() {
  std::wstring exe(MAX_PATH, L'\0');
  for (;;) {
    DWORD got = GetModuleFileNameW(nullptr, &exe[0],
                                   static_cast<DWORD>(exe.size()));
    if (got == 0) return std::wstring();
    if (got < exe.size()) {
      exe.resize(got);
      return exe;
    }
    if (exe.size() >= 32768) return std::wstring();
    exe.resize(exe.size() * 2);
  }
}

// "|<tag>:<size>:<sec>:<nsec>" of a file (last-write time on the Unix epoch);
// empty when the file cannot be read.
std::string file_stamp(const std::wstring& path, const char* tag) {
  WIN32_FILE_ATTRIBUTE_DATA d;
  if (path.empty() ||
      !GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &d)) {
    return std::string();
  }
  const std::uint64_t size =
      (static_cast<std::uint64_t>(d.nFileSizeHigh) << 32) | d.nFileSizeLow;
  // FILETIME: 100 ns ticks since 1601-01-01; shift to the Unix epoch.
  const std::uint64_t ticks =
      (static_cast<std::uint64_t>(d.ftLastWriteTime.dwHighDateTime) << 32) |
      d.ftLastWriteTime.dwLowDateTime;
  const std::uint64_t kEpochDelta = 116444736000000000ull;
  const std::uint64_t unix_ticks = ticks > kEpochDelta ? ticks - kEpochDelta : 0;
  char buf[80];
  int n = std::snprintf(buf, sizeof buf, "|%s:%lld:%lld:%lld", tag,
                        static_cast<long long>(size),
                        static_cast<long long>(unix_ticks / 10000000ull),
                        static_cast<long long>((unix_ticks % 10000000ull) * 100));
  if (n <= 0) return std::string();
  return std::string(buf, static_cast<std::size_t>(n));
}

}  // namespace

// Size and last-write time of cstar.exe itself (as /proc/self/exe on Linux):
// a rebuilt or updated driver re-keys every cache entry.
std::string self_identity() { return file_stamp(module_path(), "tc"); }

// The SDK layout (SPEC §10): <sdk>\bin\cstar.exe beside
// <sdk>\toolchain\bin\clang.exe. Found once per process; without a bundle,
// "clang", which run_command looks up on PATH.
std::string compiler() {
  static const std::string cc = [] {
    std::wstring exe = module_path();
    std::size_t sep = exe.find_last_of(L"\\/");
    if (sep == std::wstring::npos) return std::string("clang");
    std::wstring bundled = exe.substr(0, sep) + L"\\..\\toolchain\\bin\\clang.exe";
    wchar_t full[MAX_PATH * 2];
    DWORD n = GetFullPathNameW(bundled.c_str(), MAX_PATH * 2, full, nullptr);
    if (n > 0 && n < MAX_PATH * 2) bundled.assign(full, n);
    DWORD a = GetFileAttributesW(bundled.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY)) {
      return std::string("clang");
    }
    return narrow(bundled);
  }();
  return cc;
}

std::string compiler_identity() {
  const std::string cc = compiler();
  if (cc == "clang") return std::string();
  return file_stamp(widen(cc), "cc");
}

// ---- processes -------------------------------------------------------------------

namespace {

// Appends `arg` so the child's C runtime (and CommandLineToArgvW) reads it
// back unchanged: quotes when needed, backslashes doubled only before a
// quote or the closing quote.
void append_quoted(std::wstring& cmd, const std::wstring& arg) {
  if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) {
    cmd += arg;
    return;
  }
  cmd += L'"';
  for (std::size_t i = 0;; ++i) {
    std::size_t backslashes = 0;
    while (i < arg.size() && arg[i] == L'\\') {
      ++i;
      ++backslashes;
    }
    if (i == arg.size()) {
      cmd.append(backslashes * 2, L'\\');
      break;
    }
    if (arg[i] == L'"') {
      cmd.append(backslashes * 2 + 1, L'\\');
    } else {
      cmd.append(backslashes, L'\\');
    }
    cmd += arg[i];
  }
  cmd += L'"';
}

std::wstring command_line(const std::vector<std::string>& args) {
  std::wstring cmd;
  for (std::size_t i = 0; i < args.size(); ++i) {
    if (i > 0) cmd += L' ';
    append_quoted(cmd, widen(args[i]));
  }
  return cmd;
}

bool has_extension(const std::string& name) {
  for (std::size_t i = name.size(); i > 0; --i) {
    char c = name[i - 1];
    if (c == '.') return true;
    if (is_sep(c)) return false;
  }
  return false;
}

// execvp's search, the Windows way: a name with a directory part is used as
// given; a bare name is looked up in each %PATH% entry (never the current
// directory, unlike CreateProcess's own search). ".exe" is added when the
// name has no extension.
bool find_program(const std::string& name, std::string& found) {
  const std::string file = has_extension(name) ? name : name + ".exe";
  bool has_dir = false;
  for (char c : name) has_dir = has_dir || is_sep(c) || c == ':';
  if (has_dir) {
    if (!is_regular_file(file)) return false;
    found = file;
    return true;
  }
  std::string path;
  if (!get_env("PATH", path)) return false;
  std::size_t start = 0;
  while (start <= path.size()) {
    std::size_t end = path.find(';', start);
    if (end == std::string::npos) end = path.size();
    std::string dir = path.substr(start, end - start);
    if (dir.size() >= 2 && dir.front() == '"' && dir.back() == '"') {
      dir = dir.substr(1, dir.size() - 2);
    }
    if (!dir.empty()) {
      std::string candidate = dir + (is_sep(dir.back()) ? "" : "\\") + file;
      if (is_regular_file(candidate)) {
        found = candidate;
        return true;
      }
    }
    start = end + 1;
  }
  return false;
}

// Copies everything the child writes into `from` to the driver's stderr,
// turning each "\r\n" into "\n" (SPEC §10: messages are identical to Linux;
// clang and lld on Windows end their diagnostic lines with "\r\n"). A "\r"
// that ends one read is held until the next byte shows what follows it.
void relay_stderr(HANDLE from) {
  HANDLE to = GetStdHandle(STD_ERROR_HANDLE);
  const bool can_write = to != nullptr && to != INVALID_HANDLE_VALUE;
  char in[4096];
  char out[sizeof in + 1];
  bool held_cr = false;
  for (;;) {
    DWORD got = 0;
    if (!ReadFile(from, in, sizeof in, &got, nullptr) || got == 0) break;
    DWORD n = 0;
    for (DWORD i = 0; i < got; ++i) {
      if (held_cr) {
        held_cr = false;
        if (in[i] != '\n') out[n++] = '\r';
      }
      if (in[i] == '\r') {
        held_cr = true;
      } else {
        out[n++] = in[i];
      }
    }
    DWORD put = 0;
    if (can_write && n > 0) WriteFile(to, out, n, &put, nullptr);
  }
  DWORD put = 0;
  if (can_write && held_cr) WriteFile(to, "\r", 1, &put, nullptr);
}

// Starts `app` with `cmd` as its command line and the driver's stdout and
// stderr, then waits for it. stdin is the driver's too, or the NUL device
// with `null_stdin`. With `relay_err` the child's stderr is a pipe that
// relay_stderr copies to the driver's stderr. False (errno set) when it
// could not be started.
bool spawn_and_wait(const std::string& app, std::wstring cmd, DWORD* exit_code,
                    bool null_stdin, bool relay_err) {
  STARTUPINFOW si;
  std::memset(&si, 0, sizeof si);
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  // Inheritable duplicates of the std handles, so redirected pipes and
  // files reach the child as well as a console does.
  HANDLE dup[3] = {nullptr, nullptr, nullptr};
  HANDLE err_read = nullptr;
  const DWORD ids[3] = {STD_INPUT_HANDLE, STD_OUTPUT_HANDLE, STD_ERROR_HANDLE};
  for (int k = 0; k < 3; ++k) {
    if (k == 0 && null_stdin) {
      SECURITY_ATTRIBUTES sa;
      std::memset(&sa, 0, sizeof sa);
      sa.nLength = sizeof sa;
      sa.bInheritHandle = TRUE;
      HANDLE nul = CreateFileW(L"NUL", GENERIC_READ,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                               OPEN_EXISTING, 0, nullptr);
      dup[0] = (nul == INVALID_HANDLE_VALUE) ? nullptr : nul;
      continue;
    }
    if (k == 2 && relay_err) {
      // The child gets an inheritable write end; the read end stays here.
      SECURITY_ATTRIBUTES sa;
      std::memset(&sa, 0, sizeof sa);
      sa.nLength = sizeof sa;
      sa.bInheritHandle = TRUE;
      if (CreatePipe(&err_read, &dup[2], &sa, 0)) {
        SetHandleInformation(err_read, HANDLE_FLAG_INHERIT, 0);
        continue;
      }
      err_read = nullptr;  // no pipe: fall back to the inherited stderr
    }
    HANDLE h = GetStdHandle(ids[k]);
    if (h != nullptr && h != INVALID_HANDLE_VALUE &&
        !DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &dup[k], 0,
                         TRUE, DUPLICATE_SAME_ACCESS)) {
      dup[k] = nullptr;
    }
  }
  si.hStdInput = dup[0];
  si.hStdOutput = dup[1];
  si.hStdError = dup[2];

  std::fflush(nullptr);  // the driver's own output comes first
  PROCESS_INFORMATION pi;
  std::memset(&pi, 0, sizeof pi);
  std::wstring wapp = widen(app);
  BOOL ok = CreateProcessW(wapp.c_str(), &cmd[0], nullptr, nullptr, TRUE, 0,
                           nullptr, nullptr, &si, &pi);
  DWORD create_err = ok ? 0 : GetLastError();
  for (HANDLE h : dup) {
    if (h != nullptr) CloseHandle(h);
  }
  if (!ok) {
    if (err_read != nullptr) CloseHandle(err_read);
    errno = errno_from_win32(create_err);
    return false;
  }
  CloseHandle(pi.hThread);
  if (err_read != nullptr) {
    // The driver's copy of the write end is closed above, so the read ends
    // when the child (and anything it started) has closed its stderr.
    relay_stderr(err_read);
    CloseHandle(err_read);
  }
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 0;
  if (!GetExitCodeProcess(pi.hProcess, &code)) code = 1;
  CloseHandle(pi.hProcess);
  *exit_code = code;
  return true;
}

// While a program runs, Ctrl+C and Ctrl+Break reach it (same console) and
// it decides what to do; the waiting driver ignores them and then exits
// with the program's code. A handler routine, unlike SetConsoleCtrlHandler
// (NULL, TRUE), is not inherited by the child.
BOOL WINAPI ignore_interrupt(DWORD type) {
  return (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) ? TRUE : FALSE;
}

// DeleteFileW can briefly fail right after the program exits (the image is
// still being released, or a virus scanner holds it); retry for ~1 s.
void delete_with_retry(const std::wstring& path) {
  for (int i = 0; i < 40; ++i) {
    if (DeleteFileW(path.c_str())) return;
    DWORD e = GetLastError();
    if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION) return;
    Sleep(25);
  }
}

}  // namespace

// The runtime's Windows layer needs WinHTTP (a system DLL) for the HTTP
// builtins and shell32 for CommandLineToArgvW (args(), SPEC §5.11.10 — the
// MinGW driver links it by default, named here so nothing depends on that)
// and ws2_32 (Winsock) for the TCP builtins (SPEC §5.11.12);
// no libcurl (SPEC §10). An 8 MiB stack, like Linux's default.
const std::vector<std::string>& program_link_args() {
  static const std::vector<std::string> args = {"-Wl,--stack,8388608",
                                                "-lwinhttp", "-lshell32", "-lws2_32"};
  return args;
}

CommandResult run_command(const std::vector<std::string>& args) {
  CommandResult r;
  if (args.empty()) {
    r.err = EINVAL;
    return r;
  }
  std::string app;
  if (!find_program(args[0], app)) {
    r.err = ENOENT;
    return r;
  }
  // The compiler gets the NUL device as stdin: the program run afterwards
  // owns the driver's stdin, and a compiler wrapper that relays or reads
  // stdin (wsl.exe does) must not consume what the program is meant to read.
  DWORD code = 0;
  if (!spawn_and_wait(app, command_line(args), &code, true, true)) {
    r.err = errno;
    return r;
  }
  r.started = true;
  r.exited = true;
  r.code = static_cast<int>(code);
  return r;
}

CommandResult capture_command(const std::vector<std::string>& args,
                              const std::string& input, bool quiet,
                              std::size_t limit, std::string& out) {
  CommandResult r;
  out.clear();
  std::string app;
  if (args.empty() || !find_program(args[0], app)) {
    r.err = ENOENT;
    return r;
  }
  SECURITY_ATTRIBUTES sa;
  std::memset(&sa, 0, sizeof sa);
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  // [0] stdin, [1] stdout, [2] stderr of the command.
  HANDLE std_handles[3] = {nullptr, nullptr, nullptr};
  HANDLE read_end = nullptr;
  auto open_file = [&](const std::wstring& path, DWORD access) -> HANDLE {
    HANDLE h = CreateFileW(path.c_str(), access,
                           FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                           OPEN_EXISTING, 0, nullptr);
    return h == INVALID_HANDLE_VALUE ? nullptr : h;
  };
  auto inherit = [](DWORD id) -> HANDLE {
    HANDLE h = GetStdHandle(id), copy = nullptr;
    if (h == nullptr || h == INVALID_HANDLE_VALUE ||
        !DuplicateHandle(GetCurrentProcess(), h, GetCurrentProcess(), &copy, 0,
                         TRUE, DUPLICATE_SAME_ACCESS))
      return nullptr;
    return copy;
  };
  std_handles[0] = input.empty() ? inherit(STD_INPUT_HANDLE)
                                 : open_file(widen_path(input), GENERIC_READ);
  std_handles[2] =
      quiet ? open_file(L"NUL", GENERIC_WRITE) : inherit(STD_ERROR_HANDLE);
  // The command runs in a job of its own, so that ending it ends everything
  // it started. Git's cmd\git.exe, the git on a user's PATH, only starts
  // mingw64\bin\git.exe and waits for it; ending cmd\git.exe alone left that
  // one running, and Windows has no SIGPIPE to stop a writer whose reader
  // is gone (a package of 10^12 files kept it listing for hours, holding
  // this process's stderr). The job's only handle is this function's, so
  // nothing the command started outlives it. Without a job (Windows refused
  // one), only the command itself is ended, as before.
  HANDLE job = CreateJobObjectW(nullptr, nullptr);
  if (job != nullptr) {
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
    std::memset(&limits, 0, sizeof limits);
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                 &limits, sizeof limits)) {
      CloseHandle(job);
      job = nullptr;
    }
  }
  BOOL ok = (input.empty() || std_handles[0] != nullptr) &&
            CreatePipe(&read_end, &std_handles[1], &sa, 0);
  PROCESS_INFORMATION pi;
  std::memset(&pi, 0, sizeof pi);
  if (ok) {
    SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
    STARTUPINFOW si;
    std::memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = std_handles[0];
    si.hStdOutput = std_handles[1];
    si.hStdError = std_handles[2];
    std::fflush(nullptr);
    std::wstring cmd = command_line(args);
    // Suspended until it is in the job, so that all it starts is in it too.
    ok = CreateProcessW(widen(app).c_str(), &cmd[0], nullptr, nullptr, TRUE,
                        CREATE_SUSPENDED, nullptr, nullptr, &si, &pi);
  }
  if (!ok) r.err = errno_from_win32(GetLastError());
  for (HANDLE h : std_handles)
    if (h != nullptr) CloseHandle(h);
  if (ok) {
    if (job != nullptr && !AssignProcessToJobObject(job, pi.hProcess)) {
      CloseHandle(job);
      job = nullptr;
    }
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    std::vector<char> buf(1 << 16);
    DWORD n = 0;
    while (ReadFile(read_end, buf.data(), static_cast<DWORD>(buf.size()), &n,
                    nullptr) &&
           n > 0) {
      out.append(buf.data(), n);
      if (out.size() > limit) {
        if (job != nullptr) TerminateJobObject(job, 1);
        else TerminateProcess(pi.hProcess, 1);
        break;
      }
    }
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    r.started = true;
    r.exited = true;
    r.code = static_cast<int>(code);
  }
  if (job != nullptr) CloseHandle(job);
  if (read_end != nullptr) CloseHandle(read_end);
  return r;
}

// The program runs as a child (Windows cannot replace a process image);
// its exit code becomes the driver's. With `delete_after` the binary and its
// scratch directory are removed once it has exited, whether or not it
// started.
bool run_program(const std::string& bin, const std::vector<std::string>& args,
                 bool delete_after, int* exit_code) {
  std::vector<std::string> argv;
  argv.reserve(args.size() + 1);
  argv.push_back(bin);
  argv.insert(argv.end(), args.begin(), args.end());

  SetConsoleCtrlHandler(ignore_interrupt, TRUE);
  DWORD code = 0;
  bool ok = spawn_and_wait(bin, command_line(argv), &code, false, false);
  int e = errno;
  SetConsoleCtrlHandler(ignore_interrupt, FALSE);

  if (delete_after) {
    delete_with_retry(widen(bin));
    for (std::size_t i = bin.size(); i > 0; --i) {
      if (is_sep(bin[i - 1])) {
        RemoveDirectoryW(widen(bin.substr(0, i - 1)).c_str());
        break;
      }
    }
  }
  if (!ok) {
    errno = e;
    return false;
  }
  *exit_code = static_cast<int>(code);
  return true;
}

// ---- background programs (SPEC §10.1) ---------------------------------------------

// Not below %LOCALAPPDATA%\cstar: every uninstaller, also the one that an upgrade
// into another folder runs, removes that folder as the run cache.
std::string state_dir() {
  std::string base;
  if (get_env("XDG_STATE_HOME", base) && is_absolute_path(base))
    return base + "\\cstar";
  if (get_env("LOCALAPPDATA", base) && !base.empty())
    return base + "\\cstar-state";
  if (get_env("USERPROFILE", base) && !base.empty())
    return base + "\\AppData\\Local\\cstar-state";
  return std::string();
}

std::vector<std::string> list_dir(const std::string& path) {
  std::vector<std::string> names;
  WIN32_FIND_DATAW found;
  HANDLE h = FindFirstFileW(widen_path(path + "\\*").c_str(), &found);
  if (h == INVALID_HANDLE_VALUE) return names;
  do {
    const std::string name = narrow(std::wstring(found.cFileName));
    if (name != "." && name != "..") names.push_back(name);
  } while (FindNextFileW(h, &found));
  FindClose(h);
  return names;
}

void remove_tree(const std::string& path) {
  if (file_kind(path, nullptr) != FileKind::Directory) {
    remove_file(path);
    remove_dir(path);  // a junction or a link to a folder
    return;
  }
  for (const std::string& name : list_dir(path)) remove_tree(path + "/" + name);
  remove_dir(path);
}

bool change_dir(const std::string& path) {
  if (SetCurrentDirectoryW(widen(path).c_str())) return true;
  set_errno_from_last_error();
  return false;
}

void set_env(const char* name, const std::string& value) {
  SetEnvironmentVariableW(widen(name).c_str(), widen(value).c_str());
}

void unset_env(const char* name) {
  SetEnvironmentVariableW(widen(name).c_str(), nullptr);
}

namespace {

const DWORD kShareAll = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

HANDLE as_handle(std::intptr_t h) { return reinterpret_cast<HANDLE>(h); }

void close_handle(std::intptr_t& h) {
  if (h != -1) CloseHandle(as_handle(h));
  h = -1;
}

}  // namespace

std::intptr_t lock_file(const std::string& path, bool wait) {
  HANDLE h = CreateFileW(widen(path).c_str(), GENERIC_READ | GENERIC_WRITE,
                         kShareAll, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL,
                         nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    set_errno_from_last_error();
    return -1;
  }
  OVERLAPPED at;
  std::memset(&at, 0, sizeof at);
  DWORD flags = LOCKFILE_EXCLUSIVE_LOCK | (wait ? 0 : LOCKFILE_FAIL_IMMEDIATELY);
  if (!LockFileEx(h, flags, 0, 1, 0, &at)) {
    set_errno_from_last_error();
    int e = errno;
    CloseHandle(h);
    errno = e;
    return -1;
  }
  return reinterpret_cast<std::intptr_t>(h);
}

void unlock_file(std::intptr_t lock) { close_handle(lock); }

bool lock_is_held(const std::string& path) {
  HANDLE h = CreateFileW(widen(path).c_str(), GENERIC_READ, kShareAll, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  OVERLAPPED at;
  std::memset(&at, 0, sizeof at);
  bool held = !LockFileEx(h, LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at) &&
              GetLastError() == ERROR_LOCK_VIOLATION;
  CloseHandle(h);
  return held;
}

long long append_file(const std::string& path, const std::string& data) {
  HANDLE h = CreateFileW(widen(path).c_str(),
                         FILE_APPEND_DATA | FILE_READ_ATTRIBUTES, kShareAll,
                         nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    set_errno_from_last_error();
    return -1;
  }
  const char* p = data.data();
  std::size_t left = data.size();
  while (left > 0) {
    DWORD chunk = left > (1u << 30) ? (1u << 30) : static_cast<DWORD>(left);
    DWORD n = 0;
    if (!WriteFile(h, p, chunk, &n, nullptr) || n == 0) break;
    p += n;
    left -= n;
  }
  LARGE_INTEGER size;
  long long result = left == 0 && GetFileSizeEx(h, &size) ? size.QuadPart : -1;
  CloseHandle(h);
  return result;
}

bool read_file_from(const std::string& path, long long offset, std::string& out,
                    std::string& id, long long& size) {
  HANDLE h = CreateFileW(widen(path).c_str(), GENERIC_READ, kShareAll, nullptr,
                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    set_errno_from_last_error();
    return false;
  }
  BY_HANDLE_FILE_INFORMATION info;
  bool ok = GetFileInformationByHandle(h, &info) != 0;
  if (ok) {
    id = std::to_string(info.dwVolumeSerialNumber) + ":" +
         std::to_string(info.nFileIndexHigh) + ":" +
         std::to_string(info.nFileIndexLow);
    size = (static_cast<long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
    LARGE_INTEGER at;
    at.QuadPart = offset;
    std::vector<char> buf(65536);
    if (offset < size && SetFilePointerEx(h, at, nullptr, FILE_BEGIN)) {
      DWORD n = 0;
      while (offset < size &&
             ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &n, nullptr) &&
             n > 0) {
        out.append(buf.data(), n);
        offset += n;
      }
      // Bytes appended while reading are included: the caller goes on after
      // them.
      if (offset > size) size = offset;
    }
  }
  CloseHandle(h);
  return ok;
}

long long wall_ms() {
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  ULARGE_INTEGER t;
  t.LowPart = ft.dwLowDateTime;
  t.HighPart = ft.dwHighDateTime;
  return static_cast<long long>(t.QuadPart / 10000) - 11644473600000LL;
}

long long monotonic_ms() { return static_cast<long long>(GetTickCount64()); }

void sleep_ms(int ms) { Sleep(ms > 0 ? static_cast<DWORD>(ms) : 0); }

namespace {

// CreateProcessW with exactly these std handles inherited and nothing else
// (another handle, such as a pipe of the terminal, would stay open for as
// long as the new process runs).
bool create_process(const std::string& app, std::wstring cmd, const std::string& cwd,
                    HANDLE in, HANDLE out, DWORD flags, PROCESS_INFORMATION& pi) {
  STARTUPINFOEXW si;
  std::memset(&si, 0, sizeof si);
  si.StartupInfo.cb = sizeof si;
  si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
  si.StartupInfo.hStdInput = in;
  si.StartupInfo.hStdOutput = out;
  si.StartupInfo.hStdError = out;
  HANDLE inherit[2] = {in, out};
  SIZE_T bytes = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &bytes);
  std::vector<char> list(bytes);
  si.lpAttributeList =
      reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(list.data());
  if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &bytes)) {
    set_errno_from_last_error();
    return false;
  }
  const std::wstring wapp = widen(app), wcwd = widen(cwd);
  bool ok = UpdateProcThreadAttribute(si.lpAttributeList, 0,
                                      PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherit,
                                      sizeof inherit, nullptr, nullptr) &&
            CreateProcessW(wapp.c_str(), &cmd[0], nullptr, nullptr, TRUE,
                           flags | EXTENDED_STARTUPINFO_PRESENT, nullptr,
                           wcwd.c_str(), &si.StartupInfo, &pi);
  DWORD e = ok ? 0 : GetLastError();
  DeleteProcThreadAttributeList(si.lpAttributeList);
  if (!ok) {
    SetLastError(e);
    errno = errno_from_win32(e);
  }
  return ok;
}

HANDLE open_nul(DWORD access) {
  SECURITY_ATTRIBUTES sa;
  std::memset(&sa, 0, sizeof sa);
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  return CreateFileW(L"NUL", access, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa,
                     OPEN_EXISTING, 0, nullptr);
}

}  // namespace

// Its own hidden console, and outside the job of the terminal or editor
// where that job allows it (closing the terminal could end it otherwise).
bool spawn_detached(const std::vector<std::string>& args, const std::string& cwd) {
  const std::string self = narrow(module_path());
  std::vector<std::string> argv = args;
  argv.insert(argv.begin(), self);
  HANDLE in = open_nul(GENERIC_READ), out = open_nul(GENERIC_WRITE);
  const DWORD flags = CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP;
  PROCESS_INFORMATION pi;
  std::memset(&pi, 0, sizeof pi);
  bool ok = create_process(self, command_line(argv), cwd, in, out,
                           flags | CREATE_BREAKAWAY_FROM_JOB, pi) ||
            create_process(self, command_line(argv), cwd, in, out, flags, pi);
  int e = errno;
  if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
  if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
  if (ok) {
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
  }
  errno = e;
  return ok;
}

// The program is in a job before its first instruction, so everything it
// starts is too; the job ends them all when its last handle closes, which is
// this process's.
bool spawn_child(const std::string& bin, const std::vector<std::string>& args,
                 const std::string& cwd, Child& child) {
  std::vector<std::string> argv = args;
  argv.insert(argv.begin(), bin);
  SECURITY_ATTRIBUTES sa;
  std::memset(&sa, 0, sizeof sa);
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  HANDLE read_end = nullptr, write_end = nullptr;
  if (!CreatePipe(&read_end, &write_end, &sa, 1 << 20)) {
    set_errno_from_last_error();
    return false;
  }
  SetHandleInformation(read_end, HANDLE_FLAG_INHERIT, 0);
  HANDLE job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits;
  std::memset(&limits, 0, sizeof limits);
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  HANDLE in = open_nul(GENERIC_READ);
  PROCESS_INFORMATION pi;
  std::memset(&pi, 0, sizeof pi);
  bool ok = job != nullptr &&
            SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits,
                                    sizeof limits);
  if (!ok) {
    set_errno_from_last_error();
  } else {
    ok = create_process(bin, command_line(argv), cwd, in, write_end,
                        CREATE_SUSPENDED, pi);
    if (ok && !AssignProcessToJobObject(job, pi.hProcess)) {
      set_errno_from_last_error();
      TerminateProcess(pi.hProcess, 1);
      CloseHandle(pi.hThread);
      CloseHandle(pi.hProcess);
      ok = false;
    }
  }
  int e = errno;
  if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
  CloseHandle(write_end);
  if (!ok) {
    CloseHandle(read_end);
    if (job != nullptr) CloseHandle(job);
    errno = e;
    return false;
  }
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  child = Child();
  child.pid = pi.dwProcessId;
  child.process = reinterpret_cast<std::intptr_t>(pi.hProcess);
  child.job = reinterpret_cast<std::intptr_t>(job);
  child.output = reinterpret_cast<std::intptr_t>(read_end);
  return true;
}

namespace {

// What the pipe holds now, up to 1 MiB; false when it was empty.
bool read_output(Child& child, std::string& out) {
  char buf[65536];
  std::size_t total = 0;
  while (child.output != -1 && total < (1u << 20)) {
    DWORD ready = 0, n = 0;
    if (!PeekNamedPipe(as_handle(child.output), nullptr, 0, nullptr, &ready,
                       nullptr)) {
      close_handle(child.output);  // every writer has closed it
      break;
    }
    if (ready == 0) break;
    if (!ReadFile(as_handle(child.output), buf, sizeof buf, &n, nullptr) || n == 0)
      break;
    out.append(buf, n);
    total += n;
  }
  return total > 0;
}

}  // namespace

// An anonymous pipe can't be waited for, so it is looked at often while
// output comes and up to every 50 ms when none does.
bool wait_child(Child& child, int ms, std::string& out, CommandResult& result) {
  const long long until = monotonic_ms() + ms;
  DWORD pause = 1;
  bool ended = false;
  for (;;) {
    ended = WaitForSingleObject(as_handle(child.process), 0) == WAIT_OBJECT_0;
    if (ended || read_output(child, out)) break;
    const long long left = until - monotonic_ms();
    if (left <= 0) break;
    if (left < static_cast<long long>(pause)) pause = static_cast<DWORD>(left);
    WaitForSingleObject(as_handle(child.process), pause);
    if (pause < 50) pause *= 2;
  }
  if (!ended) return false;
  DWORD code = 1;
  GetExitCodeProcess(as_handle(child.process), &code);
  TerminateJobObject(as_handle(child.job), 1);
  while (read_output(child, out)) {
  }
  close_handle(child.output);
  close_handle(child.job);
  close_handle(child.process);
  child = Child();
  result = CommandResult();
  result.started = true;
  result.exited = true;
  result.code = static_cast<int>(code);
  return true;
}

void end_child(const Child& child, bool force) {
  (void)force;
  if (child.job != -1) TerminateJobObject(as_handle(child.job), 1);
}

void catch_termination() {}
bool termination_requested() { return false; }

namespace {

constexpr const wchar_t kRunKey[] =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t kRunValue[] = L"cstar-apps";

bool registry_ok(LSTATUS s, std::string& why) {
  if (s == ERROR_SUCCESS) return true;
  why = std::string("the registry: ") +
        std::strerror(errno_from_win32(static_cast<DWORD>(s)));
  return false;
}

}  // namespace

bool add_boot_entry(const std::vector<std::string>& args, std::string& note,
                    std::string& why) {
  note.clear();
  std::vector<std::string> argv = args;
  argv.insert(argv.begin(), narrow(module_path()));
  const std::wstring command = command_line(argv);
  if (command.size() > 260) {  // Windows ignores a longer one
    why = "cstar's path is too long for Windows' Run key";
    return false;
  }
  HKEY key = nullptr;
  if (!registry_ok(RegCreateKeyExW(HKEY_CURRENT_USER, kRunKey, 0, nullptr, 0,
                                   KEY_SET_VALUE, nullptr, &key, nullptr),
                   why))
    return false;
  const LSTATUS s = RegSetValueExW(
      key, kRunValue, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
      static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
  RegCloseKey(key);
  return registry_ok(s, why);
}

bool remove_boot_entry(std::string& why) {
  const LSTATUS s = RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKey, kRunValue);
  return s == ERROR_FILE_NOT_FOUND || registry_ok(s, why);
}

}  // namespace platform
}  // namespace cstar
