/* proto.h — shared helpers for the native-interop prototypes (Phase 11, plan
 * 11-01). Not product code: these are the conversions and call shapes that
 * SPEC §15 specifies and that Phases 12–14 will emit from codegen.cpp (or move
 * into the runtime). Everything here uses only the public runtime ABI in
 * runtime/cstar_rt.h, exactly as gen.c does.
 *
 * Message texts are the SPEC §15.8 drafts; a prototype prints them so run.sh
 * can diff them against the .expected files.
 */
#ifndef CSTAR_INTEROP_PROTO_H
#define CSTAR_INTEROP_PROTO_H

#include "cstar_rt.h"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- printing helpers ---------------------------------------------------- */

static inline void proto_put_text(cs_value v) {
  if (v.tag == CS_STRING || v.tag == CS_BYTES)
    fwrite(v.as.s.p, 1, v.as.s.len, stdout);
  else
    fputs("<not text>", stdout);
}

/* print(v) through stdio (cs_print has its own buffer; mixing the two would
 * reorder the output). */
static inline void proto_show(cs_value v) {
  proto_put_text(cs_builtin_str(v, 0));
  fputc('\n', stdout);
}

/* Print `caught <Class>: <message>` for a caught exception instance. */
static inline void proto_print_exc(cs_value e) {
  fputs("caught ", stdout);
  proto_put_text(cs_getattr(e, "type", 0));
  fputs(": ", stdout);
  proto_put_text(cs_getattr(e, "message", 0));
  fputc('\n', stdout);
}

/* Run STMT under a cstar handler (the generated landing-pad protocol of
 * cstar_rt.h); an exception prints `caught <Class>: <message>`. */
#define PROTO_TRY(STMT)                                                        \
  do {                                                                         \
    cs_handler proto_h_;                                                       \
    if (setjmp(proto_h_.env) == 0) {                                           \
      cs_try_enter(&proto_h_, CS_H_CATCH);                                     \
      STMT;                                                                    \
      cs_try_leave(&proto_h_);                                                 \
    } else {                                                                   \
      cs_value proto_e_ = proto_h_.exc;                                        \
      proto_print_exc(proto_e_);                                               \
    }                                                                          \
  } while (0)

/* ---- cstar → C argument conversions (SPEC §15.2 draft) -------------------- *
 * fn/arg name the cstar callee and parameter for the error texts. Every
 * conversion takes the call's source line, like every failing runtime op. */

static inline int64_t proto_arg_int(cs_value v, const char* fn,
                                    const char* arg, int line) {
  if (v.tag != CS_INT) /* bool is not int in cstar (SPEC §5.1) */
    cs_runtime_error_as("TypeError", line,
                        "%s() argument '%s' must be int, got %s", fn, arg,
                        cs_type_name(v));
  return v.as.i;
}

/* Narrow integer types: the cstar int must fit; no silent truncation. */
static inline int64_t proto_arg_range(cs_value v, int64_t lo, int64_t hi,
                                      const char* ctype, const char* fn,
                                      const char* arg, int line) {
  int64_t x = proto_arg_int(v, fn, arg, line);
  if (x < lo || x > hi)
    cs_runtime_error_as("ValueError", line,
                        "%s() argument '%s' out of range for %s: %" PRId64, fn,
                        arg, ctype, x);
  return x;
}

/* u64 accepts any non-negative int (cstar ints are int64). */
static inline uint64_t proto_arg_u64(cs_value v, const char* fn,
                                     const char* arg, int line) {
  int64_t x = proto_arg_int(v, fn, arg, line);
  if (x < 0)
    cs_runtime_error_as("ValueError", line,
                        "%s() argument '%s' out of range for u64: %" PRId64,
                        fn, arg, x);
  return (uint64_t)x;
}

/* float accepts float and int (int converts like float(x), SPEC §5.11). */
static inline double proto_arg_float(cs_value v, const char* fn,
                                     const char* arg, int line) {
  if (v.tag == CS_FLOAT) return v.as.d;
  if (v.tag == CS_INT) return (double)v.as.i;
  cs_runtime_error_as("TypeError", line,
                      "%s() argument '%s' must be float, got %s", fn, arg,
                      cs_type_name(v));
}

static inline int proto_arg_bool(cs_value v, const char* fn, const char* arg,
                                 int line) {
  if (v.tag != CS_BOOL)
    cs_runtime_error_as("TypeError", line,
                        "%s() argument '%s' must be bool, got %s", fn, arg,
                        cs_type_name(v));
  return v.as.b ? 1 : 0;
}

/* text → const char*: a NUL-terminated copy that lives for the call only.
 * cstar text may be a slice into a larger buffer (no terminator) and may hold
 * NUL bytes; C cannot see either, so the copy is made and NUL is rejected.
 * Small texts use the caller's stack buffer (no malloc on the common path). */
typedef struct proto_ctext {
  char* p;
  char small[64];
  int heap;
} proto_ctext;

/* Two steps, so that every argument is checked (left to right) before any
 * copy is made: a raise never leaks a copy, and the error names the leftmost
 * bad argument. */
static inline void proto_check_text(cs_value v, const char* fn,
                                    const char* arg, int line) {
  if (v.tag != CS_STRING)
    cs_runtime_error_as("TypeError", line,
                        "%s() argument '%s' must be text, got %s", fn, arg,
                        cs_type_name(v));
  if (v.as.s.len > 0 && memchr(v.as.s.p, '\0', v.as.s.len) != NULL)
    cs_runtime_error_as("ValueError", line,
                        "%s() argument '%s' contains a NUL byte", fn, arg);
}

static inline const char* proto_copy_text(proto_ctext* t, cs_value v,
                                          int line) {
  size_t n = v.as.s.len;
  if (n < sizeof t->small) {
    t->p = t->small;
    t->heap = 0;
  } else {
    t->p = (char*)malloc(n + 1u);
    if (t->p == NULL) cs_runtime_error(line, "out of memory");
    t->heap = 1;
  }
  if (n > 0) memcpy(t->p, v.as.s.p, n);
  t->p[n] = '\0';
  return t->p;
}

static inline void proto_text_done(proto_ctext* t) {
  if (t->heap) free(t->p);
}

/* bytes → (pointer, length): no copy. The value stays rooted in the caller's
 * frame and no collection can run inside native code (SPEC §15.7), so the
 * pointer is valid for the whole call. C must treat it as read-only. */
static inline const uint8_t* proto_arg_bytes(cs_value v, size_t* len,
                                             const char* fn, const char* arg,
                                             int line) {
  if (v.tag != CS_BYTES)
    cs_runtime_error_as("TypeError", line,
                        "%s() argument '%s' must be bytes, got %s", fn, arg,
                        cs_type_name(v));
  *len = v.as.s.len;
  return (const uint8_t*)v.as.s.p;
}

/* ---- C → cstar result conversions ----------------------------------------- */

/* A `-> text` result: NULL gives None; otherwise the NUL-terminated C string
 * is copied into a fresh GC text and validated as UTF-8 (cstar text is always
 * valid UTF-8). The copy is taken before control returns to cstar code, so
 * the C side may reuse or free its buffer afterwards.
 * Prototype note: the copy is made by the public decode() entry (it copies
 * into a fresh GC text); the validator below exists only so the prototype
 * reports the §15.8 text. Phase 12 adds one runtime entry (cs_text_from_c)
 * that validates and copies in one pass. */
static inline int proto_utf8_valid(const unsigned char* s, size_t n) {
  size_t i = 0;
  while (i < n) {
    unsigned char c = s[i];
    size_t k;
    uint32_t cp;
    if (c < 0x80u) { i++; continue; }
    if (c >= 0xC2u && c <= 0xDFu) { k = 1; cp = c & 0x1Fu; }
    else if (c >= 0xE0u && c <= 0xEFu) { k = 2; cp = c & 0x0Fu; }
    else if (c >= 0xF0u && c <= 0xF4u) { k = 3; cp = c & 0x07u; }
    else return 0;
    for (size_t j = 1; j <= k; j++) {
      if (i + j >= n || (s[i + j] & 0xC0u) != 0x80u) return 0;
      cp = (cp << 6) | (s[i + j] & 0x3Fu);
    }
    if ((k == 2 && cp < 0x800u) || (k == 3 && cp < 0x10000u) ||
        cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu))
      return 0;
    i += k + 1;
  }
  return 1;
}

static inline cs_value proto_ret_text(const char* p, const char* fn, int line) {
  size_t n;
  if (p == NULL) return cs_none();
  n = strlen(p);
  if (!proto_utf8_valid((const unsigned char*)p, n))
    cs_runtime_error_as("ValueError", line, "%s() returned invalid UTF-8", fn);
  /* decode() copies into a fresh GC text block. */
  return cs_builtin_decode(cs_bytes_of(p, n), line);
}

#endif
