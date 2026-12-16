/* buffer.c — prototype of SPEC §15.5 `buffer` (plan 11-01, AC-1).
 *
 * The cstar source this stands for:
 *
 *     b = buffer(16)                    # 16 zero bytes
 *     b.write_u32(0, 0xDEADBEEF)
 *     b.write_i16(4, -2)
 *     b.write_f64(8, 1.5)
 *     print(b.read_u32(0), b.read_i16(4), b.read_f64(8), b.read_u8(0))
 *     b.write_u32_be(0, 0x01020304)     # big-endian variant
 *     print(b[0], b[3], b.read_u32(0))  # b[i] is read_u8(i)
 *     fill(b, 7)                        # cfunc fill(buf: buffer, v: u8)
 *     ...
 *
 * Prototype storage: an ivec (the runtime's GC-registered, 64-byte-aligned,
 * zeroed, NON-MOVING block) of ceil(n/8) words stands in for the buffer
 * object Phase 14 adds as its own heap kind. What it proves: a pointer to the
 * payload stays valid across collections while the buffer is reachable, and
 * C can read and write it in place.
 */
#include "proto.h"

typedef struct proto_buf {
  cs_value store; /* the ivec: must stay rooted (it is in main's frame) */
  size_t len;     /* the buffer's byte length */
} proto_buf;

static proto_buf proto_buffer(cs_value n, int line) {
  proto_buf b;
  int64_t len = proto_arg_int(n, "buffer", "n", line);
  if (len < 0)
    cs_runtime_error_as("ValueError", line,
                        "buffer() size must not be negative, got %" PRId64, len);
  b.store = cs_builtin_ivec_fill(cs_int((len + 7) / 8), cs_int(0), line);
  b.len = (size_t)len;
  return b;
}

static uint8_t* proto_buf_ptr(const proto_buf* b) {
  return (uint8_t*)cs_ivec_data_of(b->store);
}

static void proto_buf_check(const proto_buf* b, int64_t off, size_t size,
                            const char* method, int line) {
  if (off < 0 || (uint64_t)off > b->len || b->len - (size_t)off < size)
    cs_runtime_error_as("IndexError", line,
                        "%s() offset %" PRId64 " out of range for a buffer of "
                        "length %zu",
                        method, off, b->len);
}

/* Typed access: memcpy (no alignment requirement), little-endian unless the
 * method name ends in _be. Hosts are little-endian (x86-64, SPEC §10). */
static uint64_t proto_load(const proto_buf* b, cs_value off, size_t size,
                           int be, const char* method, int line) {
  uint64_t v = 0;
  int64_t o = proto_arg_int(off, method, "offset", line);
  proto_buf_check(b, o, size, method, line);
  memcpy(&v, proto_buf_ptr(b) + o, size);
  if (be) v = __builtin_bswap64(v) >> (64 - 8 * size);
  return v;
}

static void proto_store(proto_buf* b, cs_value off, uint64_t v, size_t size,
                        int be, const char* method, int line) {
  int64_t o = proto_arg_int(off, method, "offset", line);
  proto_buf_check(b, o, size, method, line);
  if (be) v = __builtin_bswap64(v) >> (64 - 8 * size);
  memcpy(proto_buf_ptr(b) + o, &v, size);
}

/* Value checks for writes: the int must fit the type (no silent wrap). */
static uint64_t proto_wval(cs_value v, int64_t lo, int64_t hi, const char* ty,
                           const char* method, int line) {
  int64_t x = proto_arg_int(v, method, "value", line);
  if (x < lo || x > hi)
    cs_runtime_error_as("ValueError", line,
                        "%s() value %" PRId64 " out of range for %s", method,
                        x, ty);
  return (uint64_t)x;
}

#define READ_U(b, off, size, be, m, line) \
  cs_int((int64_t)proto_load(&(b), (off), (size), (be), (m), (line)))

static cs_value read_i16(proto_buf* b, cs_value off, int line) {
  return cs_int((int16_t)proto_load(b, off, 2, 0, "read_i16", line));
}
static cs_value read_i32(proto_buf* b, cs_value off, int line) {
  return cs_int((int32_t)proto_load(b, off, 4, 0, "read_i32", line));
}
static cs_value read_u64(proto_buf* b, cs_value off, int line) {
  uint64_t v = proto_load(b, off, 8, 0, "read_u64", line);
  if (v > (uint64_t)INT64_MAX)
    cs_runtime_error_as("ValueError", line,
                        "read_u64() value %" PRIu64 " does not fit in int", v);
  return cs_int((int64_t)v);
}
static cs_value read_f64(proto_buf* b, cs_value off, int line) {
  uint64_t v = proto_load(b, off, 8, 0, "read_f64", line);
  double d;
  memcpy(&d, &v, 8);
  return cs_float(d);
}
static cs_value read_f32(proto_buf* b, cs_value off, int line) {
  uint32_t v = (uint32_t)proto_load(b, off, 4, 0, "read_f32", line);
  float f;
  memcpy(&f, &v, 4);
  return cs_float((double)f);
}
static void write_f64(proto_buf* b, cs_value off, cs_value x, int line) {
  double d = proto_arg_float(x, "write_f64", "value", line);
  uint64_t v;
  memcpy(&v, &d, 8);
  proto_store(b, off, v, 8, 0, "write_f64", line);
}
static void write_f32(proto_buf* b, cs_value off, cs_value x, int line) {
  float f = (float)proto_arg_float(x, "write_f32", "value", line);
  uint32_t v;
  memcpy(&v, &f, 4);
  proto_store(b, off, v, 4, 0, "write_f32", line);
}

/* cfunc fill(buf: buffer, v: u8): the C body sees `uint8_t* buf` and
 * `size_t buf_len`, and writes in place. */
static void cs_cf_fill(uint8_t* buf, size_t buf_len, uint8_t v) {
  memset(buf, v, buf_len);
}

/* cfunc checksum(data: buffer) -> u32 */
static uint32_t cs_cf_checksum(uint8_t* data, size_t data_len) {
  uint32_t h = 2166136261u;
  for (size_t i = 0; i < data_len; i++) h = (h ^ data[i]) * 16777619u;
  return h;
}

int main(int argc, char** argv) {
  proto_buf b, big;
  cs_value tmp = cs_unset(), bytes_copy = cs_unset();
  cs_value* slots[4] = {&b.store, &big.store, &tmp, &bytes_copy};
  cs_frame f;
  uint8_t* before;
  b.store = big.store = cs_unset();
  cs_init(argc, argv, "buffer.cst", NULL, 0);
  cs_frame_begin(&f, slots, 4);

  puts("-- typed little-endian reads and writes");
  b = proto_buffer(cs_int(16), 10);
  proto_store(&b, cs_int(0), proto_wval(cs_int(0xDEADBEEF), 0, UINT32_MAX, "u32",
                                        "write_u32", 11), 4, 0, "write_u32", 11);
  proto_store(&b, cs_int(4), proto_wval(cs_int(-2), INT16_MIN, INT16_MAX, "i16",
                                        "write_i16", 12), 2, 0, "write_i16", 12);
  write_f64(&b, cs_int(8), cs_float(1.5), 13);
  proto_show(READ_U(b, cs_int(0), 4, 0, "read_u32", 14));
  proto_show(read_i16(&b, cs_int(4), 14));
  proto_show(READ_U(b, cs_int(4), 2, 0, "read_u16", 14));
  proto_show(read_f64(&b, cs_int(8), 14));
  proto_show(READ_U(b, cs_int(0), 1, 0, "read_u8", 14)); /* 0xEF: LE low byte */

  puts("-- big-endian variant and b[i]");
  proto_store(&b, cs_int(0), 0x01020304u, 4, 1, "write_u32_be", 20);
  proto_show(READ_U(b, cs_int(0), 1, 0, "read_u8", 21));
  proto_show(READ_U(b, cs_int(3), 1, 0, "read_u8", 21));
  proto_show(READ_U(b, cs_int(0), 4, 0, "read_u32", 21));
  proto_show(READ_U(b, cs_int(0), 4, 1, "read_u32_be", 21));
  write_f32(&b, cs_int(12), cs_float(0.1), 22);
  proto_show(read_f32(&b, cs_int(12), 22)); /* float rounding, shown exactly */
  proto_store(&b, cs_int(8), UINT64_MAX, 8, 0, "write_i64", 23);
  proto_show(cs_int((int64_t)proto_load(&b, cs_int(8), 8, 0, "read_i64", 23)));
  PROTO_TRY(proto_show(read_u64(&b, cs_int(8), 24)));

  puts("-- bounds and value errors");
  PROTO_TRY(proto_show(read_i32(&b, cs_int(14), 30)));
  PROTO_TRY(proto_show(read_i32(&b, cs_int(-1), 31)));
  PROTO_TRY(proto_show(READ_U(b, cs_int(16), 1, 0, "read_u8", 32)));
  proto_show(READ_U(b, cs_int(15), 1, 0, "read_u8", 33)); /* last byte: ok */
  PROTO_TRY(proto_wval(cs_int(300), 0, UINT8_MAX, "u8", "write_u8", 34));
  PROTO_TRY(proto_wval(cs_float(1.0), 0, UINT8_MAX, "u8", "write_u8", 35));
  PROTO_TRY(proto_buffer(cs_int(-1), 36));

  puts("-- C writes in place; the pointer survives collections");
  cs_cf_fill(proto_buf_ptr(&b), b.len, 7);
  proto_show(READ_U(b, cs_int(9), 1, 0, "read_u8", 40));
  before = proto_buf_ptr(&b);
  for (int i = 0; i < 2000; i++) /* garbage the collector must reclaim */
    tmp = cs_add(CS_STR("garbage "), cs_builtin_str(cs_int(i), 41), 41);
  tmp = cs_unset();
  printf("collected something: %s\n", cs_builtin_collect() > 0 ? "yes" : "no");
  printf("same pointer: %s\n", before == proto_buf_ptr(&b) ? "yes" : "no");
  printf("checksum: %u\n", cs_cf_checksum(proto_buf_ptr(&b), b.len));

  puts("-- a large buffer and bytes(b) as a copy");
  big = proto_buffer(cs_int(1 << 20), 50);
  cs_cf_fill(proto_buf_ptr(&big), big.len, 0xAB);
  proto_show(cs_int((int64_t)big.len));
  printf("last byte: %d\n", (int)proto_buf_ptr(&big)[big.len - 1]);
  {
    /* bytes(b): a fresh bytes value with the same contents, then independent */
    cs_value src = cs_bytes_of((const char*)proto_buf_ptr(&b), b.len);
    bytes_copy = cs_add(src, CS_BYTES(""), 53);
  }
  cs_cf_fill(proto_buf_ptr(&b), b.len, 0);
  printf("copy keeps old bytes: %s\n",
         (unsigned char)bytes_copy.as.s.p[9] == 7 ? "yes" : "no");

  cs_frame_end(&f);
  return 0;
}
