// packages.cpp — see packages.h.
#include "packages.h"

#include <cerrno>
#include <cstring>
#include <string>
#include <vector>

#include "platform.h"

namespace cstar {

std::string path_dirname(const std::string& path) {
  std::size_t slash = std::string::npos;
  for (std::size_t i = path.size(); i > 0; --i) {
    if (platform::is_path_separator(path[i - 1])) {
      slash = i - 1;
      break;
    }
  }
  if (slash == std::string::npos) return ".";
  if (slash == 0) return path.substr(0, 1);  // "/" (or "\" on Windows)
  // A drive root keeps its separator: "C:\x.cst" -> "C:\".
  if (slash == 2 && path[1] == ':' &&
      platform::is_absolute_path(path.substr(0, 3))) {
    return path.substr(0, 3);
  }
  return path.substr(0, slash);
}

std::string path_join(const std::string& a, const std::string& b) {
  if (a.empty()) return b;
  if (platform::is_path_separator(a.back())) return a + b;
  return a + "/" + b;
}

std::string find_project(const std::string& start) {
  std::string dir = start;
  while (!dir.empty()) {
    if (platform::is_regular_file(path_join(dir, "cstar.toml"))) return dir;
    const std::string parent = path_dirname(dir);
    if (parent == dir) break;
    dir = parent;
  }
  return std::string();
}

std::string project_start(const std::string& fallback) {
  std::string dir;
  if (!platform::get_env("CSTAR_PROJECT", dir) || dir.empty()) dir = fallback;
  return platform::canonical_path(dir);
}

std::string read_project_file(const std::string& file, const std::string& source,
                              std::string& text) {
  text.clear();
  if (!platform::has_trusted_owner(file, source))
    return "cannot use '" + file + "': it belongs to another user";
  if (!platform::read_file(file, text))
    return "cannot read '" + file + "': " + std::strerror(errno);
  return std::string();
}

std::string local_folder(const std::string& from_dir, const Dependency& dep) {
  if (dep.path.empty()) return std::string();
  return platform::canonical_path(platform::is_absolute_path(dep.path)
                                      ? dep.path
                                      : path_join(from_dir, dep.path));
}

bool read_package(const std::string& dir, const Dependency& dep,
                  const std::string& cstar_version, Manifest& out,
                  Diagnostics& diags) {
  const std::string file = path_join(dir, "cstar.toml");
  if (dir.empty() || !platform::is_regular_file(file)) {
    diags.error(dep.loc, "no package '" + dep.name + "' in '" +
                             (dir.empty() ? dep.path : dir) +
                             "': there is no cstar.toml");
    return false;
  }
  std::string text;
  if (!platform::read_file(file, text)) {
    diags.error(dep.loc,
                "cannot read '" + file + "': " + std::strerror(errno));
    return false;
  }
  return parse_manifest(file, text, cstar_version, out, diags);
}

bool check_package(const Manifest& m, const Dependency& dep,
                   const std::string& place, Diagnostics& diags) {
  if (m.name.empty() || m.version.empty()) {
    diags.error(dep.loc, "the package in '" + place + "' has no '" +
                             (m.name.empty() ? "name" : "version") +
                             "' in its cstar.toml");
    return false;
  }
  if (m.name != dep.name) {
    diags.error(dep.loc, "the package in '" + place + "' is named '" + m.name +
                             "', not '" + dep.name + "'");
    return false;
  }
  return true;
}

bool check_no_paths(const Manifest& m, Diagnostics& diags) {
  for (const Dependency& d : m.dependencies) {
    if (d.path.empty()) continue;
    diags.error(d.loc, "a package from git can't have 'path' dependencies");
    return false;
  }
  return true;
}

bool same_place(const Dependency& dep, const std::string& a,
                const std::string& b) {
  return a == b || (!dep.git.empty() && same_repository(a, b));
}

bool report_two_places(const Dependency& dep, const std::string& first,
                       const std::string& second, Diagnostics& diags) {
  diags.error(dep.loc, "package '" + dep.name + "' is used from two places: '" +
                           first + "' and '" + second + "'");
  return false;
}

const LockedPackage* find_locked(const std::vector<LockedPackage>& lock,
                                 const Dependency& dep) {
  for (const LockedPackage& p : lock) {
    if (p.name != dep.name) continue;
    const bool suits = dep.rev.empty() ? version_suits(p.version, dep.version)
                                       : p.commit == dep.rev;
    return suits && same_repository(p.git, dep.git) ? &p : nullptr;
  }
  return nullptr;
}

std::string packages_folder() {
  const std::string cache = platform::cache_dir();
  return cache.empty() ? cache : cache + "/packages";
}

std::string installed_folder(const std::string& name,
                             const std::string& commit) {
  return packages_folder() + "/" + name + "/" + commit;
}

}  // namespace cstar
