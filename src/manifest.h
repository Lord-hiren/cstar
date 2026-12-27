// manifest.h — reads and checks `cstar.toml` (SPEC §16.2, §16.3).
//
// The file is a strict subset of TOML. Reading has two steps: the syntax of
// the whole file, then the meaning of its sections and keys. Between them the
// key `cstar` is checked, so an old cstar reports its age and not a key that
// it does not know. Which `cstar.toml` is used, and where packages are found,
// is decided by the import linker (modules.cpp).
#pragma once

#include <string>
#include <vector>

#include "ast.h"
#include "diagnostics.h"

namespace cstar {

// One entry of [dependencies]: `path`, or `git` with `version` or `rev`.
struct Dependency {
  std::string name;
  SourceLoc loc;
  std::string path;
  std::string git;
  std::string version;
  std::string rev;
};

struct Manifest {
  std::string file;  // as given to parse_manifest
  std::string name;  // "" when the file has none
  std::string version;
  std::string description;
  std::string license;
  std::vector<Dependency> dependencies;
};

// Checks `source`, the contents of `file`, and fills `out`. `cstar_version` is
// the version of this cstar. False after reporting the first error.
bool parse_manifest(const std::string& file, const std::string& source,
                    const std::string& cstar_version, Manifest& out,
                    Diagnostics& diags);

}  // namespace cstar
