// src/main.cpp — cstar CLI driver: run / build / check
// (the background-program commands are in src/manager.cpp).
//
// Implements the CLI contract in docs/contracts/m1-semantics.md §9 and drives the
// compile pipeline of §10:
//   read source -> parse -> semantic -> generate C -> write embedded runtime
//   sources into a temp dir -> clang -> (cache +) exec.
// The runtime TU is precompiled at `make` time and embedded, so the first
// `run`/`build` on a machine links instead of spending ~6 s in clang.
// Only the C++17 standard library; every operating-system call goes through
// src/platform.h (POSIX implementation in src/platform_posix.cpp).

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "codegen.h"
#include "cpu_fingerprint.h"
#include "diagnostics.h"
#include "frontend.h"
#include "installer.h"
#include "lockfile.h"
#include "manager.h"
#include "modules.h"
#include "platform.h"
#include "scaffold.h"
#include "runtime_embed.h"
#include "sha256.h"

namespace {

namespace platform = cstar::platform;
using platform::cache_dir;
using platform::ensure_dir;
using platform::is_directory;
using platform::is_regular_file;
using platform::make_temp_dir;
using platform::read_file;
using platform::write_file;

// The only copy of the version string: the Makefile reads it from this line to
// name the packages (make dist).
constexpr const char kVersion[] = "0.4.0";

enum class Mode { Run, Build, Check };

void print_usage(std::FILE* out) {
  std::fputs(
      "usage: cstar <file.cst> [args...]\n"
      "       cstar run [<file.cst> [args...]]\n"
      "       cstar build [<file.cst>] [-o out]\n"
      "       cstar check [<file.cst>]\n"
      "       cstar start [--name <name>] [<file.cst> [args...]]\n"
      "       cstar start | stop | restart | delete <name>\n"
      "       cstar enable | disable <name>\n"
      "       cstar list\n"
      "       cstar logs <name> [-n <lines>] [-f]\n"
      "       cstar new <folder>\n"
      "       cstar new --package <name> [<folder>]\n"
      "       cstar add <git-url> | <name> [<version> | <commit>]\n"
      "       cstar install\n"
      "       cstar --help\n"
      "       cstar --version\n"
      "source files use the .cst extension;\n"
      "run, build and check without a file use ./index.cst\n",
      out);
}

int usage_error(const std::string& message) {
  std::fprintf(stderr, "error: %s\n", message.c_str());
  print_usage(stderr);
  return 2;
}

bool ends_with(const std::string& s, const std::string& suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// ---------------------------------------------------------------------------
// Scratch directory and run cache
// ---------------------------------------------------------------------------

// Removes the generated sources from `dir`; callers then remove the
// directory. For a cache-less `run` the executable still lives inside `dir`
// at that point, so the removal fails until platform::run_program deletes
// both just before the program starts.
void remove_sources(const std::string& dir) {
  platform::remove_file(dir + "/gen.c");
  for (unsigned int i = 0; i < pen_embedded_files_count; ++i) {
    platform::remove_file(dir + "/" + pen_embedded_files[i].name);
  }
}

// sha256(material + version string + toolchain identity) as 64 hex digits,
// computed with the built-in SHA-256 (src/sha256.cpp; SPEC §10). The
// toolchain identity (platform::self_identity) re-keys every entry after a
// rebuild, so a stale executable can never be served.
std::string compute_cache_key(const std::string& material) {
  return cstar::sha256_hex(material + kVersion + platform::self_identity());
}

// ---------------------------------------------------------------------------
// Embedded prebuilt runtime object (cold-start fast path)
// ---------------------------------------------------------------------------

// Embedded registry lookup by file name; nullptr when absent (len = 0).
const unsigned char* find_embedded(const char* name, unsigned int& len) {
  for (unsigned int i = 0; i < pen_embedded_files_count; ++i) {
    if (std::strcmp(pen_embedded_files[i].name, name) == 0) {
      len = pen_embedded_files[i].len;
      return pen_embedded_files[i].data;
    }
  }
  len = 0;
  return nullptr;
}

// True when the embedded runtime object was built for this machine's ISA.
// `make` embeds the build host's CPU fingerprint (tools/cpufp, the cpuid
// feature flags) next to the object; a copied binary that meets a different
// CPU must not execute its machine code, so any mismatch disables the fast
// path.
bool embedded_runtime_usable(const unsigned char* sig, unsigned int sig_len) {
  if (sig == nullptr || sig_len == 0) return false;
  std::string want(reinterpret_cast<const char*>(sig), sig_len);
  while (!want.empty() && (want.back() == '\n' || want.back() == '\r')) {
    want.pop_back();  // the embedded file ends with the tool's newline
  }
  if (want.empty()) return false;
  return cstar::cpu_fingerprint() == want;
}

// ---------------------------------------------------------------------------
// Compile pipeline
// ---------------------------------------------------------------------------

// The flags of every clang run (SPEC §10); they also key the cached runtime
// object. The two -Wno- flags keep a warning about the host CPU out of every
// compile: with -march=native, clang 18 warns "invalid feature combination"
// when the CPU reports AVX10 next to AVX-512 (Intel Xeon 6).
// -Wno-unknown-warning-option keeps a clang without that warning group
// (clang 14) quiet about the second flag.
constexpr const char* kClangFlags[] = {"-std=c11", "-O3", "-march=native",
                                       "-Wno-unknown-warning-option",
                                       "-Wno-invalid-feature-combination"};

// The start of both clang commands: the compiler and kClangFlags.
std::vector<std::string> clang_command() {
  std::vector<std::string> cmd = {platform::compiler()};
  for (const char* f : kClangFlags) cmd.push_back(f);
  return cmd;
}

// Generates C for `program`, writes the embedded runtime sources next to it
// in a fresh temp dir, and runs:
//   clang <flags above> -o <out> gen.c cstar_rt.c <link args>
// (<link args> = platform::program_link_args(): -lm -lcurl on Linux)
// (`-march=native` lets the fvec/ivec SIMD kernels below pick the widest
// vector extension the host supports; without it the generated C still
// compiles — the kernels fall back to the baseline width.)
// `in_out_path` must be non-empty for `build`; for `run` it may be empty, in
// which case the executable is placed inside the temp dir and the path is
// returned through it. Returns 0 on success, 1 on failure (message on stderr).
int compile_program(const cstar::Program& program, std::string& in_out_path) {
  std::string dir = make_temp_dir();
  if (dir.empty()) {
    std::fprintf(stderr, "error: cannot create temporary directory: %s\n",
                 std::strerror(errno));
    return 1;
  }
  std::string gen = dir + "/gen.c";
  {
    // Generated in memory, written through the platform layer (UTF-8 paths
    // on Windows); a write failure reads as codegen's own did.
    std::string csrc;
    bool ok = cstar::generate_c_source(program, csrc);
    if (ok && !write_file(gen, csrc.data(), csrc.size())) {
      std::fprintf(stderr, "%s: error: cannot open '%s' for writing\n",
                   program.file_path.empty() ? "<input>"
                                             : program.file_path.c_str(),
                   gen.c_str());
      ok = false;
    }
    if (!ok) {
      std::fprintf(stderr, "error: failed to generate C code for '%s'\n",
                   program.file_path.c_str());
      remove_sources(dir);
      platform::remove_dir(dir);
      return 1;
    }
  }
  for (unsigned int i = 0; i < pen_embedded_files_count; ++i) {
    // Only runtime sources are written out; the registry also carries the
    // prebuilt object and the CPU fingerprint, which are not text files.
    const std::string name = pen_embedded_files[i].name;
    if (!ends_with(name, ".c") && !ends_with(name, ".h")) continue;
    std::string path = dir + "/" + name;
    if (!write_file(path, pen_embedded_files[i].data,
                    pen_embedded_files[i].len)) {
      std::fprintf(stderr, "error: cannot write runtime file '%s': %s\n",
                   path.c_str(), std::strerror(errno));
      remove_sources(dir);
      platform::remove_dir(dir);
      return 1;
    }
  }
  if (in_out_path.empty()) in_out_path = dir + "/program" + platform::exe_suffix();

  // Absolute paths keep the caller's cwd irrelevant; quoted includes in
  // gen.c resolve against the temp dir, and -I makes it explicit.
  std::string inc = "-I" + dir;
  std::string rt_c = dir + "/cstar_rt.c";

  // ---- runtime object: prebuilt (embedded) or compiled into the cache ----
  // The runtime TU is identical for every program and dominates the cold
  // compile (~6 s of clang -O3 vs a fraction of that for gen.c). Two fast
  // paths avoid it:
  //   1. `make` precompiled the object with the exact flags below and
  //      embedded it next to the runtime sources (plus the build host's ISA
  //      fingerprint). A cold cache installs that object with no clang run.
  //      It is only used when the host's CPU fingerprint (cpuid feature
  //      flags) matches the build host's, so a copied binary cannot execute
  //      incompatible code.
  //   2. Otherwise the object is compiled once per distinct embedded-runtime
  //      content + flags + CPU into $XDG_CACHE_HOME/cstar/rt-<key>.o, and
  //      every program links gen.c against that object (no cross-TU inlining
  //      without LTO, so the result matches the single-invocation build).
  // Any miss or cache problem falls back to — or degrades to — the original
  // paths: never worse than before.
  std::string rt_obj;      // object to link with gen.c ("" = both TUs at once)
  std::string rt_obj_tmp;  // temp object to unlink after linking (no install)
  {
    std::string cdir = cache_dir();
    const std::string cpu = cstar::cpu_fingerprint();
    std::string blob;
    for (unsigned int i = 0; i < pen_embedded_files_count; ++i) {
      blob.append(pen_embedded_files[i].name);
      blob.append(
          reinterpret_cast<const char*>(pen_embedded_files[i].data),
          pen_embedded_files[i].len);
    }
    for (const char* f : kClangFlags) {  // the exact object-compile flags
      blob += f;
      blob += ' ';
    }
    blob += "-c";
    blob += "|cpu:";  // -march=native objects are per-machine: scope the key
    blob += cpu;
    // A bundled compiler (SPEC §10) scopes the key too; "" for clang on PATH,
    // so those keys are unchanged.
    blob += platform::compiler_identity();
    std::string key = cdir.empty() ? std::string() : compute_cache_key(blob);
    std::string rt_o = key.empty() ? std::string() : cdir + "/rt-" + key + ".o";
    // ensure_dir up front: a cold cache directory must exist before the
    // object is installed (both run and build modes).
    bool have_dir = !rt_o.empty() && ensure_dir(cdir);

    unsigned int pre_len = 0;
    const unsigned char* pre = find_embedded("cstar_rt.o", pre_len);
    unsigned int sig_len = 0;
    const unsigned char* sig = find_embedded("cstar_rt.cpu", sig_len);
    const bool pre_ok = pre != nullptr && pre_len > 0 &&
                        embedded_runtime_usable(sig, sig_len);

    if (have_dir && platform::is_readable(rt_o)) {
      rt_obj = rt_o;  // hit: link straight against the cached object
    } else if (pre_ok) {
      // Cold cache: install the embedded object atomically (no clang run).
      // Without a cache dir it still beats compiling both TUs together.
      std::string dest = have_dir ? rt_o : (dir + "/cstar_rt.o");
      std::string tmp_o = dest + ".tmp" + platform::process_tag();
      if (write_file(tmp_o, pre, pre_len) &&
          platform::rename_replace(tmp_o, dest)) {
        rt_obj = dest;
        if (!have_dir) rt_obj_tmp = dest;
      } else {
        platform::remove_file(tmp_o);  // degrade to the on-demand compile below
      }
    }
    if (rt_obj.empty() && have_dir) {
      // Miss: compile the runtime TU (stdio inherited — diagnostics print
      // exactly as in the single-invocation build), then install the
      // object into the cache atomically.
      std::string tmp_o = rt_o + ".tmp" + platform::process_tag();
      std::vector<std::string> rt_cmd = clang_command();
      rt_cmd.insert(rt_cmd.end(), {"-c", "-o", tmp_o, inc, rt_c});
      const platform::CommandResult cr = platform::run_command(rt_cmd);
      if (!(cr.exited && cr.code == 0)) {
        if (!cr.started) {
          std::fprintf(stderr, "error: cannot run 'clang': %s\n",
                       std::strerror(cr.err));
          if (cr.err == ENOENT) {
            std::fprintf(stderr,
                         "error: 'clang' was not found on PATH; the cstar "
                         "toolchain requires clang to build programs\n");
          }
        } else if (cr.signal != 0) {
          std::fprintf(stderr, "error: clang terminated by signal %d\n",
                       cr.signal);
        }
        platform::remove_file(tmp_o);
        remove_sources(dir);
        platform::remove_dir(dir);
        return 1;
      }
      if (platform::rename_replace(tmp_o, rt_o)) {
        rt_obj = rt_o;  // cold install; concurrent racers write same bytes
      } else {
        rt_obj = tmp_o;       // cache unusable — still skip a second full
        rt_obj_tmp = tmp_o;   // runtime compile; unlink the temp afterwards
      }
    }
  }

  std::vector<std::string> link = clang_command();
  link.insert(link.end(),
              {"-o", in_out_path, inc, gen, rt_obj.empty() ? rt_c : rt_obj});
  for (const std::string& a : platform::program_link_args()) link.push_back(a);
  const platform::CommandResult r = platform::run_command(link);
  if (!r.started) {
    std::fprintf(stderr, "error: cannot run 'clang': %s\n",
                 std::strerror(r.err));
    if (r.err == ENOENT) {
      std::fprintf(stderr,
                   "error: 'clang' was not found on PATH; the cstar "
                   "toolchain requires clang to build programs\n");
    }
    if (!rt_obj_tmp.empty()) platform::remove_file(rt_obj_tmp);
    remove_sources(dir);
    platform::remove_dir(dir);
    return 1;
  }
  if (!(r.exited && r.code == 0)) {
    if (r.signal != 0) {
      std::fprintf(stderr, "error: clang terminated by signal %d\n", r.signal);
    }
    platform::remove_file(in_out_path);
    if (!rt_obj_tmp.empty()) platform::remove_file(rt_obj_tmp);
    remove_sources(dir);
    platform::remove_dir(dir);
    return 1;
  }
  if (!rt_obj_tmp.empty()) platform::remove_file(rt_obj_tmp);
  remove_sources(dir);
  platform::remove_dir(dir);  // fails while a cache-less run's program is inside
  return 0;
}

// The default entry file for `run` / `build` / `check` without a file.
constexpr const char kDefaultEntry[] = "index.cst";

// True for a source path: it ends in `.cst` (SPEC §10). The legacy `.pen` /
// `.pent` were removed in 0.4.0; `legacy_source_hint` explains the rename.
bool is_source_path(const std::string& p) { return ends_with(p, ".cst"); }

// For a path ending in the removed `.pen` / `.pent`: the second line of the
// usage error, naming the `.cst` file to rename it to. Empty otherwise.
std::string legacy_source_hint(const std::string& p) {
  std::size_t strip = 0;
  if (ends_with(p, ".pen")) {
    strip = 4;
  } else if (ends_with(p, ".pent")) {
    strip = 5;
  } else {
    return std::string();
  }
  return "rename it to '" + p.substr(0, p.size() - strip) +
         ".cst' (the .pen/.pent extensions were removed in cstar 0.4)";
}

int source_path_error(const std::string& p) {
  std::string message = "source path must end with '.cst': '" + p + "'";
  const std::string hint = legacy_source_hint(p);
  if (!hint.empty()) message += "\n" + hint;
  return usage_error(message);
}

// `tools/scanner.cst` -> `scanner` (in the current directory): the source
// basename without its extension, plus the platform's executable suffix
// (`scanner.exe` on Windows).
std::string default_output(const std::string& source_path) {
  std::size_t start = 0;
  for (std::size_t i = source_path.size(); i > 0; --i) {
    if (platform::is_path_separator(source_path[i - 1])) {
      start = i;
      break;
    }
  }
  std::string base = source_path.substr(start);
  base.resize(base.size() - 4);  // strip the validated ".cst"
  return base + platform::exe_suffix();
}

// A program read, parsed and linked, before semantic analysis.
struct Loaded {
  std::string source;
  cstar::Diagnostics diags;
  cstar::Program program;
  cstar::LinkResult linked;
  std::string header_blob;  // contents of local headers (run-cache key)
  std::string libs_blob;    // resolved extern library paths (run-cache key)
};

// SPEC §16.6: the first package whose files are not those of cstar.lock, or
// nullptr. Reads all their files, so it is called only before compiling.
const cstar::UsedPackage* changed_package(const cstar::LinkResult& linked) {
  for (const cstar::UsedPackage& p : linked.packages)
    if (cstar::package_checksum(p.dir) != p.sha256) return &p;
  return nullptr;
}

void report_changed(const cstar::UsedPackage& p, cstar::Diagnostics& diags) {
  diags.error(p.loc, "package '" + p.name +
                         "' was changed after it was installed; run 'cstar "
                         "install'");
}

// False after a message on stderr. The files of packages are not compared yet
// (packages_unchanged does it), unless something failed.
bool load_program(const std::string& source_path, bool check, Loaded& p) {
  if (!read_file(source_path, p.source)) {
    std::fprintf(stderr, "error: cannot read source file '%s': %s\n",
                 source_path.c_str(), std::strerror(errno));
    return false;
  }

  p.diags.set_source(source_path, p.source);
  if (!cstar::parse_source(source_path, p.source, p.program, p.diags))
    return false;

  // Stage 2D: expand imports. In check mode every imported declaration is
  // kept for full validation; run/build prune imported declarations that are
  // unreachable, before semantic analysis or code generation.
  // Errors wait until it is known that they do not come from a changed package.
  p.diags.hold();
  bool ok = cstar::link_imports(p.program, source_path, check, kVersion,
                                p.linked, p.diags);
  p.diags.set_source(source_path, p.source);  // current file for diagnostics

  // SPEC §15.3: local headers, resolved in every mode (`check` reports a
  // missing one); their contents key the run cache.
  ok = ok && cstar::resolve_local_headers(p.program, source_path, p.header_blob,
                                          p.diags);
  if (!ok) {
    const cstar::UsedPackage* changed = changed_package(p.linked);
    p.diags.release(changed == nullptr);
    if (changed != nullptr) report_changed(*changed, p.diags);
    return false;
  }
  p.diags.release(true);
  // SPEC §15.4: extern library file names for this OS, fixed at compile
  // time; resolved relative paths key the run cache.
  cstar::resolve_extern_libraries(p.program, source_path, p.libs_blob);
  return true;
}

// The check before every compilation; false after a message on stderr.
bool packages_unchanged(Loaded& p) {
  const cstar::UsedPackage* changed = changed_package(p.linked);
  if (changed != nullptr) report_changed(*changed, p.diags);
  return changed == nullptr;
}

// `source_path` compiled to the executable `out`, as `build` does it; also
// what `cstar start` runs (manager.cpp). 0, or 1 after a message.
int build_program(const std::string& source_path, const std::string& out) {
  Loaded p;
  if (!load_program(source_path, false, p) || !packages_unchanged(p)) return 1;
  if (!cstar::semantic_check(p.program, p.diags)) return 1;
  std::string path = out;
  return compile_program(p.program, path) != 0 ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  // UTF-8 arguments and byte-exact std streams on every platform.
  const std::vector<std::string> argv_utf8 = platform::init_process(argc, argv);
  std::vector<std::string> args;
  for (std::size_t i = 1; i < argv_utf8.size(); ++i) args.push_back(argv_utf8[i]);

  if (args.empty()) return usage_error("no input file given");
  if (args[0] == "--help" || args[0] == "-h") {
    print_usage(stdout);
    return 0;
  }
  if (args[0] == "--version" || args[0] == "-v") {
    std::printf("cstar %s\n", kVersion);
    return 0;
  }

  if (args[0] == "install") {  // SPEC §16.9
    if (args.size() > 1) return usage_error("'install' takes no arguments");
    return cstar::install_main(kVersion);
  }
  if (args[0] == "add") {  // SPEC §16.10
    cstar::AddRequest request;
    const std::string wrong = cstar::parse_add(
        std::vector<std::string>(args.begin() + 1, args.end()), request);
    if (!wrong.empty()) return usage_error(wrong);
    return cstar::add_main(kVersion, request);
  }

  if (args[0] == "new") {  // SPEC §16.11
    cstar::NewRequest request;
    const std::string wrong = cstar::parse_new(
        std::vector<std::string>(args.begin() + 1, args.end()), request);
    if (!wrong.empty()) return usage_error(wrong);
    return cstar::new_main(request);
  }

  // SPEC §10.1: background programs.
  if (cstar::is_manager_command(args[0])) {
    const cstar::ManagerHooks hooks = {build_program, usage_error,
                                       source_path_error, kDefaultEntry};
    return cstar::manager_main(args, hooks);
  }

  Mode mode = Mode::Run;
  std::size_t first = 0;  // index of the source path in args
  if (args[0] == "run" || args[0] == "build" || args[0] == "check") {
    if (args.size() < 2) {
      // No file: the default entry ./index.cst (like Node's index.js).
      if (!is_regular_file(kDefaultEntry)) {
        return usage_error(std::string("no source file given and ./") +
                           kDefaultEntry + " does not exist");
      }
      args.push_back(kDefaultEntry);
    }
    if (args[0] == "run") {
      mode = Mode::Run;
    } else if (args[0] == "build") {
      mode = Mode::Build;
    } else {
      mode = Mode::Check;
    }
    first = 1;
  }
  // Anything else is the bare `cstar <file.cst> [args...]` run form.

  const std::string source_path = args[first];
  std::vector<std::string> extra(args.begin() + static_cast<long>(first) + 1,
                                 args.end());

  if (!is_source_path(source_path)) return source_path_error(source_path);

  std::string build_out;
  if (mode == Mode::Build) {
    for (std::size_t i = 0; i < extra.size(); ++i) {
      if (extra[i] == "-o") {
        if (i + 1 >= extra.size()) {
          return usage_error("'-o' requires an output path");
        }
        if (!build_out.empty()) {
          return usage_error("'-o' given more than once");
        }
        build_out = extra[i + 1];
        ++i;
      } else {
        return usage_error("unexpected argument '" + extra[i] +
                           "' (usage: cstar build [<file.cst>] [-o out])");
      }
    }
    if (build_out.empty()) {
      build_out = default_output(source_path);
      if (is_directory(build_out)) {
        return usage_error("default output '" + build_out +
                           "' is a directory; choose a name with -o");
      }
    }
  } else if (mode == Mode::Check) {
    if (!extra.empty()) {
      return usage_error("'check' takes no arguments beyond the source file");
    }
  }

  if (mode == Mode::Build) return build_program(source_path, build_out);

  Loaded loaded;
  if (!load_program(source_path, mode == Mode::Check, loaded)) return 1;

  // Cache fast path for `run`. The key covers the entry source and every
  // imported module's source, so editing a dependency invalidates the cached
  // binary, plus the entry path as given and any resolved relative extern
  // library paths (SPEC §14.7).
  std::string cache_bin;
  if (mode == Mode::Run) {
    std::string cdir = cache_dir();
    if (!cdir.empty()) {
      std::string key_material = loaded.source;
      if (!loaded.linked.dependency_blob.empty()) {
        key_material.push_back('\0');
        key_material += loaded.linked.dependency_blob;
      }
      if (!loaded.header_blob.empty()) {  // only with local headers
        key_material.push_back('\0');
        key_material += loaded.header_blob;
      }
      // SPEC §14.7: the program prints its path as given in runtime errors,
      // and a relative extern library path is fixed into it as resolved
      // here, so both are part of what the cached program is.
      key_material.push_back('\0');
      key_material += "path:";
      key_material += source_path;
      if (!loaded.libs_blob.empty()) {
        key_material.push_back('\0');
        key_material += "libs:";
        key_material += loaded.libs_blob;
      }
      std::string key = compute_cache_key(key_material);
      if (!key.empty() && ensure_dir(cdir)) {
        // `<key>.bin` (POSIX) or `<key>.exe` (Windows, which runs only
        // files it recognises as programs).
        const char* sfx = platform::exe_suffix();
        cache_bin = cdir + "/" + key + (sfx[0] != '\0' ? sfx : ".bin");
        if (platform::is_executable(cache_bin)) {
          // Cache hit. POSIX never comes back on success (the driver
          // becomes the program); Windows comes back with the program's
          // exit code. If it could not be started, fall through and
          // recompile.
          int code = 0;
          if (platform::run_program(cache_bin, extra, false, &code)) return code;
        }
      }
    }
  }

  if (!packages_unchanged(loaded)) return 1;
  if (!cstar::semantic_check(loaded.program, loaded.diags)) return 1;

  if (mode == Mode::Check) return 0;  // silent success

  // Linked beside its place in the cache and then renamed, so that a second
  // run of the same program never meets a file that is still being written
  // (SPEC §10).
  std::string out;
  if (!cache_bin.empty())
    out = cache_bin + ".tmp" + platform::process_tag() + platform::exe_suffix();
  if (compile_program(loaded.program, out) != 0) return 1;
  if (!cache_bin.empty()) {
    if (!platform::rename_replace(out, cache_bin)) {
      const int err = errno;
      platform::remove_file(out);
      // Windows does not replace a program that is running: another run was
      // faster, and its file is the same program.
      if (!platform::is_executable(cache_bin)) {
        std::fprintf(stderr, "error: cannot write '%s': %s\n",
                     cache_bin.c_str(), std::strerror(err));
        return 1;
      }
    }
    out = cache_bin;
  }

  // With a cache the binary stays as the cache entry; without one it was
  // built into the scratch dir and must not outlive the run.
  int code = 0;
  if (!platform::run_program(out, extra, cache_bin.empty(), &code)) {
    std::fprintf(stderr, "error: cannot execute '%s': %s\n", out.c_str(),
                 std::strerror(errno));
    return 1;
  }
  return code;  // Windows: the child's exit code (POSIX never gets here)
}
