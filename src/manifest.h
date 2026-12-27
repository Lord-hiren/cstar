// manifest.h — reads and checks `cstar.toml` (SPEC §16.2, §16.3).
//
// The file is a strict subset of TOML. Reading has two steps: the syntax of
// the whole file, then the meaning of its sections and keys. Between them the
// key `cstar` is checked, so an old cstar reports its age and not a key that
// it does not know. Which `cstar.toml` is used, and where packages are found,
// is decided by the import linker (modules.cpp).
#pragma once

#include <cstddef>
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

// `source`, a valid cstar.toml, with `dep`, a package from git, as its entry: the
// value of an existing one is replaced, or a line is added. All other bytes stay.
// False when that is not possible.
bool edit_manifest(const std::string& source, const std::string& cstar_version,
                   const Dependency& dep, std::string& out);

// `s` in double quotes, as cstar.toml and cstar.lock write it.
std::string quoted_text(const std::string& s);

// ---- shared with cstar.lock (lockfile.cpp) ----------------------------------

// Text from a file inside a message: control characters, which must not reach a
// terminal, become '?'.
std::string shown(const std::string& s);

bool is_valid_utf8(const std::string& s);

// The numbers of `s`, separated by dots; empty when it is not `min` to 3
// numbers up to 999999999 without leading zeros.
std::vector<long> version_numbers(const std::string& s, std::size_t min);

// Whether Windows takes a file or folder with this name (in small letters) for a
// device. "con.txt" and "con .txt" are the console, just like "con".
bool is_device_name(const std::string& name);

bool is_package_name(const std::string& s);

// A full commit id: 40 or 64 lower-case hexadecimal digits.
bool is_commit(const std::string& s);

// "" when `url` is an allowed git URL, else the message.
std::string check_git_url(const std::string& url);

}  // namespace cstar
