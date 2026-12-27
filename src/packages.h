// packages.h — what the import linker (modules.cpp) and `cstar install`
// (installer.cpp) both know about projects and packages (SPEC §16.2 to §16.7).
#pragma once

#include <string>
#include <vector>

#include "ast.h"
#include "diagnostics.h"
#include "lockfile.h"
#include "manifest.h"

namespace cstar {

// `a` + '/' + `b`.
std::string path_join(const std::string& a, const std::string& b);

// The folder part of a path; "." without one.
std::string path_dirname(const std::string& path);

// The folder of the nearest cstar.toml in `start` (canonical) or above it, ""
// when there is none.
std::string find_project(const std::string& start);

// Where the search starts: $CSTAR_PROJECT, else `fallback`; canonical.
std::string project_start(const std::string& fallback);

// The text of a cstar.toml or cstar.lock of the project. `source` is what the
// user works on: a file that belongs to neither its owner, the current user nor
// root is refused. "" or the message.
std::string read_project_file(const std::string& file, const std::string& source,
                              std::string& text);

// The canonical folder of a `path` dependency named in `from_dir`; "" when it
// is no `path` dependency or there is no such folder.
std::string local_folder(const std::string& from_dir, const Dependency& dep);

// Reads the cstar.toml in `dir`, the folder of a package that `dep` names. False
// after reporting an error.
bool read_package(const std::string& dir, const Dependency& dep,
                  const std::string& cstar_version, Manifest& out,
                  Diagnostics& diags);

// Whether the package found in `place` (a folder or a URL) is one that `dep` can
// name. False after reporting an error.
bool check_package(const Manifest& m, const Dependency& dep,
                   const std::string& place, Diagnostics& diags);

// Reports the first `path` dependency of a package from git; true if none.
bool check_no_paths(const Manifest& m, Diagnostics& diags);

// Whether `a` and `b`, a folder or a URL each, are the same place for `dep`.
bool same_place(const Dependency& dep, const std::string& a,
                const std::string& b);
bool report_two_places(const Dependency& dep, const std::string& first,
                       const std::string& second, Diagnostics& diags);  // false

// The entry that suits `dep` (SPEC §16.6), or nullptr.
const LockedPackage* find_locked(const std::vector<LockedPackage>& lock,
                                 const Dependency& dep);

// The folder of installed packages in the cache; "" without a cache directory.
std::string packages_folder();
std::string installed_folder(const std::string& name, const std::string& commit);

}  // namespace cstar
