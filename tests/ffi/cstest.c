/* cstest — the native library of the extern test cases (tests/cases/ext_*,
 * rt_ext_*, and the extern_cache/extern_retry checks of run_tests.sh;
 * SPEC §15.2, §15.4). tests/ffi/build.sh builds it into tests/cases/lib/ffi/
 * at the start of every harness run. Every function is plain C with fixed
 * results, so a case's output shows only the conversions at the boundary. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define CST_EXPORT __declspec(dllexport)
#else
#define CST_EXPORT __attribute__((visibility("default")))
#endif

/* The value cst_tag() returns: -DCST_TAG=<n> (the extern_cache check builds
 * two copies that differ only in it). */
#ifndef CST_TAG
#define CST_TAG 0
#endif

/* ---- integers: each returns its argument, so one call shows the argument
 * conversion (range-checked) and the result conversion ---- */
CST_EXPORT int8_t cst_i8(int8_t x) { return x; }
CST_EXPORT int16_t cst_i16(int16_t x) { return x; }
CST_EXPORT int32_t cst_i32(int32_t x) { return x; }
CST_EXPORT int64_t cst_i64(int64_t x) { return x; }
CST_EXPORT uint8_t cst_u8(uint8_t x) { return x; }
CST_EXPORT uint16_t cst_u16(uint16_t x) { return x; }
CST_EXPORT uint32_t cst_u32(uint32_t x) { return x; }
CST_EXPORT uint64_t cst_u64(uint64_t x) { return x; }
CST_EXPORT size_t cst_usize(size_t x) { return x; }

/* Results at the limits that a cstar int cannot pass in. */
CST_EXPORT uint64_t cst_u64_big(void) { return (uint64_t)1 << 63; }
CST_EXPORT size_t cst_usize_max(void) { return SIZE_MAX; }
CST_EXPORT uint64_t cst_u64_top(void) { return (uint64_t)INT64_MAX; }

/* Mixed widths in one call: the arguments arrive in order. */
CST_EXPORT int64_t cst_mix(int8_t a, uint16_t b, int32_t c, uint64_t d) {
  return (int64_t)a * 1000000 + (int64_t)b * 1000 + (int64_t)c + (int64_t)d;
}

/* ---- floats ---- */
CST_EXPORT float cst_f32_half(float x) { return x / 2.0f; }
CST_EXPORT double cst_f64_mix(float a, double b) { return (double)a + b; }

/* ---- bool ---- */
CST_EXPORT bool cst_not(bool b) { return !b; }

/* ---- text ---- */
CST_EXPORT const char* cst_greet(const char* name) {
  static char buf[1024];
  snprintf(buf, sizeof buf, "hello, %s!", name);
  return buf;
}
CST_EXPORT size_t cst_text_len(const char* s) { return strlen(s); }
CST_EXPORT const char* cst_null_text(void) { return NULL; }
CST_EXPORT const char* cst_bad_utf8(void) { return "ab\xff" "cd"; }

/* ---- bytes: the program passes the length itself ---- */
CST_EXPORT size_t cst_count(const void* p, size_t n, uint8_t b) {
  const unsigned char* q = (const unsigned char*)p;
  size_t i, k = 0;
  for (i = 0; i < n; i++)
    if (q[i] == b) k++;
  return k;
}

/* ---- ptr: an opaque counter object, and NULL both ways ---- */
typedef struct cst_counter {
  int64_t next;
  int64_t step;
} cst_counter;

CST_EXPORT void* cst_counter_new(int64_t start, int64_t step) {
  cst_counter* c = (cst_counter*)malloc(sizeof *c);
  if (c == NULL) return NULL;
  c->next = start;
  c->step = step;
  return c;
}
CST_EXPORT int64_t cst_counter_next(void* p) {
  cst_counter* c = (cst_counter*)p;
  int64_t v = c->next;
  c->next += c->step;
  return v;
}
CST_EXPORT void cst_counter_free(void* p) { free(p); }
CST_EXPORT void* cst_null_ptr(void) { return NULL; }
CST_EXPORT bool cst_is_null(void* p) { return p == NULL; }

/* ---- None: a void function, and a way to see that it ran ---- */
static int64_t cst_calls;
CST_EXPORT void cst_noop(void) { cst_calls++; }
CST_EXPORT int64_t cst_noop_calls(void) { return cst_calls; }

/* ---- buffer (SPEC §15.5): writes in place, and reads through a ptr ---- */
CST_EXPORT void cst_fill(void* p, size_t n, uint8_t v) {
  uint8_t* b = (uint8_t*)p;
  for (size_t i = 0; i < n; i++) b[i] = (uint8_t)(v + i);
}
CST_EXPORT uint64_t cst_sum(const void* p, size_t n) {
  const uint8_t* b = (const uint8_t*)p;
  uint64_t s = 0;
  for (size_t i = 0; i < n; i++) s += b[i];
  return s;
}

/* ---- the build tag ---- */
CST_EXPORT int32_t cst_tag(void) { return CST_TAG; }
