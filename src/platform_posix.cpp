// src/platform_posix.cpp — the POSIX (Linux) implementation of
// src/platform.h. The only file in the driver that includes POSIX headers.
#include "platform.h"

#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <pwd.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace cstar {
namespace platform {

// ---- process start ------------------------------------------------------------

std::vector<std::string> init_process(int argc, char** argv) {
  return std::vector<std::string>(argv, argv + argc);
}

// ---- path conventions -----------------------------------------------------------

char path_list_separator() { return ':'; }

bool is_path_separator(char c) { return c == '/'; }

bool is_absolute_path(const std::string& path) {
  return !path.empty() && path[0] == '/';
}

const char* exe_suffix() { return ""; }

bool get_env(const char* name, std::string& value) {
  const char* v = std::getenv(name);
  if (v == nullptr) return false;
  value = v;
  return true;
}

// ---- files and directories --------------------------------------------------

bool read_file(const std::string& path, std::string& out) {
  int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  struct stat st;
  if (fstat(fd, &st) != 0) {
    int e = errno;
    close(fd);
    errno = e;
    return false;
  }
  if (!S_ISREG(st.st_mode)) {
    close(fd);
    errno = S_ISDIR(st.st_mode) ? EISDIR : EINVAL;
    return false;
  }
  char buf[65536];
  ssize_t n;
  while ((n = read(fd, buf, sizeof(buf))) > 0) {
    out.append(buf, static_cast<std::size_t>(n));
  }
  int e = (n < 0) ? errno : 0;
  close(fd);
  if (n < 0) {
    errno = e;
    return false;
  }
  return true;
}

static bool write_opened(int fd, const void* data, std::size_t len) {
  if (fd < 0) return false;
  const char* p = static_cast<const char*>(data);
  std::size_t left = len;
  while (left > 0) {
    ssize_t n = write(fd, p, left);
    if (n <= 0) {
      if (n < 0 && errno == EINTR) continue;
      int e = errno;
      close(fd);
      errno = e;
      return false;
    }
    p += n;
    left -= static_cast<std::size_t>(n);
  }
  if (close(fd) != 0) return false;
  return true;
}

bool write_file(const std::string& path, const void* data, std::size_t len) {
  return write_opened(open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644),
                      data, len);
}

bool write_new_file(const std::string& path, const void* data,
                    std::size_t len) {
  ::unlink(path.c_str());
  // O_EXCL: fails when the name is still there, also for a link.
  return write_opened(open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0644),
                      data, len);
}

bool create_file(const std::string& path, const void* data, std::size_t len) {
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0666);
  if (fd < 0) return false;
  if (write_opened(fd, data, len)) return true;
  const int e = errno;
  ::unlink(path.c_str());
  errno = e;
  return false;
}

bool copy_permissions(const std::string& from, const std::string& to) {
  struct stat st;
  if (::access(from.c_str(), W_OK) != 0 || ::stat(from.c_str(), &st) != 0)
    return false;
  // Only root can give a file away; for others it stays theirs.
  const int owner = ::chown(to.c_str(), st.st_uid, st.st_gid);
  (void)owner;
  return ::chmod(to.c_str(), st.st_mode & 0777) == 0;
}

// mkdir -p for `path` (mode 0700 for created components). True if it exists
// as a directory when done.
bool ensure_dir(const std::string& path) {
  if (path.empty()) return false;
  std::string acc;
  std::size_t i = 0;
  if (path[0] == '/') {
    acc = "/";
    i = 1;
  }
  while (i < path.size()) {
    std::size_t j = path.find('/', i);
    if (j == std::string::npos) j = path.size();
    std::string comp = path.substr(i, j - i);
    if (!comp.empty()) {
      if (!acc.empty() && acc.back() != '/') acc += '/';
      acc += comp;
      if (mkdir(acc.c_str(), 0700) != 0 && errno != EEXIST) return false;
      struct stat st;
      if (stat(acc.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) return false;
    }
    i = j + 1;
  }
  return true;
}

bool make_dir(const std::string& path) {
  return ::mkdir(path.c_str(), 0777) == 0;
}

bool is_regular_file(const std::string& path) {
  struct stat st;
  return ::stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool is_directory(const std::string& path) {
  struct stat st;
  return ::stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool is_readable(const std::string& path) {
  return ::access(path.c_str(), R_OK) == 0;
}

bool is_executable(const std::string& path) {
  return ::access(path.c_str(), X_OK) == 0;
}

void remove_file(const std::string& path) { ::unlink(path.c_str()); }

void remove_dir(const std::string& path) { ::rmdir(path.c_str()); }

bool rename_replace(const std::string& from, const std::string& to) {
  return ::rename(from.c_str(), to.c_str()) == 0;
}

std::string canonical_path(const std::string& path) {
  char buf[PATH_MAX];
  if (::realpath(path.c_str(), buf) != nullptr) return std::string(buf);
  return std::string();
}

FileKind file_kind(const std::string& path, long long* size) {
  struct stat st;
  if (::lstat(path.c_str(), &st) != 0) return FileKind::None;
  if (S_ISLNK(st.st_mode)) return FileKind::Link;
  if (S_ISDIR(st.st_mode)) return FileKind::Directory;
  if (!S_ISREG(st.st_mode)) return FileKind::Other;
  if (size != nullptr) *size = st.st_size;
  return FileKind::File;
}

bool has_trusted_owner(const std::string& path, const std::string& source) {
  struct stat link, file, src;
  if (::lstat(path.c_str(), &link) != 0 || ::stat(path.c_str(), &file) != 0 ||
      ::stat(source.c_str(), &src) != 0)
    return false;
  auto trusted = [&](uid_t uid) {
    return uid == 0 || uid == ::geteuid() || uid == src.st_uid;
  };
  return trusted(link.st_uid) && trusted(file.st_uid);
}

std::string current_dir() {
  char cwd[PATH_MAX];
  if (::getcwd(cwd, sizeof cwd) != nullptr) return std::string(cwd);
  return std::string();
}

// ---- locations -----------------------------------------------------------------

namespace {

std::string temp_base() {
  const char* t = std::getenv("TMPDIR");
  return (t != nullptr && t[0] != '\0') ? std::string(t) : std::string("/tmp");
}

}  // namespace

// A fresh mkdtemp directory under $TMPDIR (default /tmp). Empty on failure.
std::string make_temp_dir() {
  std::string base = temp_base();
  if (!ensure_dir(base)) return std::string();
  std::string tmpl = base + "/cstar-XXXXXX";
  std::vector<char> buf(tmpl.begin(), tmpl.end());
  buf.push_back('\0');
  if (mkdtemp(buf.data()) == nullptr) return std::string();
  return std::string(buf.data());
}

// $XDG_CACHE_HOME/cstar, falling back to ~/.cache/cstar ($HOME, then the
// passwd entry).
std::string cache_dir() {
  const char* xdg = std::getenv("XDG_CACHE_HOME");
  std::string base;
  if (xdg != nullptr && xdg[0] != '\0') {
    base = xdg;
  } else {
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] != '\0') {
      base = std::string(home) + "/.cache";
    } else {
      struct passwd* pw = getpwuid(getuid());
      if (pw == nullptr || pw->pw_dir == nullptr || pw->pw_dir[0] == '\0') {
        return std::string();
      }
      base = std::string(pw->pw_dir) + "/.cache";
    }
  }
  return base + "/cstar";
}

std::string process_tag() { return std::to_string(::getpid()); }

// ---- toolchain identity -------------------------------------------------------

// Toolchain identity: the run cache must not outlive the binary that
// produced it. A rebuilt/updated `cstar` has a new size/mtime, so compiler
// or codegen changes re-key every entry — a stale executable can never be
// served after a `make` (content-addressed keys cannot see .cpp changes).
// stat(/proc/self/exe) is microseconds; an unchanged binary yields an
// unchanged key, so hits stay hits.
std::string self_identity() {
  struct stat idst;
  if (::stat("/proc/self/exe", &idst) != 0) return std::string();
  char idbuf[72];
  int idn = std::snprintf(idbuf, sizeof idbuf, "|tc:%lld:%lld:%lld",
                          (long long)idst.st_size,
                          (long long)idst.st_mtim.tv_sec,
                          (long long)idst.st_mtim.tv_nsec);
  if (idn <= 0) return std::string();
  return std::string(idbuf, static_cast<std::size_t>(idn));
}

// The SDK layout (SPEC §10): <prefix>/bin/cstar beside <prefix>/toolchain/
// bin/clang. Found once per process; without a bundle, "clang" from PATH, as
// before (no Linux bundle exists yet).
std::string compiler() {
  static const std::string cc = [] {
    char buf[PATH_MAX];
    ssize_t n = ::readlink("/proc/self/exe", buf, sizeof buf - 1);
    if (n <= 0) return std::string("clang");
    buf[n] = '\0';
    std::string exe(buf);
    std::size_t slash = exe.rfind('/');
    if (slash == std::string::npos) return std::string("clang");
    std::string bundled = exe.substr(0, slash) + "/../toolchain/bin/clang";
    return ::access(bundled.c_str(), X_OK) == 0 ? bundled : std::string("clang");
  }();
  return cc;
}

std::string compiler_identity() {
  const std::string cc = compiler();
  struct stat st;
  if (cc == "clang" || ::stat(cc.c_str(), &st) != 0) return std::string();
  char buf[72];
  int n = std::snprintf(buf, sizeof buf, "|cc:%lld:%lld:%lld",
                        (long long)st.st_size, (long long)st.st_mtim.tv_sec,
                        (long long)st.st_mtim.tv_nsec);
  return n > 0 ? std::string(buf, static_cast<std::size_t>(n)) : std::string();
}

// ---- processes -------------------------------------------------------------------

// fork+execvp with stdio inherited. A close-on-exec pipe reports an execvp
// failure (errno) back to the parent, so "could not start" is told apart
// from "ran and failed".
CommandResult run_command(const std::vector<std::string>& args) {
  CommandResult r;
  std::vector<char*> argv;
  for (const std::string& s : args) argv.push_back(const_cast<char*>(s.c_str()));
  argv.push_back(nullptr);

  int pfd[2];
  if (pipe(pfd) != 0) {
    r.err = errno;
    return r;
  }
  if (fcntl(pfd[1], F_SETFD, FD_CLOEXEC) == -1) {
    r.err = errno;
    close(pfd[0]);
    close(pfd[1]);
    return r;
  }
  pid_t pid = fork();
  if (pid < 0) {
    r.err = errno;
    close(pfd[0]);
    close(pfd[1]);
    return r;
  }
  if (pid == 0) {
    close(pfd[0]);
    execvp(argv[0], argv.data());
    int e = errno;
    ssize_t nw = write(pfd[1], &e, sizeof(e));
    (void)nw;
    _exit(127);
  }
  close(pfd[1]);
  int e = 0;
  ssize_t nr = read(pfd[0], &e, sizeof(e));
  close(pfd[0]);
  int status = 0;
  for (;;) {
    pid_t w = waitpid(pid, &status, 0);
    if (w == pid) break;
    if (w < 0 && errno == EINTR) continue;
    r.err = errno;
    return r;
  }
  if (nr == static_cast<ssize_t>(sizeof(e))) {
    r.err = e;  // execvp failed in the child
    return r;
  }
  r.started = true;
  if (WIFEXITED(status)) {
    r.exited = true;
    r.code = WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    r.signal = WTERMSIG(status);
  }
  return r;
}

CommandResult capture_command(const std::vector<std::string>& args,
                              const std::string& input, bool quiet,
                              std::size_t limit, std::string& out) {
  CommandResult r;
  out.clear();
  std::vector<char*> argv;
  for (const std::string& s : args) argv.push_back(const_cast<char*>(s.c_str()));
  argv.push_back(nullptr);

  int output[2], error[2];
  if (::pipe2(output, O_CLOEXEC) != 0) {
    r.err = errno;
    return r;
  }
  if (::pipe2(error, O_CLOEXEC) != 0) {
    r.err = errno;
    ::close(output[0]);
    ::close(output[1]);
    return r;
  }
  const pid_t pid = ::fork();
  if (pid == 0) {
    bool ok = ::dup2(output[1], 1) >= 0;
    if (ok && !input.empty()) {
      const int fd = ::open(input.c_str(), O_RDONLY | O_CLOEXEC);
      ok = fd >= 0 && ::dup2(fd, 0) >= 0;
    }
    if (ok && quiet) {
      const int fd = ::open("/dev/null", O_WRONLY | O_CLOEXEC);
      ok = fd >= 0 && ::dup2(fd, 2) >= 0;
    }
    if (ok) ::execvp(argv[0], argv.data());
    const int e = errno;
    const ssize_t n = ::write(error[1], &e, sizeof e);
    (void)n;
    ::_exit(127);
  }
  r.err = errno;
  ::close(output[1]);
  ::close(error[1]);
  if (pid > 0) {
    r.err = 0;
    int e = 0;
    ssize_t n;
    do n = ::read(error[0], &e, sizeof e);
    while (n < 0 && errno == EINTR);
    r.started = n == 0;
    if (!r.started) r.err = e;
    std::vector<char> buf(1 << 16);
    for (;;) {
      n = ::read(output[0], buf.data(), buf.size());
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) break;
      out.append(buf.data(), static_cast<std::size_t>(n));
      if (out.size() > limit) {
        ::kill(pid, SIGKILL);
        break;
      }
    }
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    r.exited = r.started && WIFEXITED(status);
    if (WIFEXITED(status)) r.code = WEXITSTATUS(status);
    if (WIFSIGNALED(status)) r.signal = WTERMSIG(status);
  }
  ::close(output[0]);
  ::close(error[0]);
  return r;
}

const std::vector<std::string>& program_link_args() {
  static const std::vector<std::string> args = {"-lm", "-lcurl"};
  return args;
}

namespace {

std::vector<char*> program_argv(const std::string& bin,
                                const std::vector<std::string>& args) {
  std::vector<char*> argv;
  argv.push_back(const_cast<char*>(bin.c_str()));
  for (const std::string& s : args) argv.push_back(const_cast<char*>(s.c_str()));
  argv.push_back(nullptr);
  return argv;
}

}  // namespace

// Without `delete_after`: execv in place (the driver becomes the program).
//
// With `delete_after`, a cache-less build's executable runs without being
// left behind (it was known issue #8): `bin` is the only file left in its
// scratch directory, so open it, unlink it, remove the directory, then exec
// the open descriptor. The kernel keeps the file alive through the
// descriptor and then the running image, and frees it when the program
// exits. The driver is still *replaced* by the program — same pid, argv,
// environment, stdio, signals and exit status, with no parent left to
// forward anything; only /proc/self/exe now ends in " (deleted)". O_CLOEXEC
// is safe because the program is an ELF executable, not a script that
// would need to reopen the descriptor. The file and directory are gone
// whether or not the exec succeeds.
bool run_program(const std::string& bin, const std::vector<std::string>& args,
                 bool delete_after, int* exit_code) {
  (void)exit_code;  // success replaces the process, so it is never written
  std::vector<char*> argv = program_argv(bin, args);
  if (!delete_after) {
    execv(bin.c_str(), argv.data());
    return false;
  }
  int fd = ::open(bin.c_str(), O_RDONLY | O_CLOEXEC);
  int open_err = errno;
  ::unlink(bin.c_str());
  std::size_t slash = bin.rfind('/');
  if (slash != std::string::npos) ::rmdir(bin.substr(0, slash).c_str());
  if (fd < 0) {
    errno = open_err;
    return false;
  }
  ::fexecve(fd, argv.data(), environ);
  int exec_err = errno;
  ::close(fd);
  errno = exec_err;
  return false;
}

// ---- background programs (SPEC §10.1) ---------------------------------------------

std::string state_dir() {
  const char* xdg = std::getenv("XDG_STATE_HOME");
  if (xdg != nullptr && xdg[0] == '/') return std::string(xdg) + "/cstar";
  const char* home = std::getenv("HOME");
  if (home == nullptr || home[0] != '/') {
    struct passwd* pw = getpwuid(getuid());
    home = pw != nullptr ? pw->pw_dir : nullptr;
  }
  if (home == nullptr || home[0] != '/') return std::string();
  return std::string(home) + "/.local/state/cstar";
}

std::vector<std::string> list_dir(const std::string& path) {
  std::vector<std::string> names;
  DIR* d = ::opendir(path.c_str());
  if (d == nullptr) return names;
  while (struct dirent* e = ::readdir(d)) {
    const std::string name = e->d_name;
    if (name != "." && name != "..") names.push_back(name);
  }
  ::closedir(d);
  return names;
}

void remove_tree(const std::string& path) {
  if (file_kind(path, nullptr) != FileKind::Directory) {
    remove_file(path);
    return;
  }
  for (const std::string& name : list_dir(path)) remove_tree(path + "/" + name);
  remove_dir(path);
}

bool change_dir(const std::string& path) { return ::chdir(path.c_str()) == 0; }

void set_env(const char* name, const std::string& value) {
  ::setenv(name, value.c_str(), 1);
}

void unset_env(const char* name) { ::unsetenv(name); }

std::intptr_t lock_file(const std::string& path, bool wait) {
  int fd = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (fd < 0) return -1;
  while (::flock(fd, LOCK_EX | (wait ? 0 : LOCK_NB)) != 0) {
    if (errno == EINTR) continue;
    int e = errno;
    ::close(fd);
    errno = e;
    return -1;
  }
  return fd;
}

void unlock_file(std::intptr_t lock) {
  if (lock >= 0) ::close(static_cast<int>(lock));
}

bool lock_is_held(const std::string& path) {
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  bool held = ::flock(fd, LOCK_SH | LOCK_NB) != 0 && errno == EWOULDBLOCK;
  ::close(fd);
  return held;
}

long long append_file(const std::string& path, const std::string& data) {
  int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
  if (fd < 0) return -1;
  const char* p = data.data();
  std::size_t left = data.size();
  long long size = -1;
  while (left > 0) {
    ssize_t n = ::write(fd, p, left);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    p += n;
    left -= static_cast<std::size_t>(n);
  }
  struct stat st;
  if (left == 0 && ::fstat(fd, &st) == 0) size = st.st_size;
  ::close(fd);
  return size;
}

bool read_file_from(const std::string& path, long long offset, std::string& out,
                    std::string& id, long long& size) {
  int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return false;
  struct stat st;
  bool ok = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
  if (ok) {
    id = std::to_string(st.st_dev) + ":" + std::to_string(st.st_ino);
    size = st.st_size;
    char buf[65536];
    while (offset < size) {
      ssize_t n = ::pread(fd, buf, sizeof buf, offset);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) break;
      out.append(buf, static_cast<std::size_t>(n));
      offset += n;
    }
  }
  ::close(fd);
  return ok;
}

namespace {

long long clock_ms(clockid_t clock) {
  struct timespec ts;
  ::clock_gettime(clock, &ts);
  return static_cast<long long>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

// A forked child reports the errno of what failed through this pipe; a
// successful exec closes it.
bool error_pipe(int fd[2]) { return ::pipe2(fd, O_CLOEXEC) == 0; }

[[noreturn]] void report_and_exit(int fd) {
  int e = errno;
  ssize_t n = ::write(fd, &e, sizeof e);
  (void)n;
  ::_exit(127);
}

bool read_error(int fd) {  // true: nothing failed
  int e = 0;
  ssize_t n;
  while ((n = ::read(fd, &e, sizeof e)) < 0 && errno == EINTR) {
  }
  ::close(fd);
  if (n == static_cast<ssize_t>(sizeof e)) {
    errno = e;
    return false;
  }
  return true;
}

// stdin, stdout and stderr, whichever numbers the sources have.
bool set_stdio(int in, int out, int err) {
  int src[3] = {in, out, err};
  for (int& s : src) {
    s = ::fcntl(s, F_DUPFD_CLOEXEC, 3);  // out of the way of 0, 1 and 2
    if (s < 0) return false;
  }
  for (int k = 0; k < 3; ++k) {
    if (::dup2(src[k], k) < 0) return false;
  }
  return true;
}

// Signals as a login shell starts a program: nothing blocked or ignored
// (`nohup` and some shells leave SIGHUP or SIGINT ignored).
void default_signals() {
  for (int s : {SIGHUP, SIGINT, SIGQUIT, SIGPIPE, SIGALRM, SIGTERM, SIGCHLD})
    ::signal(s, SIG_DFL);
  sigset_t none;
  sigemptyset(&none);
  ::sigprocmask(SIG_SETMASK, &none, nullptr);
}

void close_inherited(int keep) {
  std::vector<int> fds;
  if (DIR* d = ::opendir("/proc/self/fd")) {
    while (struct dirent* e = ::readdir(d)) {
      int fd = std::atoi(e->d_name);
      if (fd > 2 && fd != keep && fd != ::dirfd(d)) fds.push_back(fd);
    }
    ::closedir(d);
  }
  for (int fd : fds) ::close(fd);
}

volatile std::sig_atomic_t termination = 0;

}  // namespace

long long wall_ms() { return clock_ms(CLOCK_REALTIME); }
long long monotonic_ms() { return clock_ms(CLOCK_MONOTONIC); }
void sleep_ms(int ms) {
  struct timespec ts = {ms / 1000, (ms % 1000) * 1000000L};
  ::nanosleep(&ts, nullptr);  // a signal may end it early
}

// Two forks: the first child leads a new session and exits, so the second
// has no terminal, can never get one, and belongs to init.
bool spawn_detached(const std::vector<std::string>& args, const std::string& cwd) {
  char self[PATH_MAX];
  ssize_t len = ::readlink("/proc/self/exe", self, sizeof self - 1);
  if (len <= 0) return false;
  self[len] = '\0';
  std::vector<char*> argv = program_argv("cstar", args);
  int fd[2];
  if (!error_pipe(fd)) return false;
  pid_t pid = ::fork();
  if (pid < 0) {
    int e = errno;
    ::close(fd[0]);
    ::close(fd[1]);
    errno = e;
    return false;
  }
  if (pid == 0) {
    if (::setsid() < 0) report_and_exit(fd[1]);
    pid_t second = ::fork();
    if (second < 0) report_and_exit(fd[1]);
    if (second > 0) ::_exit(0);
    close_inherited(fd[1]);
    int nul = ::open("/dev/null", O_RDWR | O_CLOEXEC);
    if (nul < 0 || !set_stdio(nul, nul, nul) || ::chdir(cwd.c_str()) != 0)
      report_and_exit(fd[1]);
    default_signals();
    ::execv(self, argv.data());
    report_and_exit(fd[1]);
  }
  ::close(fd[1]);
  while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
  }
  return read_error(fd[0]);
}

bool spawn_child(const std::string& bin, const std::vector<std::string>& args,
                 const std::string& cwd, Child& child) {
  std::vector<char*> argv = program_argv(bin, args);
  int err[2], out[2];
  if (!error_pipe(err)) return false;
  if (!error_pipe(out)) {
    int e = errno;
    ::close(err[0]);
    ::close(err[1]);
    errno = e;
    return false;
  }
  const pid_t parent = ::getpid();
  pid_t pid = ::fork();
  if (pid == 0) {
    ::setpgid(0, 0);
    // Ended with this supervisor, which may be gone already.
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (::getppid() != parent) ::_exit(127);
    int nul = ::open("/dev/null", O_RDONLY | O_CLOEXEC);
    if (nul < 0 || !set_stdio(nul, out[1], out[1]) || ::chdir(cwd.c_str()) != 0)
      report_and_exit(err[1]);
    ::setenv("PWD", cwd.c_str(), 1);
    default_signals();
    ::execv(bin.c_str(), argv.data());
    report_and_exit(err[1]);
  }
  int e = errno;
  ::close(err[1]);
  ::close(out[1]);
  if (pid < 0) {
    ::close(err[0]);
    ::close(out[0]);
    errno = e;
    return false;
  }
  ::setpgid(pid, pid);  // in both, so neither has to wait for the other
  if (!read_error(err[0])) {
    e = errno;
    while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
    }
    ::close(out[0]);
    errno = e;
    return false;
  }
  ::fcntl(out[0], F_SETFL, O_NONBLOCK);
  child = Child();
  child.pid = pid;
  child.output = out[0];
  return true;
}

namespace {

// What the pipe holds now, up to 1 MiB, so a program that never stops
// writing cannot keep the caller here.
void read_output(Child& child, std::string& out) {
  char buf[65536];
  for (std::size_t total = 0; child.output >= 0 && total < (1u << 20);) {
    ssize_t n = ::read(static_cast<int>(child.output), buf, sizeof buf);
    if (n > 0) {
      out.append(buf, static_cast<std::size_t>(n));
      total += static_cast<std::size_t>(n);
    } else if (n == 0) {
      ::close(static_cast<int>(child.output));
      child.output = -1;
    } else if (errno != EINTR) {
      return;  // empty for now
    }
  }
}

}  // namespace

bool wait_child(Child& child, int ms, std::string& out, CommandResult& result) {
  if (child.output >= 0) {
    struct pollfd p = {static_cast<int>(child.output), POLLIN, 0};
    if (::poll(&p, 1, ms) > 0) read_output(child, out);
  } else {
    // Usually the program is about to end; it may also have closed its output.
    sleep_ms(child.idle < 50 ? (ms < 5 ? ms : 5) : ms);
    if (child.idle < 50) ++child.idle;
  }
  const pid_t pid = static_cast<pid_t>(child.pid);
  siginfo_t info;
  std::memset(&info, 0, sizeof info);
  // Looked at, not collected: until then the group's id can't be reused.
  if (::waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOHANG | WNOWAIT) !=
          0 ||
      info.si_pid != pid) {
    return false;
  }
  ::kill(-pid, SIGKILL);
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
  }
  read_output(child, out);
  if (child.output >= 0) ::close(static_cast<int>(child.output));
  child = Child();
  result = CommandResult();
  result.started = true;
  if (WIFEXITED(status)) {
    result.exited = true;
    result.code = WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    result.signal = WTERMSIG(status);
  }
  return true;
}

void end_child(const Child& child, bool force) {
  if (child.pid > 0) ::kill(-static_cast<pid_t>(child.pid), force ? SIGKILL : SIGTERM);
}

void catch_termination() {
  struct sigaction sa;
  std::memset(&sa, 0, sizeof sa);
  sa.sa_handler = [](int) { termination = 1; };  // no SA_RESTART: waits end early
  for (int s : {SIGTERM, SIGINT, SIGHUP}) ::sigaction(s, &sa, nullptr);
}

bool termination_requested() { return termination != 0; }

namespace {

constexpr const char kUnit[] = "cstar-apps.service";

// The folder of the user's own systemd units; "" without a home directory.
std::string unit_dir() {
  std::string base;
  if (get_env("XDG_CONFIG_HOME", base) && is_absolute_path(base))
    return base + "/systemd/user";
  if (!get_env("HOME", base) || !is_absolute_path(base)) {
    const struct passwd* pw = getpwuid(getuid());
    base = pw != nullptr && pw->pw_dir != nullptr ? pw->pw_dir : "";
  }
  return is_absolute_path(base) ? base + "/.config/systemd/user" : std::string();
}

// Runs a fixed shell command; `out` gets the first line of all it printed.
bool shell(const char* command, std::string& out) {
  out.clear();
  std::FILE* p = ::popen(command, "r");
  if (p == nullptr) {
    out = std::strerror(errno);
    return false;
  }
  char buf[512];
  std::string all;
  while (std::size_t n = std::fread(buf, 1, sizeof buf, p)) all.append(buf, n);
  out = all.substr(0, all.find('\n'));
  return ::pclose(p) == 0;
}

// systemd's quoting: `%` starts a specifier and `$` a variable in a command.
std::string unit_word(const std::string& s, bool command) {
  std::string q = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') q += '\\';
    if (c == '%' || (c == '$' && command)) q += c;
    q += c;
  }
  return q + "\"";
}

}  // namespace

bool add_boot_entry(const std::vector<std::string>& args, std::string& note,
                    std::string& why) {
  const std::string dir = unit_dir();
  if (dir.empty()) {
    why = "HOME is not set";
    return false;
  }
  char self[PATH_MAX];
  const ssize_t len = ::readlink("/proc/self/exe", self, sizeof self - 1);
  if (len <= 0) {
    why = std::strerror(errno);
    return false;
  }
  const std::string exe(self, static_cast<std::size_t>(len));
  std::string command = unit_word(exe, false);
  for (const std::string& a : args) command += " " + unit_word(a, true);
  for (char c : command)
    if (static_cast<unsigned char>(c) < ' ') {
      why = "a path has a control character in it";
      return false;
    }
  // The apps' supervisors stay in this service's group after its command has
  // ended, and are asked to stop with it when the system goes down.
  const std::string unit =
      "# Written by `cstar enable`, removed when no app is enabled.\n"
      "[Unit]\n"
      "Description=cstar apps\n"
      "\n"
      "[Service]\n"
      "Type=oneshot\n"
      "RemainAfterExit=yes\n"
      "ExecStart=" + command + "\n"
      "\n"
      "[Install]\n"
      "WantedBy=default.target\n";
  std::string said;
  if (!shell("systemctl --user show-environment >/dev/null 2>&1", said)) {
    why = "there is no systemd user session here";
    return false;
  }
  const std::string path = dir + "/" + kUnit, fresh = path + ".tmp" + process_tag();
  if (!ensure_dir(dir) || !write_file(fresh, unit.data(), unit.size()) ||
      !rename_replace(fresh, path)) {
    why = "cannot write '" + path + "': " + std::strerror(errno);
    remove_file(fresh);
    return false;
  }
  if (!shell("systemctl --user daemon-reload 2>&1", said) ||
      !shell("systemctl --user --quiet enable cstar-apps.service 2>&1", said)) {
    why = "systemctl: " + said;
    return false;
  }
  const std::string uid = std::to_string(::getuid());
  const std::string query =
      "loginctl show-user " + uid + " --property=Linger 2>/dev/null";
  if (!shell(query.c_str(), said)) {  // logind doesn't know the user just now
    const struct passwd* pw = getpwuid(getuid());
    if (pw != nullptr &&
        is_regular_file(std::string("/var/lib/systemd/linger/") + pw->pw_name))
      return true;
  }
  if (said == "Linger=yes") return true;
  if (!shell(("loginctl enable-linger " + uid + " 2>&1").c_str(), said)) {
    why = "lingering can't be turned on for this account (an administrator can: "
          "loginctl enable-linger " + uid + "): " + said;
    return false;
  }
  note = "lingering is now on for this account, so its services run without a login";
  return true;
}

// Not through `systemctl disable`: this works without a user session too.
bool remove_boot_entry(std::string& why) {
  const std::string dir = unit_dir();
  if (dir.empty()) return true;
  const std::string path = dir + "/" + kUnit;
  const std::string link = dir + "/default.target.wants/" + kUnit;
  struct stat st;
  if (::lstat(path.c_str(), &st) != 0 && ::lstat(link.c_str(), &st) != 0) return true;
  for (const std::string& f : {link, path})
    if (::unlink(f.c_str()) != 0 && errno != ENOENT) {
      why = "'" + f + "': " + std::strerror(errno);
      return false;
    }
  std::string said;
  shell("systemctl --user daemon-reload >/dev/null 2>&1", said);
  return true;
}

}  // namespace platform
}  // namespace cstar
