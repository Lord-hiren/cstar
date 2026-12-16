/* extern_call.c — prototype of SPEC §15.4 extern declarations (plan 11-01).
 *
 * The cstar source this stands for:
 *
 *     extern "m":
 *         cos(x: float) -> float
 *         nosuch_function(x: float) -> float
 *
 *     extern "c":
 *         strlen(s: text) -> usize
 *         abs(n: i32) -> i32 as c_abs
 *
 *     extern "libm.so.6", "ucrtbase.dll":
 *         sqrt(x: float) -> float
 *
 *     extern "nosuch_cstar_library":
 *         f(x: int) -> int
 *
 * Generated shape: one library slot per extern block (the candidate names for
 * this OS, a lazily opened handle) and one typed function pointer per
 * declaration, resolved on its first call. After that a call is a plain
 * indirect call through a correctly typed pointer: no libffi, no boxing.
 * Libraries are never closed (a handle lives until the program exits).
 */
#include "proto.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

/* ---- the library slot (Phase 13 moves this into the runtime) ------------- */
typedef struct proto_lib {
  const char* display;      /* the first string of the extern header */
  const char* const* names; /* candidate file names for THIS OS, in order */
  size_t nnames;
  void* handle; /* NULL until loaded; a failed load is retried next call */
} proto_lib;

#ifdef _WIN32
static void* proto_os_load(const char* utf8) {
  wchar_t w[1024];
  DWORD flags = LOAD_LIBRARY_SEARCH_DEFAULT_DIRS;
  if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, w, 1024) == 0)
    return NULL;
  /* A name with a folder part is loaded from that folder; a bare name is
   * searched in the program's folder, System32 and AddDllDirectory folders —
   * never the current folder (the same rule as the driver's clang lookup). */
  if (wcschr(w, L'\\') != NULL || wcschr(w, L'/') != NULL)
    flags |= LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR;
  return (void*)LoadLibraryExW(w, NULL, flags);
}
static void* proto_os_sym(void* h, const char* name) {
  FARPROC f = GetProcAddress((HMODULE)h, name);
  void* p;
  memcpy(&p, &f, sizeof p); /* function pointer → void*, no cast warning */
  return p;
}
#else
static void* proto_os_load(const char* name) {
  /* RTLD_LOCAL: one library's symbols never satisfy another's lookups. */
  return dlopen(name, RTLD_NOW | RTLD_LOCAL);
}
static void* proto_os_sym(void* h, const char* name) {
  return dlsym(h, name);
}
#endif

static void* proto_lib_get(proto_lib* lib, int line) {
  char tried[512];
  size_t used = 0, i;
  if (lib->handle != NULL) return lib->handle;
  tried[0] = '\0';
  for (i = 0; i < lib->nnames; i++) {
    lib->handle = proto_os_load(lib->names[i]);
    if (lib->handle != NULL) return lib->handle;
    used += (size_t)snprintf(tried + used, sizeof tried - used, "%s%s",
                             i ? ", " : "", lib->names[i]);
    if (used >= sizeof tried) used = sizeof tried - 1;
  }
  cs_runtime_error_as("OSError", line, "cannot load library '%s' (tried %s)",
                      lib->display, tried);
}

static void* proto_sym_get(proto_lib* lib, const char* name, int line) {
  void* h = proto_lib_get(lib, line);
  void* p = proto_os_sym(h, name);
  if (p == NULL)
    cs_runtime_error_as("OSError", line, "function '%s' not found in library '%s'",
                        name, lib->display);
  return p;
}

/* ---- the generated tables ------------------------------------------------- *
 * The compiler expands each header string into this OS's candidates (§15.4):
 * an alias `c`/`m` → the C library; a name with a folder part or a library
 * suffix → as written, but only if the suffix is this OS's; a bare name →
 * lib<name>.so, <name>.so (Linux) or <name>.dll, lib<name>.dll (Windows). */
#ifdef _WIN32
static const char* const cs_lib0_names[] = {"ucrtbase.dll"};
static const char* const cs_lib1_names[] = {"ucrtbase.dll"};
static const char* const cs_lib2_names[] = {"ucrtbase.dll"};
static const char* const cs_lib3_names[] = {"nosuch_cstar_library.dll",
                                            "libnosuch_cstar_library.dll"};
#else
static const char* const cs_lib0_names[] = {"libm.so.6"};
static const char* const cs_lib1_names[] = {"libc.so.6"};
static const char* const cs_lib2_names[] = {"libm.so.6"};
static const char* const cs_lib3_names[] = {"libnosuch_cstar_library.so",
                                            "nosuch_cstar_library.so"};
#endif
static proto_lib cs_lib0 = {"m", cs_lib0_names, 1, NULL};
static proto_lib cs_lib1 = {"c", cs_lib1_names, 1, NULL};
static proto_lib cs_lib2 = {"libm.so.6", cs_lib2_names, 1, NULL};
static proto_lib cs_lib3 = {"nosuch_cstar_library", cs_lib3_names, 2, NULL};

static double (*cs_x_cos)(double);
static double (*cs_x_nosuch_function)(double);
static size_t (*cs_x_strlen)(const char*);
static int32_t (*cs_x_c_abs)(int32_t);
static double (*cs_x_sqrt)(double);
static int64_t (*cs_x_f)(int64_t);

/* A typed pointer from a void* symbol (POSIX guarantees the round trip). */
#define PROTO_BIND(slot, lib, sym, line)                                      \
  do {                                                                         \
    if ((slot) == NULL) {                                                      \
      void* p_ = proto_sym_get(&(lib), (sym), (line));                         \
      memcpy(&(slot), &p_, sizeof p_);                                         \
    }                                                                          \
  } while (0)

static cs_value cs_w_cos(cs_value x, int line) {
  double cx = proto_arg_float(x, "cos", "x", line);
  PROTO_BIND(cs_x_cos, cs_lib0, "cos", line);
  return cs_float(cs_x_cos(cx));
}
static cs_value cs_w_nosuch_function(cs_value x, int line) {
  double cx = proto_arg_float(x, "nosuch_function", "x", line);
  PROTO_BIND(cs_x_nosuch_function, cs_lib0, "nosuch_function", line);
  return cs_float(cs_x_nosuch_function(cx));
}
static cs_value cs_w_strlen(cs_value s, int line) {
  proto_ctext t;
  const char* cs_;
  size_t r;
  proto_check_text(s, "strlen", "s", line);
  PROTO_BIND(cs_x_strlen, cs_lib1, "strlen", line); /* before the copy */
  cs_ = proto_copy_text(&t, s, line);
  r = cs_x_strlen(cs_);
  proto_text_done(&t);
  if (r > (size_t)INT64_MAX)
    cs_runtime_error_as("ValueError", line,
                        "strlen() returned a usize out of range for int");
  return cs_int((int64_t)r);
}
static cs_value cs_w_c_abs(cs_value n, int line) {
  int32_t cn = (int32_t)proto_arg_range(n, INT32_MIN, INT32_MAX, "i32", "c_abs",
                                        "n", line);
  PROTO_BIND(cs_x_c_abs, cs_lib1, "abs", line); /* `as c_abs`: C name is abs */
  return cs_int((int64_t)cs_x_c_abs(cn));
}
static cs_value cs_w_sqrt(cs_value x, int line) {
  double cx = proto_arg_float(x, "sqrt", "x", line);
  PROTO_BIND(cs_x_sqrt, cs_lib2, "sqrt", line);
  return cs_float(cs_x_sqrt(cx));
}
static cs_value cs_w_f(cs_value x, int line) {
  int64_t cx = proto_arg_int(x, "f", "x", line);
  PROTO_BIND(cs_x_f, cs_lib3, "f", line);
  return cs_int(cs_x_f(cx));
}

int main(int argc, char** argv) {
  double acc = 0.0;
  int64_t i;
  cs_init(argc, argv, "extern_call.cst", NULL, 0);

  puts("-- calls through typed pointers");
  proto_show(cs_w_cos(cs_float(0.0), 10));
  proto_show(cs_w_cos(cs_int(1), 11));
  proto_show(cs_w_strlen(CS_STR("héllo"), 12)); /* bytes, not code points */
  proto_show(cs_w_c_abs(cs_int(-7), 13));
  proto_show(cs_w_sqrt(cs_float(2.0), 14));

  puts("-- the pointer is resolved once; later calls are direct");
  for (i = 0; i < 1000000; i++) acc += cs_w_cos(cs_int(i & 7), 20).as.d;
  printf("%.6f\n", acc);

  puts("-- errors");
  PROTO_TRY(proto_show(cs_w_nosuch_function(cs_float(1.0), 30)));
  PROTO_TRY(proto_show(cs_w_f(cs_int(1), 31)));
  PROTO_TRY(proto_show(cs_w_f(cs_int(1), 32))); /* retried, fails again */
  PROTO_TRY(proto_show(cs_w_c_abs(cs_int(INT64_C(1) << 31), 33)));
  PROTO_TRY(proto_show(cs_w_strlen(CS_STR("a\0b"), 34)));
  PROTO_TRY(proto_show(cs_w_cos(CS_STR("1"), 35)));
  return 0;
}
