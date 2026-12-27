// installer.h — `cstar install` (SPEC §16.9) and the choice of versions (§16.5).
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "diagnostics.h"
#include "git.h"
#include "manifest.h"

namespace cstar {

// A package that a dependency led to.
struct Found {
  Manifest manifest;
  std::string dir;     // of a package in a local folder
  std::string commit;  // of a package from git
};

// Finds what `dep`, named in the folder `from_dir`, asks for: exactly its
// version, commit or folder. False after reporting an error.
using OpenPackage = std::function<bool(const Dependency& dep,
                                       const std::string& from_dir, Found& out)>;

struct Choice {
  std::string git;  // as written by the one who asked for it
  Found found;
};

// SPEC §16.5: the packages from git that the project needs, by name. False with
// `error`, or with an empty `error` when it has been reported.
bool choose_packages(const Manifest& project, const std::string& dir,
                     const OpenPackage& open, Diagnostics& diags,
                     std::map<std::string, Choice>& out, std::string& error);

// "" when the files of a commit can be installed as package `name` (§16.7),
// else the message.
std::string check_files(const std::string& name,
                        const std::vector<GitFile>& files);

// The command; the exit code.
int install_main(const std::string& cstar_version);

}  // namespace cstar
