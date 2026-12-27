// lockfile.cpp — see lockfile.h; the rules and messages are SPEC §16.5 to §16.7.
#include "lockfile.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "manifest.h"
#include "platform.h"
#include "sha256.h"

namespace cstar {
namespace {

constexpr const char* kHeader =
    "# Written by cstar. Commit this file; do not edit it.\n";
constexpr const char* kFormat = "version = 1\n";
constexpr const char* kDamaged = "cstar.lock is damaged; run 'cstar install'";
constexpr std::size_t kMaxFiles = 10000;
constexpr long long kMaxBytes = 64LL * 1024 * 1024;

std::string quoted(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out.push_back('\\');
    out.push_back(c);
  }
  return out + "\"";
}

// The next line of `text` without its end; false at the end of the text.
bool next_line(const std::string& text, std::size_t& pos, std::string& line) {
  if (pos >= text.size()) return false;
  std::size_t end = text.find('\n', pos);
  if (end == std::string::npos) end = text.size();
  line = text.substr(pos, end - pos);
  pos = end + 1;
  return true;
}

// `key = "value"`. What is not exactly that is found when the text is compared
// with what write_lock makes of the value.
bool read_value(const std::string& text, std::size_t& pos, const char* key,
                std::string& value) {
  std::string line;
  const std::string start = std::string(key) + " = \"";
  if (!next_line(text, pos, line) || line.compare(0, start.size(), start) != 0 ||
      line.size() <= start.size())
    return false;
  value.clear();
  for (std::size_t i = start.size(); i + 1 < line.size(); ++i) {
    if (line[i] == '\\' && i + 2 < line.size()) ++i;
    value.push_back(line[i]);
  }
  return true;
}

bool is_valid(const LockedPackage& p) {
  return is_package_name(p.name) && version_numbers(p.version, 3).size() == 3 &&
         check_git_url(p.git).empty() && is_commit(p.commit) &&
         p.sha256.size() == 64 && is_commit(p.sha256);
}

// The number of another format, as in `version = 2`.
bool is_newer_format(const std::string& text) {
  std::size_t pos = 0;
  std::string line;
  while (next_line(text, pos, line)) {
    if (line.empty() || line[0] == '#') continue;
    const std::string start = "version = ";
    if (line.compare(0, start.size(), start) != 0) return false;
    const std::string number = line.substr(start.size());
    return !number.empty() && number != "1" && number[0] != '0' &&
           number.find_first_not_of("0123456789") == std::string::npos;
  }
  return false;
}

struct File {
  std::string path;  // below the package's folder, with '/'
  long long size = 0;
};

// Adds the files below `folder`/`rel`; false when it is no installed package.
bool collect(const std::string& folder, const std::string& rel,
             std::vector<File>& files, long long& bytes) {
  const std::string dir = rel.empty() ? folder : folder + "/" + rel;
  for (const std::string& name : platform::list_dir(dir)) {
    File f;
    f.path = rel.empty() ? name : rel + "/" + name;
    switch (platform::file_kind(folder + "/" + f.path, &f.size)) {
      case platform::FileKind::Directory:
        if (!collect(folder, f.path, files, bytes)) return false;
        break;
      case platform::FileKind::File:
        bytes += f.size;
        if (bytes > kMaxBytes || files.size() == kMaxFiles) return false;
        files.push_back(std::move(f));
        break;
      default:
        return false;
    }
  }
  return true;
}

}  // namespace

std::string write_lock(std::vector<LockedPackage> packages) {
  std::sort(packages.begin(), packages.end(),
            [](const LockedPackage& a, const LockedPackage& b) {
              return a.name < b.name;
            });
  std::string out = std::string(kHeader) + kFormat;
  for (const LockedPackage& p : packages) {
    out += "\n[[package]]\nname = " + quoted(p.name) +
           "\nversion = " + quoted(p.version) + "\ngit = " + quoted(p.git) +
           "\ncommit = " + quoted(p.commit) + "\nsha256 = " + quoted(p.sha256) +
           "\n";
  }
  return out;
}

std::string read_lock(const std::string& source,
                      std::vector<LockedPackage>& out) {
  out.clear();
  // git on Windows can check a file out with "\r\n".
  std::string text;
  text.reserve(source.size());
  for (std::size_t i = 0; i < source.size(); ++i) {
    if (source[i] == '\r' && i + 1 < source.size() && source[i + 1] == '\n')
      continue;
    text.push_back(source[i]);
  }
  if (is_newer_format(text)) return "cstar.lock was written by a newer cstar";

  const std::string top = std::string(kHeader) + kFormat;
  if (text.compare(0, top.size(), top) != 0 || !is_valid_utf8(text))
    return kDamaged;
  std::size_t pos = top.size();
  std::vector<LockedPackage> packages;
  std::string line;
  while (next_line(text, pos, line)) {  // the empty line before an entry
    LockedPackage p;
    if (!next_line(text, pos, line) || !read_value(text, pos, "name", p.name) ||
        !read_value(text, pos, "version", p.version) ||
        !read_value(text, pos, "git", p.git) ||
        !read_value(text, pos, "commit", p.commit) ||
        !read_value(text, pos, "sha256", p.sha256) || !is_valid(p) ||
        (!packages.empty() && p.name == packages.back().name))
      return kDamaged;
    packages.push_back(std::move(p));
  }
  if (write_lock(packages) != text) return kDamaged;
  out = std::move(packages);
  return std::string();
}

bool same_repository(const std::string& a, const std::string& b) {
  auto plain = [](std::string s) {
    while (!s.empty() && s.back() == '/') s.pop_back();
    if (s.size() > 4 && s.compare(s.size() - 4, 4, ".git") == 0)
      s.resize(s.size() - 4);
    return s;
  };
  return plain(a) == plain(b);
}

bool version_suits(const std::string& have, const std::string& want) {
  const std::vector<long> h = version_numbers(have, 3);
  const std::vector<long> w = version_numbers(want, 3);
  return h.size() == 3 && w.size() == 3 && h[0] == w[0] &&
         (h[0] != 0 || h[1] == w[1]) && h >= w;
}

std::string package_checksum(const std::string& folder) {
  std::vector<File> files;
  long long bytes = 0;
  if (platform::file_kind(folder, nullptr) != platform::FileKind::Directory ||
      !collect(folder, std::string(), files, bytes))
    return std::string();
  // std::string compares bytes as unsigned, as §16.6 wants.
  std::sort(files.begin(), files.end(),
            [](const File& a, const File& b) { return a.path < b.path; });
  Sha256 sha;
  std::string contents;
  for (const File& f : files) {
    contents.clear();
    if (!platform::read_file(folder + "/" + f.path, contents))
      return std::string();
    const std::string size = std::to_string(contents.size());
    sha.update(f.path.c_str(), f.path.size() + 1);  // with the NUL byte
    sha.update(size.c_str(), size.size() + 1);
    sha.update(contents.data(), contents.size());
  }
  return sha.hex_digest();
}

}  // namespace cstar
