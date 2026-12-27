// git.h — the few things cstar asks `git` for (SPEC §16.9). Every call names a
// temporary bare repository of its own, so nothing here touches the user's.
#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace cstar {

// One entry of a commit. Its path comes from the repository: it can be anything.
struct GitFile {
  enum class Kind { File, Link, Submodule };
  Kind kind = Kind::File;
  std::string path;
  std::string id;
  long long size = 0;
};

class Git {
 public:
  enum class Result {
    Ok,
    Missing,  // the repository answers, but has no such tag, commit or file
    Failed,   // git has said why on stderr
    NoGit,    // there is no git
  };

  // `dir`: an existing folder for the repositories; the caller removes it.
  explicit Git(const std::string& dir) : dir_(dir) {}

  // The commit of tag `v<version>`, fetched.
  Result fetch_version(const std::string& url, const std::string& version,
                       std::string& commit);
  // The highest `X.Y.Z` of the tags `vX.Y.Z`; nothing is fetched.
  Result highest_version(const std::string& url, std::string& version);
  // Fetches `commit`, a full id.
  Result fetch_commit(const std::string& url, const std::string& commit);

  // For a fetched commit: one regular file of up to `limit` bytes; all entries
  // (`too_many` when the list is beyond any allowed package); the contents of
  // `files`, all of Kind::File, one after another. `take` returns false to stop.
  Result read_file(const std::string& commit, const std::string& path,
                   std::size_t limit, std::string& out);
  Result list_files(const std::string& commit, std::vector<GitFile>& files,
                    bool& too_many);
  Result read_files(const std::string& commit, const std::vector<GitFile>& files,
                    const std::function<bool(const GitFile&, const char*)>& take);

 private:
  std::string dir_;
  std::map<std::string, std::string> versions_;  // "<version> <url>" -> commit
  int fetches_ = 0;
  bool ready_[2] = {false, false};  // repositories for SHA-1, SHA-256 ids

  std::string repository(bool sha256) const;
  Result open(bool sha256);
  Result git(bool sha256, const std::vector<std::string>& args, bool quiet,
             std::size_t limit, std::string& out,
             const std::string& input = std::string());
};

}  // namespace cstar
