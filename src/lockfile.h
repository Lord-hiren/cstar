// lockfile.h — `cstar.lock` and the checksum of a package (SPEC §16.6).
//
// The file lists the packages from git that a project uses, each with its
// commit and the checksum of its files. Only what write_lock would write is
// accepted, so a hand edit or a merge conflict is never half understood.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cstar {

// The limits of §16.7 for one package.
constexpr std::size_t kMaxPackageFiles = 10000;
constexpr long long kMaxPackageBytes = 64LL * 1024 * 1024;

constexpr const char* kLockDamaged =
    "cstar.lock is damaged; restore it, or delete it and run 'cstar install'";

struct LockedPackage {
  std::string name;
  std::string version;
  std::string git;
  std::string commit;
  std::string sha256;
};

// The text of `cstar.lock` for `packages`, sorted by name here.
std::string write_lock(std::vector<LockedPackage> packages);

// Reads the contents of a `cstar.lock`. Returns "" or the message of §16.6.
std::string read_lock(const std::string& text, std::vector<LockedPackage>& out);

// Whether two git URLs name the same repository: `/` and `.git` at the end make
// no difference (§16.5).
bool same_repository(const std::string& a, const std::string& b);

// Whether version `have` suits someone who asks for `want`: the same or a later
// one, and compatible (§16.5). Both are valid versions.
bool version_suits(const std::string& have, const std::string& want);

// The checksum of all files below `folder`. "" when that is no installed
// package: a link or another special file, something unreadable, or more than
// §16.7 allows.
std::string package_checksum(const std::string& folder);

}  // namespace cstar
