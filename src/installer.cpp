// installer.cpp — see installer.h; the rules and messages are SPEC §16.5 to
// §16.10.
#include "installer.h"

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lockfile.h"
#include "packages.h"
#include "platform.h"
#include "sha256.h"

namespace cstar {

// ---- the choice of versions --------------------------------------------------

namespace {

// One wish for a package: who asks for which version or commit.
struct Wish {
  std::string who;
  std::string version;
  std::string rev;
};

struct Task {
  std::string who;
  std::string dir;
  Dependency dep;
};

void add_tasks(const std::string& who, const std::string& dir,
               const Manifest& m, std::deque<Task>& tasks) {
  for (const Dependency& d : m.dependencies) tasks.push_back({who, dir, d});
}

std::string quoted_name(const std::string& name) { return "'" + name + "'"; }

// "'scan' needs 1.2.0, 'report' needs 2.0.0", each once, lowest first.
std::string wishes_text(const std::vector<Wish>& wishes, bool versions,
                        bool revs, const std::string& rev_version) {
  std::vector<std::pair<std::vector<long>, std::string>> lines;
  for (const Wish& w : wishes) {
    if (w.rev.empty() ? !versions : !revs) continue;
    std::string text = w.who + " needs ";
    text += w.rev.empty() ? w.version : "commit " + w.rev;
    if (!w.rev.empty() && versions) text += " (version " + rev_version + ")";
    lines.emplace_back(
        w.rev.empty() ? version_numbers(w.version, 3) : std::vector<long>(),
        text);
  }
  std::sort(lines.begin(), lines.end());
  lines.erase(std::unique(lines.begin(), lines.end()), lines.end());
  std::string out;
  for (const auto& line : lines) out += (out.empty() ? "" : ", ") + line.second;
  return out;
}

}  // namespace

bool choose_packages(const Manifest& project, const std::string& dir,
                     const OpenPackage& open, Diagnostics& diags,
                     std::map<std::string, Choice>& out, std::string& error) {
  out.clear();
  error.clear();
  // Everything that is asked for is read, whatever is chosen in the end, so the
  // order makes no difference.
  std::deque<Task> tasks;
  std::map<std::string, std::string> places;  // name -> folder or URL
  std::map<std::string, std::vector<Wish>> wishes;
  std::map<std::string, std::map<std::string, Choice>> read;  // by wish
  auto key = [](const Dependency& d) {
    return !d.path.empty() ? "path" : d.rev.empty() ? d.version : d.rev;
  };
  if (!project.name.empty()) places[project.name] = dir;
  add_tasks("this project", dir, project, tasks);
  while (!tasks.empty()) {
    const Task t = std::move(tasks.front());
    tasks.pop_front();
    const std::string place =
        t.dep.git.empty() ? local_folder(t.dir, t.dep) : t.dep.git;
    if (!place.empty()) {
      const std::string& first =
          places.emplace(t.dep.name, place).first->second;
      if (!same_place(t.dep, first, place))
        return report_two_places(t.dep, first, place, diags);
    }
    if (!t.dep.git.empty())
      wishes[t.dep.name].push_back({t.who, t.dep.version, t.dep.rev});
    auto& known = read[t.dep.name];
    if (known.count(key(t.dep)) != 0) continue;
    Choice c;
    c.git = t.dep.git;
    if (!open(t.dep, t.dir, c.found)) return false;
    add_tasks(quoted_name(t.dep.name), c.found.dir, c.found.manifest, tasks);
    known.emplace(key(t.dep), std::move(c));
  }

  std::map<std::string, const Choice*> chosen;
  for (const auto& entry : wishes) {
    const std::string& name = entry.first;
    std::string rev;
    std::string highest;
    for (const Wish& w : entry.second) {
      if (w.rev.empty()) {
        if (highest.empty() ||
            version_numbers(highest, 3) < version_numbers(w.version, 3))
          highest = w.version;
      } else if (rev.empty()) {
        rev = w.rev;
      } else if (rev != w.rev) {
        error = "package '" + name + "' is needed as two commits: " +
                wishes_text(entry.second, false, true, "");
        return false;
      }
    }
    const Choice& c = read[name].at(rev.empty() ? highest : rev);
    const std::string version = rev.empty() ? highest : c.found.manifest.version;
    for (const Wish& w : entry.second) {
      if (!w.rev.empty() || version_suits(version, w.version)) continue;
      error = "no version of '" + name + "' suits everyone: " +
              wishes_text(entry.second, true, true, version);
      return false;
    }
    chosen[name] = &c;
  }

  // Only what is reached through the chosen versions.
  std::set<std::string> seen;
  add_tasks("", dir, project, tasks);
  while (!tasks.empty()) {
    const Dependency d = std::move(tasks.front().dep);
    tasks.pop_front();
    if (!seen.insert(d.name).second) continue;
    const Choice& c = d.git.empty() ? read[d.name].at("path") : *chosen[d.name];
    if (!d.git.empty()) out[d.name] = c;
    add_tasks("", "", c.found.manifest, tasks);
  }
  return true;
}

// ---- the files of a package ---------------------------------------------------

namespace {

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

// One part of a path, as every system can store it.
bool is_portable(const std::string& part) {
  if (part.empty() || part.back() == '.' || part.back() == ' ') return false;
  for (char c : part)
    if (static_cast<unsigned char>(c) < 0x20 || std::strchr("\\:*?\"<>|", c))
      return false;
  const std::string small = lower(part);
  if (small == ".git") return false;
  // Windows takes "con", "con.txt" and "con .txt" for the device.
  std::string base = small.substr(0, small.find('.'));
  while (!base.empty() && base.back() == ' ') base.pop_back();
  static const std::set<std::string> kDevices = {"con",    "prn",     "aux",
                                                 "nul",    "conin$",  "conout$",
                                                 "clock$"};
  if (kDevices.count(base) != 0) return false;
  if (base.compare(0, 3, "com") == 0 || base.compare(0, 3, "lpt") == 0) {
    const std::string n = base.substr(3);
    if ((n.size() == 1 && n[0] >= '0' && n[0] <= '9') || n == "\u00b9" ||
        n == "\u00b2" || n == "\u00b3")
      return false;
  }
  return true;
}

}  // namespace

std::string check_files(const std::string& name,
                        const std::vector<GitFile>& files) {
  const std::string package = "package '" + name + "'";
  if (files.size() > kMaxPackageFiles) return package + " is too large";
  long long bytes = 0;
  // Every file and folder, in small letters -> as written; a file has '\0' at
  // the end, so that it can't also be a folder or come twice.
  std::map<std::string, std::string> names;
  for (const GitFile& f : files) {
    if (f.kind != GitFile::Kind::File)
      return package +
             (f.kind == GitFile::Kind::Link ? " contains a link: '"
                                            : " contains a submodule: '") +
             shown(f.path) + "'";
    bool ok = is_valid_utf8(f.path);
    for (std::size_t at = 0; ok && at <= f.path.size();) {
      const std::size_t slash = f.path.find('/', at);
      const bool last = slash == std::string::npos;
      const std::size_t end = last ? f.path.size() : slash;
      ok = is_portable(f.path.substr(at, end - at));
      const std::string part = f.path.substr(0, end);
      const auto added =
          names.emplace(lower(part), last ? part + '\0' : part);
      ok = ok && (last ? added.second : added.first->second == part);
      at = end + 1;
    }
    if (!ok)
      return package + " has a file name that does not work on every system: '" +
             shown(f.path) + "'";
    bytes += f.size;
    if (f.size > kMaxPackageBytes || bytes > kMaxPackageBytes)
      return package + " is too large";
  }
  return std::string();
}

// ---- the command --------------------------------------------------------------

namespace {

constexpr const char* kNoGit =
    "'git' was not found on PATH; cstar downloads packages with it";

class Installer {
 public:
  explicit Installer(const std::string& cstar_version)
      : cstar_version_(cstar_version),
        folder_(packages_folder()),
        temp_(folder_ + "/.new"),
        git_(temp_) {}

  ~Installer() {
    if (lock_ == -1) return;
    platform::remove_tree(temp_);
    platform::unlock_file(lock_);
  }

  int install() {
    if (!open_project(false) || !install_all() || !save("")) return 1;
    if (!installed_any_) std::printf("everything is installed\n");
    return 0;
  }

  int add(const AddRequest& request) {
    if (!open_project(true)) return 1;
    Dependency dep;
    dep.name = request.name;
    dep.git = request.git;
    dep.version = request.version;
    dep.rev = request.rev;
    if (dep.git.empty()) {
      const Dependency* old = named(dep.name);
      if (old == nullptr)
        return fail("cstar.toml names no package '" + dep.name +
                    "'; add it with its git URL");
      if (old->git.empty()) return fail(used_from(*old));
      dep.git = old->git;
    }
    if (!identify(dep)) return 1;

    const Dependency* named_before = named(dep.name);
    const bool had = named_before != nullptr;
    const Dependency old = had ? *named_before : Dependency();
    // The package chooses its name: it must not take the place of another one.
    if (had && !same_repository(old.git, dep.git)) return fail(used_from(old));
    std::string text = text_;
    const bool changed = !had || old.git != dep.git ||
                         old.version != dep.version || old.rev != dep.rev;
    if (changed) {
      const std::string file = path_join(dir_, "cstar.toml");
      if (!edit_manifest(text_, cstar_version_, dep, text) ||
          !parse_manifest(file, text, cstar_version_, project_, diags_))
        return fail("cannot add the package to '" + file + "'");
    }
    // Another version of it in cstar.lock may suit, but is not the wish.
    const std::vector<LockedPackage> all = locked_;
    locked_.clear();
    for (const LockedPackage& p : all)
      if (p.name != dep.name ||
          (dep.rev.empty() ? p.version == dep.version : p.commit == dep.rev))
        locked_.push_back(p);
    if (!install_all()) return 1;
    locked_ = all;
    if (!save(changed ? text : "")) return 1;
    const std::string was = old.rev.empty() ? old.version : old.rev;
    const std::string now = dep.rev.empty() ? dep.version : dep.rev;
    if (!had)
      std::printf("added %s %s\n", dep.name.c_str(), now.c_str());
    else if (was != now)
      std::printf("%s %s -> %s\n", dep.name.c_str(), was.c_str(), now.c_str());
    else
      std::printf("%s %s is in cstar.toml already\n", dep.name.c_str(),
                  now.c_str());
    return 0;
  }

 private:
  const std::string cstar_version_;
  const std::string folder_;  // of all installed packages
  const std::string temp_;    // for git and for a package being written
  Git git_;
  Diagnostics diags_;
  std::string dir_;  // of the project
  std::string text_;  // of its cstar.toml
  Manifest project_;
  std::vector<LockedPackage> locked_;  // as in cstar.lock
  std::vector<LockedPackage> result_;  // what is to be there
  bool has_manifest_ = false;
  bool has_lock_ = false;
  std::intptr_t lock_ = -1;
  bool installed_any_ = false;

  static int fail(const std::string& message) {
    std::fflush(stdout);
    std::fprintf(stderr, "error: %s\n", message.c_str());
    return 1;
  }

  const Dependency* named(const std::string& name) const {
    for (const Dependency& d : project_.dependencies)
      if (d.name == name) return &d;
    return nullptr;
  }

  static std::string used_from(const Dependency& dep) {
    return "package '" + dep.name + "' is used from " +
           (dep.git.empty() ? "the folder '" + shown(dep.path)
                            : "'" + dep.git) +
           "'; delete that line of cstar.toml first";
  }

  // Finds the project, locks the cache and reads cstar.toml and cstar.lock.
  // Without a cstar.toml the current folder is the project when `may_be_new`.
  // False after an error.
  bool open_project(bool may_be_new) {
    const std::string here = platform::current_dir();
    const std::string start = project_start(here);
    dir_ = find_project(start);
    if (dir_.empty() && may_be_new) dir_ = start;
    if (dir_.empty()) {
      fail("no cstar.toml in this folder or above it");
      return false;
    }
    // Before reading: another cstar may be about to change these files.
    if (!prepare()) return false;

    std::string message;
    const std::string file = path_join(dir_, "cstar.toml");
    has_manifest_ =
        platform::file_kind(file, nullptr) != platform::FileKind::None;
    if (has_manifest_ || !may_be_new)
      message = read_project_file(file, here, text_);
    if (message.empty() &&
        !parse_manifest(file, text_, cstar_version_, project_, diags_))
      return false;

    const std::string lock_file = path_join(dir_, "cstar.lock");
    has_lock_ =
        platform::file_kind(lock_file, nullptr) != platform::FileKind::None;
    std::string text;
    if (message.empty() && has_lock_) {
      message = read_project_file(lock_file, here, text);
      if (message.empty()) message = read_lock(text, locked_);
    }
    if (!message.empty()) fail(message);
    return message.empty();
  }

  // Installs all that project_ needs; result_ is then the new cstar.lock.
  bool install_all() {
    bool suits = false;
    if (!follow_lock(result_, suits)) return false;
    if (!suits && !choose(result_)) return false;
    std::sort(result_.begin(), result_.end(),
              [](const LockedPackage& a, const LockedPackage& b) {
                return a.name < b.name;
              });
    return true;
  }

  // Replaces cstar.toml, when `manifest` is not empty, and cstar.lock, when it
  // changes. After an error both are as before.
  bool save(const std::string& manifest) {
    const std::string manifest_file = real_file("cstar.toml");
    const std::string lock_file = real_file("cstar.lock");
    const std::string lock = write_lock(result_);
    const bool new_manifest = !manifest.empty();
    const bool new_lock =
        has_lock_ ? lock != write_lock(locked_) : !result_.empty();
    std::string now;
    if (new_manifest &&
        (platform::read_file(manifest_file, now) != has_manifest_ ||
         now != text_)) {
      fail("'" + manifest_file +
           "' was changed in the meantime; run the command again");
      return false;
    }

    // Both are written before the first is replaced.
    std::string bad;
    bool put_back = false;
    if (new_manifest && !write_new(manifest_file, manifest, has_manifest_)) {
      bad = manifest_file;
    } else if (new_lock && !write_new(lock_file, lock, false)) {
      bad = lock_file;
    } else if (new_manifest && !replace(manifest_file)) {
      bad = manifest_file;
    } else if (new_lock && !replace(lock_file)) {
      bad = lock_file;
      put_back = new_manifest;
    } else {
      return true;
    }
    const std::string why = std::strerror(errno);
    if (put_back && !has_manifest_)
      platform::remove_file(manifest_file);
    else if (put_back && write_new(manifest_file, text_, true))
      replace(manifest_file);
    if (new_manifest) platform::remove_file(manifest_file + ".new");
    if (new_lock) platform::remove_file(lock_file + ".new");
    fail("cannot write '" + bad + "': " + why);
    return false;
  }

  // A file of the project; of a link, the file behind it.
  std::string real_file(const char* name) const {
    const std::string file = path_join(dir_, name);
    const std::string real = platform::canonical_path(file);
    return real.empty() ? file : real;
  }

  // Writes `<file>.new`; puts it in the place of `file`. False with errno set.
  static bool write_new(const std::string& file, const std::string& text,
                        bool keep_permissions) {
    const std::string fresh = file + ".new";
    return platform::write_new_file(fresh, text.data(), text.size()) &&
           (!keep_permissions || platform::copy_permissions(file, fresh));
  }

  static bool replace(const std::string& file) {
    return platform::rename_replace(file + ".new", file);
  }

  // Completes what the user asked for: the version and the package's name.
  bool identify(Dependency& dep) {
    if (dep.version.empty() && dep.rev.empty()) {
      switch (git_.highest_version(dep.git, dep.version)) {
        case Git::Result::Ok:
          break;
        case Git::Result::Missing:
          fail("there is no version in '" + dep.git +
               "' (a tag such as 'v1.0.0'); give the full id of a commit");
          return false;
        case Git::Result::NoGit:
          fail(kNoGit);
          return false;
        case Git::Result::Failed:
          fail("cannot read '" + dep.git + "'");
          return false;
      }
    }
    // Until its cstar.toml is read, it is called as in the URL.
    const std::string expected = dep.name;
    if (dep.name.empty()) {
      std::string url = dep.git;
      while (!url.empty() && url.back() == '/') url.pop_back();
      dep.name = shown(url.substr(url.find_last_of("/:") + 1));
      if (dep.name.size() > 4 &&
          dep.name.compare(dep.name.size() - 4, 4, ".git") == 0)
        dep.name.resize(dep.name.size() - 4);
    }
    Found found;
    found.commit = dep.rev;
    if (!download(dep.name, dep.git, dep.version, found.commit, nullptr))
      return false;
    if (!read_manifest(dep, found, nullptr)) return false;
    if (!expected.empty() && found.manifest.name != expected)
      return report(nullptr, check_package(found.manifest, expected, dep.git));
    dep.name = found.manifest.name;
    if (dep.name == project_.name)
      return report(nullptr, "a package can't depend on itself");
    return true;
  }

  // Of a dependency at its place in a file, or without a place. Always false.
  bool report(const Dependency* dep, const std::string& message) {
    if (dep != nullptr) return fail_at(*dep, message);
    fail(message);
    return false;
  }

  bool fail_at(const Dependency& dep, const std::string& message) {
    std::fflush(stdout);
    diags_.error(dep.loc, message);
    return false;
  }

  // The cache for one `install` at a time, without what a stopped one left.
  bool prepare() {
    if (folder_.empty() || !platform::ensure_dir(folder_)) {
      fail("cannot create the folder for packages '" + folder_ +
           "': " + std::strerror(errno));
      return false;
    }
    const std::string file = folder_ + "/.lock";
    lock_ = platform::lock_file(file, false);
    if (lock_ == -1) {
      std::fprintf(stderr, "waiting for another 'cstar install'\n");
      lock_ = platform::lock_file(file, true);
    }
    if (lock_ == -1) {
      fail("cannot lock '" + file + "': " + std::strerror(errno));
      return false;
    }
    platform::remove_tree(temp_);
    if (!platform::ensure_dir(temp_)) {
      fail("cannot create '" + temp_ + "': " + std::strerror(errno));
      return false;
    }
    // git hooks set these; they would lead git to another repository.
    for (const char* name :
         {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_OBJECT_DIRECTORY",
          "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_QUARANTINE_PATH",
          "GIT_COMMON_DIR", "GIT_NAMESPACE", "GIT_SHALLOW_FILE",
          "GIT_GRAFT_FILE", "GIT_PREFIX", "GIT_DEFAULT_HASH"})
      platform::unset_env(name);
    platform::set_env("GIT_ALLOW_PROTOCOL", "file:https:ssh");
    return true;
  }

  // Installs what cstar.lock names, if it suits all that is asked for. False
  // after an error.
  bool follow_lock(std::vector<LockedPackage>& result, bool& suits) {
    suits = false;
    std::deque<std::pair<std::string, Manifest>> open = {{dir_, project_}};
    std::map<std::string, std::string> places;
    if (!project_.name.empty()) places[project_.name] = dir_;
    result.clear();
    while (!open.empty()) {
      const std::string dir = open.front().first;
      const Manifest m = std::move(open.front().second);
      open.pop_front();
      // All of one manifest before anything is downloaded for it.
      for (const Dependency& d : m.dependencies)
        if (!d.git.empty() && find_locked(locked_, d) == nullptr) return true;
      for (const Dependency& d : m.dependencies) {
        const std::string place = d.git.empty() ? local_folder(dir, d) : d.git;
        const auto added = places.emplace(d.name, place);
        if (!added.second) {
          if (same_place(d, added.first->second, place)) continue;
          return true;  // choose() reports it
        }
        Found found;
        if (d.git.empty()) {
          if (!open_local(d, dir, found)) return false;
        } else {
          const LockedPackage& p = *find_locked(locked_, d);
          if (!open_locked(d, p, found)) return false;
          result.push_back(p);
        }
        open.emplace_back(found.dir, std::move(found.manifest));
      }
    }
    suits = true;
    return true;
  }

  bool choose(std::vector<LockedPackage>& result) {
    std::map<std::string, Choice> chosen;
    std::string error;
    const bool ok = choose_packages(
        project_, dir_,
        [this](const Dependency& d, const std::string& from, Found& out) {
          return d.git.empty() ? open_local(d, from, out) : open_git(d, out);
        },
        diags_, chosen, error);
    if (!ok) {
      if (!error.empty()) fail(error);
      return false;
    }
    result.clear();
    for (const auto& entry : chosen) {
      const Found& f = entry.second.found;
      LockedPackage p;
      p.name = entry.first;
      p.version = f.manifest.version;
      p.git = entry.second.git;
      p.commit = f.commit;
      // Files of a commit that cstar.lock lists have to be the ones it lists.
      for (const LockedPackage& old : locked_)
        if (old.name == p.name && old.commit == p.commit &&
            same_repository(old.git, p.git))
          p.sha256 = old.sha256;
      if (!install(p)) return false;
      result.push_back(std::move(p));
    }
    return true;
  }

  bool open_local(const Dependency& dep, const std::string& from, Found& out) {
    out.dir = local_folder(from, dep);
    return read_package(out.dir, dep, cstar_version_, out.manifest, diags_) &&
           is_package(&dep, out.manifest, dep.name, out.dir);
  }

  bool is_package(const Dependency* at, const Manifest& m,
                  const std::string& name, const std::string& place) {
    const std::string wrong = check_package(m, name, place);
    return wrong.empty() || report(at, wrong);
  }

  // A package from git that `dep` asks for: its commit and manifest.
  bool open_git(const Dependency& dep, Found& out) {
    for (const LockedPackage& p : locked_)
      if (p.name == dep.name && same_repository(p.git, dep.git) &&
          (dep.rev.empty() ? p.version == dep.version : p.commit == dep.rev))
        return open_locked(dep, p, out);
    out.commit = dep.rev;
    if (!download(dep.name, dep.git, dep.version, out.commit, &dep)) return false;
    return read_manifest(dep, out, &dep) &&
           is_package(&dep, out.manifest, dep.name, dep.git);
  }

  // A package of cstar.lock, installed.
  bool open_locked(const Dependency& dep, const LockedPackage& p, Found& out) {
    if (!install(p, &dep)) return false;
    const std::string folder = installed_folder(p.name, p.commit);
    std::string text;
    if (!platform::read_file(folder + "/cstar.toml", text))
      return fail_at(dep, "no package '" + dep.name + "' in '" + dep.git +
                              "': there is no cstar.toml");
    out.commit = p.commit;
    if (!check_manifest(dep, text, out) ||
        !is_package(&dep, out.manifest, dep.name, dep.git))
      return false;
    return out.manifest.version == p.version || fail_at(dep, kLockDamaged);
  }

  // Fetches the version, or `commit` when it is not empty.
  bool download(const std::string& name, const std::string& url,
                const std::string& version, std::string& commit,
                const Dependency* dep) {
    const bool by_id = !commit.empty();
    const Git::Result r = by_id ? git_.fetch_commit(url, commit)
                                : git_.fetch_version(url, version, commit);
    std::string message;
    switch (r) {
      case Git::Result::Ok:
        return true;
      case Git::Result::NoGit:
        message = kNoGit;
        break;
      case Git::Result::Missing:
        message = by_id ? "package '" + name + "' has no commit '" + commit +
                              "' in '" + url + "'"
                        : "package '" + name + "' has no version " + version +
                              ": there is no tag 'v" + version + "' in '" + url +
                              "'";
        break;
      case Git::Result::Failed:
        message = "cannot download package '" + name + "' from '" + url + "'";
        break;
    }
    return report(dep, message);
  }

  // Of the fetched commit. Errors are reported at `at`, which can be nullptr.
  bool read_manifest(const Dependency& dep, Found& out, const Dependency* at) {
    std::string text;
    const Git::Result r =
        git_.read_file(out.commit, "cstar.toml", 1024 * 1024, text);
    if (r == Git::Result::Missing)
      return report(at, "no package '" + dep.name + "' in '" + dep.git +
                            "': there is no cstar.toml");
    if (r != Git::Result::Ok)
      return report(at, "cannot download package '" + dep.name + "' from '" +
                            dep.git + "'");
    if (!check_manifest(dep, text, out)) return false;
    if (out.manifest.name.empty() || out.manifest.version.empty())
      return is_package(at, out.manifest, dep.name, dep.git);
    if (dep.rev.empty() && out.manifest.version != dep.version)
      return report(at, "the tag 'v" + dep.version + "' of package '" +
                            dep.name + "' has version '" +
                            out.manifest.version + "' in its cstar.toml");
    return true;
  }

  bool check_manifest(const Dependency& dep, const std::string& text,
                      Found& out) {
    const std::string file =
        dep.name + "@" + (dep.rev.empty() ? dep.version : dep.rev) +
        "/cstar.toml";
    return parse_manifest(file, text, cstar_version_, out.manifest, diags_) &&
           check_no_paths(out.manifest, diags_);
  }

  // Puts the package into the cache unless it is there unchanged. An empty
  // sha256 is filled in; another one has to be right.
  bool install(LockedPackage& p, const Dependency* dep = nullptr) {
    const std::string folder = installed_folder(p.name, p.commit);
    if (!p.sha256.empty() && package_checksum(folder) == p.sha256) return true;
    std::string commit = p.commit;
    if (!download(p.name, p.git, p.version, commit, dep)) return false;

    std::vector<GitFile> files;
    bool too_many = false;
    if (git_.list_files(p.commit, files, too_many) != Git::Result::Ok) {
      fail("cannot download package '" + p.name + "' from '" + p.git + "'");
      return false;
    }
    const std::string message =
        too_many ? "package '" + p.name + "' is too large"
                 : check_files(p.name, files);
    if (!message.empty()) {
      fail(message);
      return false;
    }
    std::sort(files.begin(), files.end(), [](const GitFile& a, const GitFile& b) {
      return a.path < b.path;
    });
    const std::string fresh = temp_ + "/package";
    platform::remove_tree(fresh);
    std::string sha256;
    if (!write_files(p, files, fresh, sha256)) return false;
    if (p.sha256.empty()) {
      p.sha256 = sha256;
      if (package_checksum(folder) == sha256) return true;
    } else if (p.sha256 != sha256) {
      fail("package '" + p.name +
           "' does not have the files that cstar.lock names; if you trust it, "
           "delete cstar.lock and run 'cstar install' again");
      return false;
    }
    // As read back: two names that this system takes for one are noticed here.
    if (package_checksum(fresh) != sha256)
      return cannot_write(p, "the files read back are different");
    if (!platform::ensure_dir(folder_ + "/" + p.name))
      return cannot_write(p, std::strerror(errno));
    if (platform::file_kind(folder, nullptr) != platform::FileKind::None) {
      const std::string old = temp_ + "/old";
      platform::remove_tree(old);
      if (!platform::rename_replace(folder, old))
        return cannot_write(p, std::strerror(errno));
    }
    if (!platform::rename_replace(fresh, folder))
      return cannot_write(p, std::strerror(errno));
    installed_any_ = true;
    std::printf("installed %s %s\n", p.name.c_str(), p.version.c_str());
    std::fflush(stdout);
    return true;
  }

  // An entry of cstar.lock: nothing in it changes.
  bool install(const LockedPackage& p, const Dependency* dep) {
    LockedPackage copy = p;
    return install(copy, dep);
  }

  static bool cannot_write(const LockedPackage& p, const std::string& why) {
    fail("cannot write package '" + p.name + "': " + why);
    return false;
  }

  // Writes the files into the new folder `to`; their checksum in `sha256`.
  bool write_files(const LockedPackage& p, const std::vector<GitFile>& files,
                   const std::string& to, std::string& sha256) {
    if (!platform::ensure_dir(to)) return cannot_write(p, std::strerror(errno));
    Sha256 sha;
    std::string why;
    std::string last_dir;
    const Git::Result r = git_.read_files(
        p.commit, files, [&](const GitFile& f, const char* data) {
          const std::size_t size = static_cast<std::size_t>(f.size);
          const std::string length = std::to_string(size);
          sha.update(f.path.c_str(), f.path.size() + 1);
          sha.update(length.c_str(), length.size() + 1);
          sha.update(data, size);
          const std::string path = to + "/" + f.path;
          const std::string dir = path_dirname(path);
          if ((dir != last_dir && !platform::ensure_dir(dir)) ||
              !platform::write_file(path, data, size)) {
            why = std::strerror(errno);
            return false;
          }
          last_dir = dir;
          return true;
        });
    if (!why.empty()) return cannot_write(p, why);
    if (r != Git::Result::Ok) {
      fail("cannot download package '" + p.name + "' from '" + p.git + "'");
      return false;
    }
    sha256 = sha.hex_digest();
    return true;
  }
};

}  // namespace

int install_main(const std::string& cstar_version) {
  return Installer(cstar_version).install();
}

std::string parse_add(const std::vector<std::string>& args, AddRequest& out) {
  if (args.empty() || args.size() > 2)
    return "'add' needs a git URL or the name of a package in cstar.toml";
  if (args[0].find(':') != std::string::npos) {
    const std::string wrong = check_git_url(args[0]);
    if (!wrong.empty() || !is_valid_utf8(args[0]))
      return wrong.empty() ? "invalid git URL '" + shown(args[0]) + "'" : wrong;
    out.git = args[0];
  } else if (is_package_name(args[0])) {
    out.name = args[0];
  } else {
    return "'" + shown(args[0]) +
           "' is neither a git URL nor the name of a package";
  }
  if (args.size() == 1) return std::string();
  if (version_numbers(args[1], 3).size() == 3) {
    out.version = args[1];
  } else if (is_commit(args[1])) {
    out.rev = args[1];
  } else {
    return "'" + shown(args[1]) +
           "' is neither a version such as 1.2.0 nor the full id of a commit";
  }
  return std::string();
}

int add_main(const std::string& cstar_version, const AddRequest& request) {
  return Installer(cstar_version).add(request);
}

}  // namespace cstar
