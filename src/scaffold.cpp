// scaffold.cpp — see scaffold.h; the rules and messages are SPEC §16.11.
#include "scaffold.h"

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "manifest.h"
#include "packages.h"
#include "platform.h"

namespace cstar {

namespace {

// The files as they are written; {} is the name of the package.
constexpr const char kProgramToml[] =
    R"(# Packages that this program uses. Add one with: cstar add <git-url>
[dependencies]
)";
constexpr const char kProgram[] = R"(print("hello, world")
)";
constexpr const char kPackageToml[] = R"([package]
name = "{}"
version = "0.1.0"

# Packages that this package uses. Add one with: cstar add <git-url>
[dependencies]
)";
constexpr const char kPackage[] = R"(// What `import {}` gives you.

hello(name):
    return "hello, " + name
)";
constexpr const char kTest[] = R"(// Run it with: cstar run tests/test_{}.cst
import {}

if {}.hello("world") != "hello, world":
    raise ValueError("{}.hello is wrong")
print("ok")
)";

struct NewFile {
  std::string path;
  std::string text;
};

std::string filled(std::string text, const std::string& name) {
  std::size_t at;
  while ((at = text.find("{}")) != std::string::npos) text.replace(at, 2, name);
  return text;
}

bool fail(const std::string& message) {
  std::fprintf(stderr, "error: %s\n", message.c_str());
  return false;
}

// `path` as one argument of a command that is typed into a shell.
std::string quoted(const std::string& path) {
  for (unsigned char c : path)
    if (c < 0x80 && !std::isalnum(c) && std::strchr("_-./\\:", c) == nullptr)
      return "\"" + path + "\"";
  return path;
}

// Makes all files and the folders for them, or nothing.
class Maker {
 public:
  bool make(const std::vector<NewFile>& files) {
    for (const NewFile& f : files)
      if (platform::file_kind(f.path, nullptr) != platform::FileKind::None)
        return fail("'" + f.path + "' exists already");
    for (const NewFile& f : files) {
      if (make_folder(path_dirname(f.path)) && make_file(f)) continue;
      for (; !made_.empty(); made_.pop_back()) {
        if (made_.back().second)
          platform::remove_dir(made_.back().first);
        else
          platform::remove_file(made_.back().first);
      }
      return false;
    }
    return true;
  }

 private:
  // `folder` and what is missing above it.
  bool make_folder(const std::string& folder) {
    if (platform::is_directory(folder)) return true;
    if (platform::file_kind(folder, nullptr) != platform::FileKind::None)
      return fail("'" + folder + "' is not a folder");
    const std::string above = path_dirname(folder);
    if (above != folder && !make_folder(above)) return false;
    if (platform::is_directory(folder)) return true;  // "a//", once "a" is there
    if (!platform::make_dir(folder))
      return fail("cannot make the folder '" + folder +
                  "': " + std::strerror(errno));
    made_.emplace_back(folder, true);
    return true;
  }

  bool make_file(const NewFile& f) {
    if (!platform::create_file(f.path, f.text.data(), f.text.size()))
      return fail("cannot write '" + f.path + "': " + std::strerror(errno));
    made_.emplace_back(f.path, false);
    return true;
  }

  std::vector<std::pair<std::string, bool>> made_;  // true: a folder
};

}  // namespace

std::string parse_new(const std::vector<std::string>& args, NewRequest& out) {
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a == "--package" && out.package.empty()) {
      if (++i == args.size()) return "'--package' needs the name of the package";
      out.package = args[i];
      if (!is_package_name(out.package))
        return "invalid package name '" + out.package +
               "'; use up to 64 small letters, digits and '_', starting with a "
               "letter, and no reserved word";
    } else if (a[0] == '-' && a != "--package") {
      return "unknown option '" + a + "'";
    } else if (!out.folder.empty() || a == "--package") {
      return "unexpected argument '" + a + "'";
    } else {
      out.folder = a;
    }
  }
  if (out.folder.empty()) out.folder = out.package;
  return out.folder.empty() ? "'new' needs the name of a folder" : "";
}

int new_main(const NewRequest& request) {
  const std::string& name = request.package;
  auto in_folder = [&](const std::string& file) {
    return request.folder == "." ? file : path_join(request.folder, file);
  };
  std::vector<NewFile> files;
  if (name.empty()) {
    files = {{in_folder("cstar.toml"), kProgramToml},
             {in_folder("index.cst"), kProgram}};
  } else {
    const std::string tests = in_folder("tests");
    // A package can't have links (SPEC §16.7).
    if (platform::file_kind(tests, nullptr) == platform::FileKind::Link) {
      fail("'" + tests + "' is not a folder");
      return 1;
    }
    files = {{in_folder("cstar.toml"), filled(kPackageToml, name)},
             {in_folder("__init__.cst"), filled(kPackage, name)},
             {path_join(tests, "test_" + name + ".cst"), filled(kTest, name)}};
  }
  if (!Maker().make(files)) return 1;
  for (const NewFile& f : files) std::printf("made %s\n", f.path.c_str());
  std::printf("%s it with: cstar run %s\n", name.empty() ? "run" : "test",
              quoted(files.back().path).c_str());
  return 0;
}

}  // namespace cstar
