// modules.h — Stage 2D import linker and selective-loading pass.
//
// Link pipeline (called by the CLI after parse_source and before
// semantic_check):
//   1. Resolve every `import m` / `from m import x` to a source file
//      (relative to the importing file, the working directory, the
//      project's folder and packages (SPEC §16.4), then $CSTAR_PATH), parse
//      it once, and reject cycles.
//   2. Rename each imported module's top-level declarations to
//      `__csm<id>_<name>` and rewrite that module's own global references.
//      `from` imports and `module.name` references in the importer are
//      rewritten to those unique internal names, so imported names never
//      collide with the importing program or another module.
//   3. Flatten the module graph into the entry Program in import order. Each
//      module's top-level statements execute once, at its first import.
//   4. Unless `strict` (check mode), drop imported declarations that are not
//      reachable from the entry program or from imported module
//      initialisation. The pass is a single worklist over the AST; it adds
//      no runtime instructions.
//
// The importer only pays for what it names: an unused imported function,
// class, or pure global is never analysed, emitted, or compiled.
#pragma once

#include <string>
#include <vector>

#include "ast.h"
#include "diagnostics.h"

namespace cstar {

// A package from git that the program imports from (SPEC §16.6).
struct UsedPackage {
  std::string name;
  std::string dir;     // its folder in the cache
  std::string sha256;  // what its files must have, from cstar.lock
  SourceLoc loc;       // the dependency that names it
};

struct LinkResult {
  // In the order of their first import; filled also when linking fails. The
  // caller compares their files before it compiles.
  std::vector<UsedPackage> packages;
  // Canonical paths of every loaded module (entry excluded), in load order.
  std::vector<std::string> dependency_paths;
  // Cache-key material: path + '\0' + source for each dependency, in load
  // order, then the checksum of each used package. Empty when the program has
  // no imports.
  std::string dependency_blob;
};

// Expands imports in `program` (already parsed from `entry_path`).
// strict=false is run/build mode: unreachable imported declarations are
// removed before semantic analysis. strict=true is check mode: every
// imported declaration is validated. `cstar_version` is this cstar's, for
// packages that need a newer one. Returns false after reporting errors.
bool link_imports(Program& program, const std::string& entry_path,
                  bool strict, const std::string& cstar_version,
                  LinkResult& result, Diagnostics& diags);

// SPEC §15.3: resolves every `cinclude "file.h"` (after link_imports, so
// module items are included) from the folder of the .cst file that names
// it, sets CIncludeDecl::resolved, and appends run-cache key material for
// each local header and for every local header those include through
// `#include "…"` lines, recursively: "H\0" path "\0" contents "\0", in
// first-seen order. `key_blob` stays empty for a program without local
// headers. Returns false after reporting `cannot find header '<file>'`.
bool resolve_local_headers(Program& program, const std::string& entry_path,
                           std::string& key_blob, Diagnostics& diags);

// SPEC §15.4: the file names to try for one library string, in order, on
// Windows (`windows`) or Linux. The first matching row of the §15.4 table
// applies: "c"/"m"; an OS suffix (`.so`/`.so.N…`, `.dll` in any case: that
// OS only, else nothing); a folder part ('/' or '\\': both OSes); a bare
// name. A relative path with a folder part is joined to `decl_dir`, as
// written (no normalisation), except that on Windows every '/' of the
// joined path becomes '\\'; `*resolved` is set when that happened.
std::vector<std::string> library_candidates(const std::string& s,
                                            const std::string& decl_dir,
                                            bool windows, bool* resolved);

// SPEC §15.4: fills ExternLib::candidates for every extern block that a
// declaration of `program` still uses (after link_imports, so module
// blocks are included), for the driver's own OS, relative paths resolved
// from the canonical folder of the declaring file (the entry: entry_path).
// Appends run-cache key material for each resolved relative path:
// "L\0" path "\0". `key_blob` stays empty without such paths.
void resolve_extern_libraries(Program& program, const std::string& entry_path,
                              std::string& key_blob);

}  // namespace cstar
