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
#include <cstdint>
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
// The same for a file that is always made anew: a file or link that has the name
// already is removed. A link is never followed, so what it names stays.
bool write_new_file(const std::string& path, const void* data, std::size_t len);
// Makes the file `path`. False with errno EEXIST when anything has that name, also
// a link; no part of a file is left after an error.
bool create_file(const std::string& path, const void* data, std::size_t len);
// Gives `to` the permissions of `from`, and its owner where the system allows
// that. False with errno set when this user may not write to `from`. Windows:
// always true; rename_replace refuses such a file, and folders give permissions.
bool copy_permissions(const std::string& from, const std::string& to);
// mkdir -p (owner-only permissions for created components). True when the
// path exists as a directory afterwards.
bool ensure_dir(const std::string& path);
// Makes one folder with the usual permissions; fails when the name is there.
bool make_dir(const std::string& path);
bool is_regular_file(const std::string& path);
bool is_directory(const std::string& path);
bool is_readable(const std::string& path);
bool is_executable(const std::string& path);
// Best-effort removals: failures are ignored by design.
void remove_file(const std::string& path);
void remove_dir(const std::string& path);  // empty directories only
void remove_tree(const std::string& path);  // links are removed, not followed
// Atomic rename that replaces an existing `to`.
bool rename_replace(const std::string& from, const std::string& to);
// What `path` itself is; a link is not followed (Windows: a junction counts as a
// link). `size` may be null and is set for files.
enum class FileKind { None, File, Directory, Link, Other };
FileKind file_kind(const std::string& path, long long* size);
// Absolute path with links and `.`/`..` resolved; "" when it does not exist.
std::string canonical_path(const std::string& path);
// Whether `path` was put there by someone the user relies on when compiling
// `source`: the owner of `source`, the current user or root. A link's own owner
// counts too. Windows: always true (folder permissions keep others out).
bool has_trusted_owner(const std::string& path, const std::string& source);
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
// Like run_command, but stdout goes to `out`, stdin comes from the file `input`
// ("" = this process's own, so the command can ask the user), and stderr is
// dropped with `quiet`. A command that writes more than `limit` bytes is ended;
// `out` is then longer than `limit`. Windows: the command runs in a job of its
// own, so ending it ends every process it started, and none outlives the call.
CommandResult capture_command(const std::vector<std::string>& argv,
                              const std::string& input, bool quiet,
                              std::size_t limit, std::string& out);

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

// ---- background programs (SPEC §10.1, src/manager.cpp) -----------------------

// Where the apps' data lives: $XDG_STATE_HOME/cstar when that is absolute,
// else ~/.local/state/cstar (POSIX) or %LOCALAPPDATA%\\cstar-state. "" when no
// home directory can be found.
std::string state_dir();
// The names in a directory, without `.` and `..`, in no order.
std::vector<std::string> list_dir(const std::string& path);
bool change_dir(const std::string& path);
void set_env(const char* name, const std::string& value);
void unset_env(const char* name);

// An exclusive lock on `path` (created if needed), held until unlock_file or
// the end of the process, however it ends. Started programs do not inherit
// it. -1 when another process holds it (and `wait` is false) or on an error.
std::intptr_t lock_file(const std::string& path, bool wait);
void unlock_file(std::intptr_t lock);
// Whether some process holds the lock. The test takes a shared lock for a
// moment, so lock_file(path, false) can fail once because of it.
bool lock_is_held(const std::string& path);

// Appends to `path` (created if needed); its new size, or -1.
long long append_file(const std::string& path, const std::string& data);
// Reads from `offset` to the end. `id` names the file itself: it stays the
// same when the file is renamed. A reader never blocks a rename.
bool read_file_from(const std::string& path, long long offset, std::string& out,
                    std::string& id, long long& size);

long long wall_ms();       // since 1970
long long monotonic_ms();  // never goes back
void sleep_ms(int ms);

// Starts this same `cstar` with `args`, in folder `cwd`, free of the terminal,
// session and open files of this process. False with errno set.
bool spawn_detached(const std::vector<std::string>& args, const std::string& cwd);

// A program whose output this process reads. It is ended with this process.
struct Child {
  long long pid = 0;
  std::intptr_t process = -1;  // Windows: process and job handles
  std::intptr_t job = -1;
  std::intptr_t output = -1;   // read end; -1 once the program closed it
  int idle = 0;                // waits since then
};
// stdin is empty; stdout and stderr are one pipe. False with errno set,
// also when `cwd` can't be entered.
bool spawn_child(const std::string& bin, const std::vector<std::string>& args,
                 const std::string& cwd, Child& child);
// Waits up to `ms` for output, appended to `out`, or for the end. True once
// the program has ended: every process of its group is ended too, its last
// output is in `out`, `result` says how it ended and `child` is closed.
bool wait_child(Child& child, int ms, std::string& out, CommandResult& result);
// Asks the program's group to end (POSIX: SIGTERM), or ends it (`force`).
// Windows has no such request and always ends it.
void end_child(const Child& child, bool force);

// After catch_termination, SIGTERM, SIGINT and SIGHUP no longer end this
// process but make termination_requested true. Windows: does nothing.
void catch_termination();
bool termination_requested();

// Makes the system run this `cstar` with `args` when the computer starts
// (Linux: a systemd user service; Windows: when the user logs on), replacing
// what an earlier call installed. `note` is something the user should know, or
// "". False with the reason in `why`; part of it may be there then, for
// remove_boot_entry to clear.
bool add_boot_entry(const std::vector<std::string>& args, std::string& note,
                    std::string& why);
// False with `why` when it is there and can't be removed. Programs that the
// entry started keep running.
bool remove_boot_entry(std::string& why);

}  // namespace platform
}  // namespace cstar

#endif  // CSTAR_PLATFORM_H
