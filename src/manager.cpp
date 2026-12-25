// src/manager.cpp — background programs (SPEC §10.1).
//
// Every app has its own supervisor: a detached `cstar` that runs the program,
// writes its output to the log and starts it again after a crash. There is no
// central service, so nothing runs when no app does, and one app's trouble
// stays its own.
//
//   <state>/apps/<key>/   settings, status, stop, log, log.1, app-<launch>
//   <state>/locks/        <key>.command, <key>.running, .boot (never removed: a
//                         lock on a removed file would lock out nobody)
//
// The key is the app's name in lower case.
//   * `<key>.command` is held by the commands that change an app, so two of
//     them never overlap for one app.
//   * `.boot` (no app can have that name) is held, after `<key>.command`, while
//     the enabled apps and the system's one entry for them change together.
//   * `<key>.running` is held by the supervisor for its whole life. The OS
//     releases it however the supervisor ends, so it alone says whether an
//     app is running; the status file and process ids are only shown.
//   * `stop` is a request: the supervisor looks for the file.
// The environment is not stored, because it often holds secrets.
//
// Every operating-system call goes through src/platform.h.
#include "manager.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "platform.h"

namespace cstar {
namespace {

namespace platform = cstar::platform;

constexpr const char kSuperviseWord[] = "--supervise-app";  // internal
constexpr const char kBootWord[] = "--start-enabled";       // internal
constexpr int kPollMs = 250;             // how often a stop request is looked for
constexpr int kStopGraceMs = 5000;       // SIGTERM, then SIGKILL after this
constexpr int kStopLimitMs = 15000;      // the command gives up waiting
constexpr int kStartLimitMs = 10000;     // for the supervisor's first report
constexpr int kQuickRunMs = 10000;       // a run shorter than this is quick
constexpr int kMaxQuickCrashes = 8;
constexpr long long kLogLimit = 10LL * 1024 * 1024;
constexpr long kDefaultLines = 20;

// ---- names and places -------------------------------------------------------

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

bool alnum(char c) {
  return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool valid_name(const std::string& name) {
  if (name.empty() || name.size() > 64 || !alnum(name[0]) || name.back() == '.')
    return false;
  for (char c : name)
    if (!alnum(c) && c != '.' && c != '_' && c != '-') return false;
  // Windows takes these for devices, with any extension.
  const std::string stem = lower(name.substr(0, name.find('.')));
  if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") return false;
  if (stem.size() == 4 && (stem.compare(0, 3, "com") == 0 ||
                           stem.compare(0, 3, "lpt") == 0) &&
      stem[3] >= '0' && stem[3] <= '9')
    return false;
  return true;
}

// `tools/api.cst` -> `api`
std::string default_name(const std::string& source) {
  std::size_t start = source.size();
  while (start > 0 && !platform::is_path_separator(source[start - 1])) --start;
  return source.substr(start, source.size() - start - 4);
}

bool is_source(const std::string& path) {
  return path.size() >= 4 && path.compare(path.size() - 4, 4, ".cst") == 0;
}

struct App {
  std::string name, dir, command_lock, running_lock;
  std::string file(const std::string& leaf) const { return dir + "/" + leaf; }
};

App app_at(const std::string& state, const std::string& name) {
  const std::string key = lower(name);
  return App{name, state + "/apps/" + key, state + "/locks/" + key + ".command",
             state + "/locks/" + key + ".running"};
}

bool is_running(const App& app) { return platform::lock_is_held(app.running_lock); }

// ---- small files of `key=value` lines -------------------------------------------

using Fields = std::vector<std::pair<std::string, std::string>>;

std::string escaped(const std::string& s) {
  std::string out;
  for (char c : s) {
    if (c == '\\') {
      out += "\\\\";
    } else if (c == '\n') {
      out += "\\n";
    } else if (c == '\r') {
      out += "\\r";
    } else {
      out += c;
    }
  }
  return out;
}

std::string unescaped(const std::string& s) {
  std::string out;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (s[i] != '\\' || i + 1 == s.size()) {
      out += s[i];
      continue;
    }
    ++i;
    out += s[i] == 'n' ? '\n' : s[i] == 'r' ? '\r' : s[i];
  }
  return out;
}

// Written under another name and renamed, so a reader sees the old or the new
// contents, never a part.
bool write_fields(const std::string& path, const Fields& fields) {
  std::string text;
  for (const auto& f : fields) text += f.first + "=" + escaped(f.second) + "\n";
  const std::string tmp = path + ".tmp" + platform::process_tag();
  if (!platform::write_file(tmp, text.data(), text.size())) return false;
  // On Windows the rename fails for the moment in which a reader has it open.
  for (int i = 0; i < 40; ++i) {
    if (platform::rename_replace(tmp, path)) return true;
    platform::sleep_ms(5);
  }
  int e = errno;
  platform::remove_file(tmp);
  errno = e;
  return false;
}

// Whatever can be read; lines without `=` are skipped.
Fields read_fields(const std::string& path) {
  Fields fields;
  std::string text;
  if (!platform::read_file(path, text)) return fields;
  for (std::size_t i = 0; i < text.size();) {
    std::size_t end = text.find('\n', i);
    if (end == std::string::npos) end = text.size();
    const std::string line = text.substr(i, end - i);
    const std::size_t eq = line.find('=');
    if (eq != std::string::npos)
      fields.emplace_back(line.substr(0, eq), unescaped(line.substr(eq + 1)));
    i = end + 1;
  }
  return fields;
}

std::string field(const Fields& fields, const char* key) {
  for (const auto& f : fields)
    if (f.first == key) return f.second;
  return std::string();
}

long long number(const Fields& fields, const char* key) {
  return std::strtoll(field(fields, key).c_str(), nullptr, 10);
}

struct Settings {
  std::string name, source, folder, binary, launch;
  std::vector<std::string> args;
  bool boot = false;  // enabled: started with the computer
};

bool read_settings(const App& app, Settings& s) {
  const Fields f = read_fields(app.file("settings"));
  s = Settings{field(f, "name"), field(f, "source"), field(f, "folder"),
               field(f, "binary"), field(f, "launch"), {}, field(f, "boot") == "1"};
  for (const auto& one : f)
    if (one.first == "arg") s.args.push_back(one.second);
  // `end` is the last line: without it the file was cut short.
  return field(f, "end") == "1" && valid_name(s.name) && is_source(s.source) &&
         !s.folder.empty();
}

bool write_settings(const App& app, const Settings& s) {
  Fields f = {{"name", s.name},     {"source", s.source}, {"folder", s.folder},
              {"binary", s.binary}, {"launch", s.launch}};
  for (const std::string& a : s.args) f.emplace_back("arg", a);
  if (s.boot) f.emplace_back("boot", "1");
  f.emplace_back("end", "1");
  return write_fields(app.file("settings"), f);
}

struct Status {
  std::string launch, state, error;
  long long pid = 0, since = 0, restarts = 0;
};

Status read_status(const App& app) {
  const Fields f = read_fields(app.file("status"));
  Status s;
  s.launch = field(f, "launch");
  s.state = field(f, "state");
  s.error = field(f, "error");
  s.pid = number(f, "pid");
  s.since = number(f, "since");
  s.restarts = number(f, "restarts");
  return s;
}

void write_status(const App& app, const Status& s) {
  write_fields(app.file("status"), {{"launch", s.launch},
                                    {"state", s.state},
                                    {"pid", std::to_string(s.pid)},
                                    {"since", std::to_string(s.since)},
                                    {"restarts", std::to_string(s.restarts)},
                                    {"error", s.error}});
}

// ---- the supervisor ---------------------------------------------------------------

class Log {
 public:
  explicit Log(const App& app) : app_(app) {  // it may be there from before
    std::string text, id;
    if (platform::read_file_from(app_.file("log"), 0, text, id, size_))
      line_open_ = !text.empty() && text.back() != '\n';
  }

  void output(const std::string& text) {
    if (text.empty()) return;
    if (size_ >= kLogLimit &&
        platform::rename_replace(app_.file("log"), app_.file("log.1")))
      size_ = 0;
    const long long size = platform::append_file(app_.file("log"), text);
    if (size >= 0) size_ = size;  // a full disk loses output, not the program
    line_open_ = text.back() != '\n';
  }

  void note(const std::string& text) {
    std::time_t now = static_cast<std::time_t>(platform::wall_ms() / 1000);
    char when[32] = "";
    if (const std::tm* t = std::localtime(&now))
      std::strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S ", t);
    output((line_open_ ? "\n[cstar] " : "[cstar] ") + (when + text) + "\n");
  }

 private:
  const App& app_;
  long long size_ = 0;
  bool line_open_ = false;
};

std::string how_it_ended(const platform::CommandResult& r) {
  return r.signal != 0 ? "ended by signal " + std::to_string(r.signal)
                       : "exited with code " + std::to_string(r.code);
}

// The whole life of one app, from `start` to its end. Nobody reads this
// process's output or exit code: the status file and the log say it all.
int supervise(const App& app, const std::string& launch) {
  // `list` can hold the lock for a moment, so one failure means nothing.
  std::intptr_t lock = -1;
  for (int i = 0; i < 500 && lock == -1; ++i) {
    lock = platform::lock_file(app.running_lock, false);
    if (lock == -1) platform::sleep_ms(10);
  }
  Settings set;
  if (lock == -1 || !read_settings(app, set) || set.launch != launch) return 1;
  platform::catch_termination();
  platform::set_env("CSTAR_UNBUFFERED", "1");

  const auto stop_requested = [&] {
    return platform::termination_requested() ||
           platform::is_regular_file(app.file("stop"));
  };
  Log log(app);
  Status st;
  st.launch = launch;
  int quick_crashes = 0;
  for (;;) {
    platform::Child child;
    if (!platform::spawn_child(app.file(set.binary), set.args, set.folder, child)) {
      st.state = "failed";
      st.pid = 0;
      st.error = std::strerror(errno);
      log.note("cannot start the program in '" + set.folder + "': " + st.error);
      break;
    }
    const long long started = platform::monotonic_ms();
    st.state = "running";
    st.pid = child.pid;
    st.since = platform::wall_ms();
    log.note("started, process " + std::to_string(child.pid));
    write_status(app, st);

    long long stop_at = -1;  // when SIGTERM was sent
    bool forced = false;
    platform::CommandResult result;
    for (bool ended = false; !ended;) {
      std::string out;
      ended = platform::wait_child(child, kPollMs, out, result);
      log.output(out);
      if (ended) break;
      const long long now = platform::monotonic_ms();
      if (stop_at < 0 && stop_requested()) {
        stop_at = now;
        platform::end_child(child, false);
      } else if (stop_at >= 0 && !forced && now - stop_at >= kStopGraceMs) {
        forced = true;
        platform::end_child(child, true);
      }
    }
    st.pid = 0;
    if (stop_at >= 0 || stop_requested()) {
      st.state = "stopped";
      log.note("stopped");
      break;
    }
    if (result.signal == 0 && result.code == 0) {
      st.state = "finished";
      log.note("finished");
      break;
    }
    if (platform::monotonic_ms() - started >= kQuickRunMs) quick_crashes = 0;
    if (++quick_crashes == kMaxQuickCrashes) {
      st.state = "failed";
      log.note(how_it_ended(result) + "; it ended " +
               std::to_string(kMaxQuickCrashes) + " times in a row within " +
               std::to_string(kQuickRunMs / 1000) + " s, so it is not started again");
      break;
    }
    const int delay = 100 << (quick_crashes - 1);
    char seconds[16];
    std::snprintf(seconds, sizeof seconds, "%.1f", delay / 1000.0);
    log.note(how_it_ended(result) + "; starting again in " + seconds + " s");
    st.state = "waiting";
    write_status(app, st);
    const long long until = platform::monotonic_ms() + delay;
    bool stop = false;
    for (long long left = delay; !(stop = stop_requested()) && left > 0;
         left = until - platform::monotonic_ms())
      platform::sleep_ms(left < kPollMs ? static_cast<int>(left) : kPollMs);
    if (stop) {
      st.state = "stopped";
      log.note("stopped");
      break;
    }
    ++st.restarts;
  }
  write_status(app, st);
  return 0;  // the lock goes with the process, so nobody sees two supervisors
}

// ---- the commands -------------------------------------------------------------------

int fail(const std::string& message) {
  std::fprintf(stderr, "error: %s\n", message.c_str());
  return 1;
}

int fail_errno(const std::string& message) {
  return fail(message + ": " + std::strerror(errno));
}

int no_such_app(const std::string& name) {
  return fail("no app named '" + name + "'");
}

class CommandLock {
 public:
  explicit CommandLock(const App& app)
      : lock_(platform::lock_file(app.command_lock, true)) {}
  ~CommandLock() { platform::unlock_file(lock_); }
  CommandLock(const CommandLock&) = delete;
  CommandLock& operator=(const CommandLock&) = delete;
  bool ok() const { return lock_ != -1; }

 private:
  std::intptr_t lock_;
};

// Returns when the supervisor, and with it the program, is gone.
bool stop_app(const App& app) {
  if (!is_running(app)) return true;
  if (!platform::write_file(app.file("stop"), "", 0)) return false;
  const long long until = platform::monotonic_ms() + kStopLimitMs;
  while (is_running(app)) {
    if (platform::monotonic_ms() > until) {
      errno = ETIMEDOUT;
      return false;
    }
    platform::sleep_ms(20);
  }
  platform::remove_file(app.file("stop"));
  return true;
}

void remove_binaries(const App& app, const std::string& keep) {
  for (const std::string& f : platform::list_dir(app.dir))
    if (f.compare(0, 4, "app-") == 0 && f != keep) platform::remove_file(app.file(f));
}

void new_launch(Settings& set) {
  set.launch = std::to_string(platform::wall_ms()) + "-" + platform::process_tag();
}

// Starts the supervisor for the settings just written, and waits until it says
// that the program runs.
int start_supervisor(const App& app, const Settings& set, const char* verb) {
  if (!platform::spawn_detached({kSuperviseWord, lower(set.name), set.launch}, app.dir))
    return fail_errno("cannot start app '" + set.name + "'");
  const long long until = platform::monotonic_ms() + kStartLimitMs;
  for (;;) {
    const Status st = read_status(app);
    if (st.launch == set.launch && !st.state.empty()) {
      if (!st.error.empty())
        return fail("cannot start app '" + set.name + "': " + st.error);
      break;
    }
    if (platform::monotonic_ms() > until)
      return fail("cannot start app '" + set.name + "': its supervisor does not answer");
    platform::sleep_ms(5);
  }
  std::printf("%s '%s'\n", verb, set.name.c_str());
  return 0;
}

// Compiles and starts `set`, replacing a running app only once the new
// program is there. The caller holds the command lock.
int launch(const App& app, Settings set, const ManagerHooks& hooks,
           const char* verb) {
  if (!platform::ensure_dir(app.dir))
    return fail_errno("cannot create folder '" + app.dir + "'");
  if (!platform::change_dir(set.folder))
    return fail_errno("cannot use folder '" + set.folder + "'");
  new_launch(set);
  set.binary = "app-" + set.launch + platform::exe_suffix();

  const auto discard = [&] {
    platform::remove_file(app.file(set.binary));
    platform::remove_dir(app.dir);  // only when nothing else is in it
  };
  if (hooks.build(set.source, app.file(set.binary)) != 0) {
    discard();
    return 1;
  }
  if (!stop_app(app)) {
    int e = errno;
    discard();
    errno = e;
    return fail_errno("cannot stop app '" + set.name + "'");
  }
  platform::remove_file(app.file("stop"));
  if (!write_settings(app, set)) {
    int e = errno;
    discard();
    errno = e;
    return fail_errno("cannot write to folder '" + app.dir + "'");
  }
  remove_binaries(app, set.binary);
  return start_supervisor(app, set, verb);
}

// ---- starting with the computer ---------------------------------------------------

std::vector<std::string> app_keys(const std::string& state) {
  std::vector<std::string> keys;
  for (const std::string& key : platform::list_dir(state + "/apps"))
    if (valid_name(key)) keys.push_back(key);
  std::sort(keys.begin(), keys.end());
  return keys;
}

// Changes the app's setting and the system's entry together; the caller holds
// the command lock. The entry never lacks an enabled app. If this is
// interrupted it can be there without one, which does no harm.
int set_boot(const std::string& state, const App& app, Settings set, bool on) {
  const std::string path = state + "/locks/.boot";
  const std::intptr_t lock = platform::lock_file(path, true);
  if (lock == -1) return fail_errno("cannot lock '" + path + "'");
  std::string note, why;
  int rc = 0;
  if (on) {
    // The system's own environment may not have this one.
    std::vector<std::string> args = {kBootWord};
    std::string home;
    if (platform::get_env("XDG_STATE_HOME", home) && platform::is_absolute_path(home))
      args.push_back(home);
    if (!platform::add_boot_entry(args, note, why))
      rc = fail("cannot start apps with the computer: " + why);
  }
  if (rc == 0 && set.boot != on) {
    set.boot = on;
    if (!write_settings(app, set))
      rc = fail_errno("cannot write to folder '" + app.dir + "'");
  }
  if (!on || rc != 0) {
    bool any = false;
    for (const std::string& key : app_keys(state)) {
      Settings other;
      any = any || (read_settings(app_at(state, key), other) && other.boot);
    }
    if (!any && !platform::remove_boot_entry(why) && rc == 0)
      rc = fail("cannot remove the entry that starts apps with the computer: " + why);
  }
  platform::unlock_file(lock);
  if (!note.empty() && rc == 0) std::printf("%s\n", note.c_str());
  return rc;
}

// What the entry runs. One app's trouble is in its own log and status, and
// never the exit code: systemd would end the apps that did start.
int start_enabled(const std::string& state) {
  for (const std::string& key : app_keys(state)) {
    const App app = app_at(state, key);
    CommandLock lock(app);
    Settings set;
    if (!lock.ok() || !read_settings(app, set) || !set.boot || is_running(app))
      continue;
    new_launch(set);
    platform::remove_file(app.file("stop"));
    if (write_settings(app, set))
      start_supervisor(app, set, "started");
    else
      fail_errno("cannot write to folder '" + app.dir + "'");
  }
  return 0;
}

int cmd_start(const std::string& state, const std::vector<std::string>& args,
              const ManagerHooks& hooks) {
  std::string name, target;
  bool named = false;
  std::size_t i = 1;
  for (; i < args.size() && !args[i].empty() && args[i][0] == '-'; ++i) {
    if (args[i] != "--name") return hooks.usage_error("unknown option '" + args[i] + "'");
    if (named) return hooks.usage_error("'--name' given more than once");
    if (++i == args.size()) return hooks.usage_error("'--name' requires a name");
    name = args[i];
    named = true;
  }
  if (i < args.size()) {
    target = args[i++];
  } else {
    target = hooks.default_entry;
    if (!platform::is_regular_file(target))
      return hooks.usage_error("no source file given and ./" + target +
                               " does not exist");
  }

  if (!is_source(target)) {  // the name of an app that is there
    if (!valid_name(target)) return hooks.source_path_error(target);
    const App app = app_at(state, target);
    CommandLock lock(app);
    Settings set;
    if (!lock.ok()) return fail_errno("cannot lock '" + app.command_lock + "'");
    if (!read_settings(app, set)) {
      for (const char* old : {".pen", ".pent"}) {
        const std::size_t n = std::strlen(old);
        if (target.size() > n && target.compare(target.size() - n, n, old) == 0)
          return hooks.source_path_error(target);
      }
      return no_such_app(target);
    }
    if (named || i < args.size())
      return hooks.usage_error("'start " + target + "' takes no other arguments");
    if (is_running(app))
      return fail("app '" + set.name + "' is already running (cstar restart " +
                  set.name + ")");
    return launch(app, set, hooks, "started");
  }

  if (!named) name = default_name(target);
  if (!valid_name(name)) return hooks.usage_error("invalid app name '" + name + "'");
  Settings set;
  set.name = name;
  set.source = target;
  set.folder = platform::current_dir();
  set.args.assign(args.begin() + static_cast<long>(i), args.end());
  if (set.folder.empty()) return fail_errno("cannot read the current folder");

  const App app = app_at(state, name);
  CommandLock lock(app);
  if (!lock.ok()) return fail_errno("cannot lock '" + app.command_lock + "'");
  Settings old;
  if (read_settings(app, old)) {
    if (is_running(app))
      return fail("app '" + old.name + "' is already running (cstar restart " +
                  old.name + ")");
    const auto full = [](const Settings& s) {
      return platform::is_absolute_path(s.source) ? s.source
                                                  : s.folder + "/" + s.source;
    };
    // `x.cst` and `./x.cst` are one file; a file that is gone has only its name.
    const auto real = [&](const Settings& s) {
      const std::string path = platform::canonical_path(full(s));
      return path.empty() ? full(s) : path;
    };
    if (old.folder != set.folder || real(old) != real(set))
      return fail("app '" + old.name + "' already exists for '" + full(old) +
                  "'; choose a name with --name, or delete it first");
    set.boot = old.boot;
  }
  return launch(app, set, hooks, "started");
}

int cmd_stop(const App& app, const Settings& set) {
  if (!is_running(app)) {
    std::printf("app '%s' is not running\n", set.name.c_str());
    return 0;
  }
  if (!stop_app(app)) return fail_errno("cannot stop app '" + set.name + "'");
  std::printf("stopped '%s'\n", set.name.c_str());
  return 0;
}

// Only files that belong to an app are removed, and the folder only if it is
// empty then.
int cmd_delete(const std::string& state, const App& app, const Settings& set) {
  if (!stop_app(app)) return fail_errno("cannot stop app '" + set.name + "'");
  if (set.boot && set_boot(state, app, set, false) != 0) return 1;
  // Last, so that an interrupted delete can be repeated.
  const std::string settings = "settings";
  for (const std::string& f : platform::list_dir(app.dir)) {
    const std::string stem = f.substr(0, f.find(".tmp"));
    if (f.compare(0, 4, "app-") == 0 || f == "log" || f == "log.1" || f == "stop" ||
        stem == "status" || (stem == settings && f != settings))
      platform::remove_file(app.file(f));
  }
  platform::remove_file(app.file(settings));
  platform::remove_dir(app.dir);
  std::printf("deleted '%s'\n", set.name.c_str());
  return 0;
}

std::string duration(long long ms) {
  const long long s = ms > 0 ? ms / 1000 : 0;
  const auto two = [](long long a, const char* x, long long b, const char* y) {
    return std::to_string(a) + x + " " + std::to_string(b) + y;
  };
  if (s < 60) return std::to_string(s) + "s";
  if (s < 3600) return two(s / 60, "m", s % 60, "s");
  if (s < 86400) return two(s / 3600, "h", s / 60 % 60, "m");
  return two(s / 86400, "d", s / 3600 % 24, "h");
}

int cmd_list(const std::string& state) {
  std::vector<std::vector<std::string>> rows = {
      {"NAME", "STATUS", "PID", "UPTIME", "RESTARTS", "BOOT", "SOURCE"}};
  for (const std::string& key : app_keys(state)) {
    const App app = app_at(state, key);
    Settings set;
    if (!read_settings(app, set)) continue;
    Status st = read_status(app);
    const bool alive = is_running(app);
    // A supervisor that was killed left its last status behind.
    if (!alive && st.state != "finished" && st.state != "failed") st.state = "stopped";
    // Read just before the supervisor ended, or not written yet.
    if (alive && st.state != "waiting") st.state = "running";
    const bool up = alive && st.state == "running" && st.pid > 0;
    rows.push_back({set.name, st.state, up ? std::to_string(st.pid) : "-",
                    up ? duration(platform::wall_ms() - st.since) : "-",
                    std::to_string(st.restarts), set.boot ? "yes" : "no",
                    platform::is_absolute_path(set.source)
                        ? set.source
                        : set.folder + "/" + set.source});
  }
  if (rows.size() == 1) {
    std::printf("no apps\n");
    return 0;
  }
  std::vector<std::size_t> width(rows[0].size(), 0);
  for (const auto& r : rows)
    for (std::size_t c = 0; c < r.size(); ++c) width[c] = std::max(width[c], r[c].size());
  for (const auto& r : rows) {
    std::string line;
    for (std::size_t c = 0; c < r.size(); ++c) {
      line += r[c];
      if (c + 1 < r.size()) line.append(width[c] - r[c].size() + 2, ' ');
    }
    std::printf("%s\n", line.c_str());
  }
  return 0;
}

std::string last_lines(const std::string& text, long n) {
  if (n == 0) return std::string();
  std::size_t at = text.size();
  if (at > 0 && text[at - 1] == '\n') --at;
  while (at > 0) {
    if (text[at - 1] == '\n' && --n == 0) break;
    --at;
  }
  return text.substr(at);
}

int cmd_logs(const App& app, long lines, bool follow) {
  const std::string log = app.file("log"), previous = app.file("log.1");
  std::string id, old_id, text, old;
  long long at = 0, size = 0;
  for (;;) {  // both files, not one of them twice around a rotation
    text.clear();
    old.clear();
    id.clear();
    old_id.clear();
    at = 0;
    if (platform::read_file_from(log, 0, text, id, size))
      at = static_cast<long long>(text.size());
    platform::read_file_from(previous, 0, old, old_id, size);
    if (id.empty() || id != old_id) break;
  }
  const auto put = [](const std::string& s) {
    std::fwrite(s.data(), 1, s.size(), stdout);
    return std::fflush(stdout) == 0;
  };
  if (!put(last_lines(old + text, lines))) return 1;
  while (follow) {
    platform::sleep_ms(100);
    if (!platform::is_directory(app.dir)) break;  // deleted
    std::string now_id;
    text.clear();
    if (!platform::read_file_from(log, at, text, now_id, size)) continue;
    if (now_id == id && size < at) {  // deleted and made again as the same file
      at = 0;
      continue;
    }
    if (now_id != id) {
      // Renamed since: the rest of it first, then the new one from its start.
      std::string rest;
      if (!id.empty() && platform::read_file_from(previous, at, rest, old_id, size) &&
          old_id == id && !put(rest))
        return 1;
      id = now_id;
      at = 0;
      text.clear();
      if (!platform::read_file_from(log, 0, text, now_id, size) || now_id != id)
        continue;  // renamed again: the next turn sorts it out
    }
    at += static_cast<long long>(text.size());
    if (!text.empty() && !put(text)) return 1;
  }
  return 0;
}

}  // namespace

bool is_manager_command(const std::string& word) {
  for (const char* w : {"start", "stop", "restart", "delete", "enable", "disable",
                        "list", "logs", kSuperviseWord, kBootWord})
    if (word == w) return true;
  return false;
}

int manager_main(const std::vector<std::string>& args, const ManagerHooks& hooks) {
  const std::string& command = args[0];
  if (command == kBootWord) {
    if (args.size() > 2) return 2;
    if (args.size() == 2) platform::set_env("XDG_STATE_HOME", args[1]);
  }
  const std::string state = platform::state_dir();
  if (state.empty()) return fail("cannot find a folder for the apps' data (HOME is not set)");
  if (command == kSuperviseWord) {
    if (args.size() != 3 || !valid_name(args[1])) return 2;
    return supervise(app_at(state, args[1]), args[2]);
  }
  if (command == "list") {
    if (args.size() != 1) return hooks.usage_error("'list' takes no arguments");
    return cmd_list(state);
  }
  if (!platform::ensure_dir(state + "/apps") || !platform::ensure_dir(state + "/locks"))
    return fail_errno("cannot create folder '" + state + "'");
  if (command == kBootWord) return start_enabled(state);
  if (command == "start") return cmd_start(state, args, hooks);

  // The others take the name of an app; logs has options too.
  std::string name;
  long lines = kDefaultLines;
  bool follow = false;
  for (std::size_t i = 1; i < args.size(); ++i) {
    if (command == "logs" && args[i] == "-f") {
      follow = true;
    } else if (command == "logs" && args[i] == "-n") {
      const std::string n = i + 1 < args.size() ? args[++i] : std::string();
      if (n.empty() || n.size() > 9 ||
          n.find_first_not_of("0123456789") != std::string::npos)
        return hooks.usage_error("'-n' requires a number of lines");
      lines = std::strtol(n.c_str(), nullptr, 10);
    } else if (!args[i].empty() && args[i][0] == '-') {
      return hooks.usage_error("unknown option '" + args[i] + "'");
    } else if (!name.empty()) {
      return hooks.usage_error("'" + command + "' takes one app name");
    } else {
      name = args[i];
    }
  }
  if (name.empty()) return hooks.usage_error("'" + command + "' requires an app name");
  if (!valid_name(name)) return no_such_app(name);
  const App app = app_at(state, name);
  Settings set;
  if (command == "logs") {
    if (!read_settings(app, set)) return no_such_app(name);
    return cmd_logs(app, lines, follow);
  }
  // Looked up before locking too, so a mistyped name leaves no lock file.
  if (!read_settings(app, set)) return no_such_app(name);
  CommandLock lock(app);
  if (!lock.ok()) return fail_errno("cannot lock '" + app.command_lock + "'");
  if (!read_settings(app, set)) return no_such_app(name);
  if (command == "stop") return cmd_stop(app, set);
  if (command == "delete") return cmd_delete(state, app, set);
  if (command == "enable" || command == "disable") {
    const int rc = set_boot(state, app, set, command == "enable");
    if (rc == 0) std::printf("%sd '%s'\n", command.c_str(), set.name.c_str());
    return rc;
  }
  return launch(app, set, hooks, "restarted");
}

}  // namespace cstar
