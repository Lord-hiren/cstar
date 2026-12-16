/* c_function.c — prototype of SPEC §15.3 C functions (plan 11-01, AC-1).
 *
 * The cstar source this stands for:
 *
 *     cinclude "<stdio.h>"
 *
 *     cfunc add(a: int, b: i32) -> int:
 *         return a + b;
 *
 *     cfunc describe(x: float, s: text, data: bytes) -> text:
 *         static char out[160];
 *         snprintf(out, sizeof out, "%s|%zu|%.2f|%u", s, data_len, x,
 *                  data_len ? data[0] : 0u);
 *         return out;
 *
 *     cfunc half(n: int) -> int:
 *         if (n % 2 != 0) cstar_raise("ValueError", "odd number");
 *         return n / 2;
 *
 *     cfunc broken() -> text:
 *         return "\xff\xfe";
 *
 *     cfunc nothing() -> text:
 *         return NULL;
 *
 * Generated shape: each cfunc becomes (1) a `static` C function whose body is
 * the user's C verbatim, with C parameter types from §15.2, and (2) a wrapper
 * with the ordinary cs_value calling convention that converts the arguments,
 * calls (1) and converts the result. `bytes` parameters expand to a pointer
 * and a `<name>_len` parameter.
 */
#include "proto.h"

/* --- what the generator emits for `cstar_raise` (one helper per program) -- */
static int cs_native_line; /* the cstar line of the native call in progress */

CS_NORETURN static void cstar_raise(const char* cls, const char* msg) {
  cs_runtime_error_as(cls, cs_native_line, "%s", msg);
}

/* --- (1) the C bodies, verbatim -------------------------------------------- */
static int64_t cs_cf_add(int64_t a, int32_t b) {
  return a + b;
}

static const char* cs_cf_describe(double x, const char* s, const uint8_t* data,
                                  size_t data_len) {
  static char out[160];
  snprintf(out, sizeof out, "%s|%zu|%.2f|%u", s, data_len, x,
           data_len ? data[0] : 0u);
  return out;
}

static int64_t cs_cf_half(int64_t n) {
  if (n % 2 != 0) cstar_raise("ValueError", "odd number");
  return n / 2;
}

static const char* cs_cf_broken(void) {
  return "\xff\xfe";
}

static const char* cs_cf_nothing(void) {
  return NULL;
}

/* --- (2) the wrappers -------------------------------------------------------- */
static cs_value cs_w_add(cs_value a, cs_value b, int line) {
  int64_t ca = proto_arg_int(a, "add", "a", line);
  int32_t cb = (int32_t)proto_arg_range(b, INT32_MIN, INT32_MAX, "i32", "add",
                                        "b", line);
  cs_native_line = line;
  return cs_int(cs_cf_add(ca, cb));
}

static cs_value cs_w_describe(cs_value x, cs_value s, cs_value data, int line) {
  proto_ctext ts;
  size_t dlen;
  double cx;
  const uint8_t* cd;
  const char* cs;
  const char* r;
  cs_value out;
  /* Step 1: check every argument left to right (raises allocate nothing).
   * Step 2: make the text copies. */
  cx = proto_arg_float(x, "describe", "x", line);
  proto_check_text(s, "describe", "s", line);
  cd = proto_arg_bytes(data, &dlen, "describe", "data", line);
  cs = proto_copy_text(&ts, s, line);
  cs_native_line = line;
  r = cs_cf_describe(cx, cs, cd, dlen);
  out = proto_ret_text(r, "describe", line);
  proto_text_done(&ts);
  return out;
}

static cs_value cs_w_half(cs_value n, int line) {
  int64_t cn = proto_arg_int(n, "half", "n", line);
  cs_native_line = line;
  return cs_int(cs_cf_half(cn));
}

static cs_value cs_w_broken(int line) {
  cs_native_line = line;
  return proto_ret_text(cs_cf_broken(), "broken", line);
}

static cs_value cs_w_nothing(int line) {
  cs_native_line = line;
  return proto_ret_text(cs_cf_nothing(), "nothing", line);
}

#define show proto_show

int main(int argc, char** argv) {
  cs_value r = cs_unset();
  cs_value long_text = cs_unset();
  cs_value* slots[2] = {&r, &long_text};
  cs_frame f;
  cs_init(argc, argv, "c_function.cst", NULL, 0);
  cs_frame_begin(&f, slots, 2);

  puts("-- int and i32 parameters");
  show(cs_w_add(cs_int(40), cs_int(2), 10));
  show(cs_w_add(cs_int(INT64_C(1) << 40), cs_int(-1), 11));
  PROTO_TRY(show(cs_w_add(cs_int(1), cs_int(INT64_C(3000000000)), 12)));
  PROTO_TRY(show(cs_w_add(cs_float(1.5), cs_int(1), 13)));
  PROTO_TRY(show(cs_w_add(cs_bool(true), cs_int(1), 14)));

  puts("-- float, text, bytes parameters and a text result");
  show(cs_w_describe(cs_int(3), CS_STR("short"), CS_BYTES("\x07\x00\x09"), 20));
  /* A text that is a slice of a longer buffer has no NUL terminator: the
   * conversion's copy supplies one (C sees exactly "hello"). */
  show(cs_w_describe(cs_float(2.5), cs_str("hello world", 5), CS_BYTES(""), 21));
  long_text = cs_add(CS_STR("a text longer than the sixty-four byte stack "),
                     CS_STR("buffer goes through malloc"), 22);
  show(cs_w_describe(cs_float(0.125), long_text, CS_BYTES("A"), 22));
  PROTO_TRY(show(cs_w_describe(cs_float(1), CS_STR("nul\0inside"), CS_BYTES(""), 23)));
  PROTO_TRY(show(cs_w_describe(cs_float(1), cs_none(), CS_BYTES(""), 24)));
  PROTO_TRY(show(cs_w_describe(cs_float(1), CS_STR("x"), CS_STR("not bytes"), 25)));
  /* The result is a copy: the C function's static buffer is reused by the
   * next call, the first result is unchanged. */
  r = cs_w_describe(cs_int(1), CS_STR("first"), CS_BYTES(""), 26);
  (void)cs_w_describe(cs_int(2), CS_STR("second"), CS_BYTES(""), 27);
  show(r);

  puts("-- raising from C");
  show(cs_w_half(cs_int(10), 30));
  PROTO_TRY(show(cs_w_half(cs_int(7), 31)));

  puts("-- text results: invalid UTF-8 and NULL");
  PROTO_TRY(show(cs_w_broken(40)));
  show(cs_w_nothing(41));

  cs_frame_end(&f);
  return 0;
}
