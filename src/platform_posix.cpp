// src/platform_posix.cpp — the POSIX (Linux) implementation of
// src/platform.h. The only file in the driver that includes POSIX headers.
#include "platform.h"

#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cstar {
namespace platform {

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

bool write_file(const std::string& path, const void* data, std::size_t len) {
  int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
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

namespace {

std::string shell_single_quote(const std::string& s) {
  std::string r = "'";
  for (char c : s) {
    if (c == '\'') {
      r += "'\\''";
    } else {
      r += c;
    }
  }
  r += "'";
  return r;
}

bool write_all(std::FILE* f, const char* data, std::size_t len) {
  std::size_t off = 0;
  while (off < len) {
    std::size_t n = std::fwrite(data + off, 1, len - off, f);
    if (n == 0) return false;
    off += n;
  }
  return true;
}

}  // namespace

// sha256(data), computed by piping it to `sha256sum` through popen. Returns
// "" if sha256sum is unavailable or anything else fails — silently.
std::string sha256sum_external(const std::string& data) {
  std::string td = temp_base();
  if (!ensure_dir(td)) return std::string();

  std::string tmpl = td + "/cstar-hash-XXXXXX";
  std::vector<char> buf(tmpl.begin(), tmpl.end());
  buf.push_back('\0');
  int fd = mkstemp(buf.data());
  if (fd < 0) return std::string();
  close(fd);
  std::string digest_path(buf.data());

  std::string cmd =
      "sha256sum > " + shell_single_quote(digest_path) + " 2>/dev/null";
  std::FILE* p = popen(cmd.c_str(), "w");
  if (p == nullptr) {
    ::unlink(digest_path.c_str());
    return std::string();
  }
  // A `sha256sum` that cannot start (missing binary — minimal containers)
  // closes the pipe on us; the next write would raise SIGPIPE and kill the
  // driver mid-compile, leaving scratch and the empty digest file behind
  // (exit 141). Ignore SIGPIPE across the write+pclose window instead: the
  // write then fails with EPIPE and the caller falls back to "no caching".
  struct sigaction ign, prev_pipe;
  ::sigemptyset(&ign.sa_mask);
  ign.sa_handler = SIG_IGN;
  ign.sa_flags = 0;
  ::sigaction(SIGPIPE, &ign, &prev_pipe);
  bool ok = write_all(p, data.data(), data.size());
  int rc = pclose(p);
  ::sigaction(SIGPIPE, &prev_pipe, nullptr);
  if (!ok || rc == -1 || !WIFEXITED(rc) || WEXITSTATUS(rc) != 0) {
    ::unlink(digest_path.c_str());
    return std::string();
  }
  std::string digest;
  if (!read_file(digest_path, digest)) {
    ::unlink(digest_path.c_str());
    return std::string();
  }
  ::unlink(digest_path.c_str());
  if (digest.size() < 64) return std::string();
  for (int i = 0; i < 64; ++i) {
    if (!std::isxdigit(static_cast<unsigned char>(digest[i]))) {
      return std::string();
    }
  }
  return digest.substr(0, 64);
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
int run_program(const std::string& bin, const std::vector<std::string>& args,
                bool delete_after) {
  std::vector<char*> argv = program_argv(bin, args);
  if (!delete_after) {
    execv(bin.c_str(), argv.data());
    return -1;
  }
  int fd = ::open(bin.c_str(), O_RDONLY | O_CLOEXEC);
  int open_err = errno;
  ::unlink(bin.c_str());
  std::size_t slash = bin.rfind('/');
  if (slash != std::string::npos) ::rmdir(bin.substr(0, slash).c_str());
  if (fd < 0) {
    errno = open_err;
    return -1;
  }
  ::fexecve(fd, argv.data(), environ);
  int exec_err = errno;
  ::close(fd);
  errno = exec_err;
  return -1;
}

}  // namespace platform
}  // namespace cstar
