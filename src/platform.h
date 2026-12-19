// src/platform.h — the driver's only operating-system layer.
//
// Everything the `cstar` driver needs from the OS goes through these
// functions: files and directories, temp and cache locations, the
// toolchain identity used in the run-cache key, starting clang, and running
// the compiled program. src/platform_posix.cpp implements them for Linux;
// a Windows implementation (v0.4, phase 5) provides the same interface, so
// the compiler pipeline in main.cpp and modules.cpp stays OS-free.
//
// Failures follow the C convention: a false/empty/-1 result with `errno`
// set, so callers keep printing strerror(errno) exactly as before.
#ifndef CSTAR_PLATFORM_H
#define CSTAR_PLATFORM_H

#include <cstddef>
#include <string>
#include <vector>

namespace cstar {
namespace platform {

// ---- process start ----------------------------------------------------------

// Called first in main(): returns the command-line arguments (argv[0]
// included) as UTF-8 and prepares stdout/stderr so text is written byte for
// byte. POSIX: argv unchanged. Windows: the UTF-16 command line converted
// to UTF-8, binary-mode std streams (no "\n" -> "\r\n") and a UTF-8 console.
std::vector<std::string> init_process(int argc, char** argv);

// ---- path conventions ---------------------------------------------------------

// Separator between entries of $CSTAR_PATH-style lists: ':' (POSIX) or ';'
// (Windows, as in %PATH% — ':' belongs to drive letters there).
char path_list_separator();
// '/' everywhere; '\' as well on Windows.
bool is_path_separator(char c);
// "/x" (POSIX); on Windows also "C:\x", "C:/x", "\\server\share", "\x".
bool is_absolute_path(const std::string& path);
// Suffix of executable files: "" (POSIX) or ".exe" (Windows).
const char* exe_suffix();

// An environment variable as UTF-8; false when it is not set.
bool get_env(const char* name, std::string& value);

// ---- files and directories ------------------------------------------------

// Whole-file read into `out` (appended). A directory or other non-regular
// file fails with errno EISDIR / EINVAL.
bool read_file(const std::string& path, std::string& out);
// Create or truncate `path` and write `len` bytes.
bool write_file(const std::string& path, const void* data, std::size_t len);
// mkdir -p (owner-only permissions for created components). True when the
// path exists as a directory afterwards.
bool ensure_dir(const std::string& path);
bool is_regular_file(const std::string& path);
bool is_directory(const std::string& path);
bool is_readable(const std::string& path);
bool is_executable(const std::string& path);
// Best-effort removals: failures are ignored by design.
void remove_file(const std::string& path);
void remove_dir(const std::string& path);  // empty directories only
// Atomic rename that replaces an existing `to`.
bool rename_replace(const std::string& from, const std::string& to);
// Absolute path with links and `.`/`..` resolved; "" when it does not exist.
std::string canonical_path(const std::string& path);
// The process's current working directory; "" when it cannot be read.
std::string current_dir();

// ---- locations -------------------------------------------------------------

// A fresh private scratch directory (`cstar-XXXXXX` under $TMPDIR, default
// /tmp). "" on failure, errno set.
std::string make_temp_dir();
// The run-cache directory: $XDG_CACHE_HOME/cstar, else ~/.cache/cstar.
// "" when no home directory can be found.
std::string cache_dir();
// A per-process token for temporary file names (the process id).
std::string process_tag();

// ---- toolchain identity -----------------------------------------------------

// Size and modification time of the running driver binary, as the text
// appended to every cache key ("|tc:<size>:<sec>:<nsec>"); "" when unknown.
// A rebuilt or updated toolchain therefore re-keys every cache entry.
std::string self_identity();

// ---- processes ---------------------------------------------------------------

struct CommandResult {
  bool started = false;  // false: could not be started; `err` holds errno
  int err = 0;
  bool exited = false;   // ended normally with exit code `code`
  int code = 0;
  int signal = 0;        // ended by this signal (0 if none)
};

// Run argv[0] (searched on PATH) with stdout/stderr inherited and wait for
// it. POSIX: stdin inherited too. Windows: stdin is NUL, so a compiler (or
// a wrapper around it) cannot consume input meant for the program, and
// stderr goes through a pipe that the driver copies to its own stderr with
// every "\r\n" turned into "\n", so clang's diagnostics read as on Linux.
CommandResult run_command(const std::vector<std::string>& argv);

// Arguments that end the clang command linking a program: the libraries
// the runtime needs and the platform's link options. POSIX: -lm -lcurl.
// Windows: an 8 MiB stack (Linux's default), no libcurl (SPEC §10).
const std::vector<std::string>& program_link_args();

// The C compiler to run (SPEC §10): the SDK's bundled clang when
// <folder of the running cstar>/../toolchain/bin/clang[.exe] exists (its full
// path), otherwise "clang", which run_command looks up on PATH.
std::string compiler();
// "|cc:<size>:<sec>:<nsec>" of the bundled compiler for the runtime-object
// cache key, "" when the compiler comes from PATH (keys unchanged there).
std::string compiler_identity();

// Run the compiled program `bin` with `args` as argv[1..]. Returns false
// when the program could not be started (errno set). With `delete_after`
// (a cache-less run) the binary and its scratch directory are removed, so
// nothing is left behind.
// POSIX: the driver process is *replaced* by the program (removal happens
// first; the still-open file is executed), so success never returns.
// Windows: the program runs as a child; the driver waits, removes it when
// asked, stores the child's exit code in *exit_code and returns true —
// the caller then exits with that code.
bool run_program(const std::string& bin, const std::vector<std::string>& args,
                 bool delete_after, int* exit_code);

}  // namespace platform
}  // namespace cstar

#endif  // CSTAR_PLATFORM_H
