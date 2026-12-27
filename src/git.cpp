// git.cpp — see git.h.
#include "git.h"

#include <cerrno>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

#include "manifest.h"
#include "platform.h"

namespace cstar {
namespace {

constexpr std::size_t kShort = 1 << 20;        // output that is a few lines
constexpr std::size_t kList = 16 << 20;  // the list of a commit: 1600 bytes a file

bool is_sha256(const std::string& id) { return id.size() == 64; }

}  // namespace

std::string Git::repository(bool sha256) const {
  return dir_ + (sha256 ? "/git256" : "/git");
}

Git::Result Git::git(bool sha256, const std::vector<std::string>& args,
                     bool quiet, std::size_t limit, std::string& out,
                     const std::string& input) {
  std::vector<std::string> argv = {"git", "--git-dir=" + repository(sha256)};
  argv.insert(argv.end(), args.begin(), args.end());
  const platform::CommandResult r =
      platform::capture_command(argv, input, quiet, limit, out);
  if (!r.started) return r.err == ENOENT ? Result::NoGit : Result::Failed;
  return r.exited && r.code == 0 ? Result::Ok : Result::Failed;
}

Git::Result Git::open(bool sha256) {
  if (ready_[sha256]) return Result::Ok;
  std::vector<std::string> args = {"init", "-q", "--bare", "--template="};
  // Not named for SHA-1: an old git does not know the option.
  if (sha256) args.push_back("--object-format=sha256");
  std::string out;
  const Result r = git(sha256, args, false, kShort, out);
  ready_[sha256] = r == Result::Ok;
  return r;
}

Git::Result Git::fetch_version(const std::string& url,
                               const std::string& version,
                               std::string& commit) {
  std::string& known = versions_[version + " " + url];
  if (!known.empty()) {
    commit = known;
    return Result::Ok;
  }
  Result r = open(false);
  if (r != Result::Ok) return r;
  const std::string tag = "refs/tags/v" + version;
  std::string out;
  r = git(false, {"ls-remote", "--", url, tag}, false, kShort, out);
  if (r != Result::Ok) return r;
  // Lines of "<id>\t<name>"; the pattern also matches the end of longer names.
  std::string id;
  for (std::size_t at = 0; at < out.size();) {
    std::size_t end = out.find('\n', at);
    if (end == std::string::npos) end = out.size();
    const std::string line = out.substr(at, end - at);
    const std::size_t tab = line.find('\t');
    if (tab != std::string::npos && line.substr(tab + 1) == tag)
      id = line.substr(0, tab);
    at = end + 1;
  }
  if (id.empty()) return Result::Missing;

  const bool sha256 = is_sha256(id);
  r = open(sha256);
  if (r != Result::Ok) return r;
  // Only this commit; without --depth for servers that can't do that.
  const std::vector<std::string> fetch = {"fetch", "-q", "--no-tags",
                                          "--no-auto-gc",
                                          "--no-recurse-submodules"};
  std::vector<std::string> args = fetch;
  args.insert(args.end(), {"--depth=1", "--", url, tag});
  if (git(sha256, args, true, kShort, out) != Result::Ok) {
    args = fetch;
    args.insert(args.end(), {"--", url, tag});
    r = git(sha256, args, false, kShort, out);
    if (r != Result::Ok) return r;
  }
  r = git(sha256, {"rev-parse", "--verify", "FETCH_HEAD^{commit}"}, false,
          kShort, commit);
  while (!commit.empty() && (commit.back() == '\n' || commit.back() == '\r'))
    commit.pop_back();
  if (r == Result::Ok) known = commit;
  return r;
}

Git::Result Git::highest_version(const std::string& url, std::string& version) {
  version.clear();
  Result r = open(false);
  if (r != Result::Ok) return r;
  std::string out;
  r = git(false, {"ls-remote", "--", url, "refs/tags/v*"}, false, kList, out);
  if (r != Result::Ok) return r;
  const std::string start = "refs/tags/v";
  std::vector<long> highest;
  for (std::size_t at = 0; at < out.size();) {
    std::size_t end = out.find('\n', at);
    if (end == std::string::npos) end = out.size();
    // "<id>\t<name>"; the pattern also matches the end of longer names.
    const std::string line = out.substr(at, end - at);
    const std::size_t name = line.find('\t') + 1;
    if (line.compare(name, start.size(), start) == 0) {
      const std::string text = line.substr(name + start.size());
      const std::vector<long> numbers = version_numbers(text, 3);
      if (!numbers.empty() && numbers > highest) {
        highest = numbers;
        version = text;
      }
    }
    at = end + 1;
  }
  return version.empty() ? Result::Missing : Result::Ok;
}

Git::Result Git::fetch_commit(const std::string& url,
                              const std::string& commit) {
  const bool sha256 = is_sha256(commit);
  Result r = open(sha256);
  if (r != Result::Ok) return r;
  std::string out;
  const std::vector<std::string> exists = {"cat-file", "-e",
                                           commit + "^{commit}"};
  if (git(sha256, exists, true, kShort, out) == Result::Ok) return Result::Ok;
  const std::vector<std::string> fetch = {"fetch", "-q", "--no-tags",
                                          "--no-auto-gc",
                                          "--no-recurse-submodules"};
  std::vector<std::string> args = fetch;
  args.insert(args.end(), {"--depth=1", "--", url, commit});
  if (git(sha256, args, true, kShort, out) != Result::Ok) {
    // A server may refuse ids: fetch all that has a name.
    args = fetch;
    // Each time to names of its own: "a" and "a/b" can't both be there.
    const std::string to = ":refs/cstar/" + std::to_string(++fetches_);
    args.insert(args.end(), {"--", url, "refs/heads/*" + to + "/heads/*",
                             "refs/tags/*" + to + "/tags/*"});
    r = git(sha256, args, false, kShort, out);
    if (r != Result::Ok) return r;
  }
  return git(sha256, exists, true, kShort, out) == Result::Ok ? Result::Ok
                                                              : Result::Missing;
}

namespace {

// Entries of `ls-tree -l -z`: "<mode> <type> <id> <size>\t<path>\0".
bool parse_entries(const std::string& out, std::vector<GitFile>& files) {
  for (std::size_t at = 0; at < out.size();) {
    const std::size_t end = out.find('\0', at);
    const std::size_t tab = out.find('\t', at);
    if (end == std::string::npos || tab == std::string::npos || tab > end)
      return false;
    std::vector<std::string> words(1);
    for (std::size_t i = at; i < tab; ++i) {
      if (out[i] != ' ') words.back().push_back(out[i]);
      else if (!words.back().empty()) words.emplace_back();
    }
    if (words.size() != 4) return false;
    GitFile f;
    f.path = out.substr(tab + 1, end - tab - 1);
    f.id = words[2];
    if (words[1] == "commit") f.kind = GitFile::Kind::Submodule;
    else if (words[1] != "blob") return false;
    else if (words[0] == "120000") f.kind = GitFile::Kind::Link;
    f.size = std::atoll(words[3].c_str());
    files.push_back(std::move(f));
    at = end + 1;
  }
  return true;
}

}  // namespace

Git::Result Git::read_file(const std::string& commit, const std::string& path,
                           std::size_t limit, std::string& out) {
  std::string list;
  Result r = git(is_sha256(commit), {"ls-tree", "-l", "-z", commit, "--", path},
                 false, kShort, list);
  if (r != Result::Ok) return r;
  std::vector<GitFile> files;
  // A folder of that name is no blob, so it can't be parsed.
  if (!parse_entries(list, files) || files.size() != 1 ||
      files[0].path != path || files[0].kind != GitFile::Kind::File)
    return Result::Missing;
  // One byte more than allowed, so that the reader sees that it is too large.
  r = git(is_sha256(commit), {"cat-file", "blob", files[0].id}, false, limit,
          out);
  return out.size() > limit ? Result::Ok : r;
}

Git::Result Git::list_files(const std::string& commit,
                            std::vector<GitFile>& files, bool& too_many) {
  files.clear();
  std::string out;
  const Result r = git(is_sha256(commit), {"ls-tree", "-r", "-l", "-z", commit},
                       false, kList, out);
  too_many = out.size() > kList;
  if (too_many) return Result::Ok;
  if (r != Result::Ok) return r;
  return parse_entries(out, files) ? Result::Ok : Result::Failed;
}

Git::Result Git::read_files(
    const std::string& commit, const std::vector<GitFile>& files,
    const std::function<bool(const GitFile&, const char*)>& take) {
  std::string ids;
  std::size_t limit = kShort;
  for (const GitFile& f : files) {
    ids += f.id + "\n";
    limit += static_cast<std::size_t>(f.size) + 200;
  }
  const std::string input = dir_ + "/ids";
  if (!platform::write_file(input, ids.data(), ids.size()))
    return Result::Failed;
  std::string out;
  const Result r = git(is_sha256(commit), {"cat-file", "--batch"}, false, limit,
                       out, input);
  if (r != Result::Ok) return r;
  // "<id> blob <size>\n<contents>\n" for each.
  std::size_t at = 0;
  for (const GitFile& f : files) {
    const std::string head = f.id + " blob " + std::to_string(f.size) + "\n";
    const std::size_t size = static_cast<std::size_t>(f.size);
    if (out.compare(at, head.size(), head) != 0 ||
        out.size() - at - head.size() < size + 1)
      return Result::Failed;
    at += head.size();
    if (!take(f, out.data() + at)) return Result::Failed;
    at += size + 1;
  }
  return Result::Ok;
}

}  // namespace cstar
