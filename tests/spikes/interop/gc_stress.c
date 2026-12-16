/* gc_stress.c — the GC rules for native calls (SPEC §15.7, plan 11-01).
 *
 * SPEC §15.7 says no collection runs while native code runs (C cannot call
 * back into cstar in 0.5). This prototype checks the stronger property the
 * rules rely on: even if a collection DID run in the middle of a native call,
 * the converted arguments would survive, because
 *   - the cs_value arguments sit in the caller's registered temp slots (gen.c
 *     roots every temporary until the statement ends), so a `bytes`/`buffer`
 *     pointer handed to C points into a block the collector marks;
 *   - a `text` argument reaches C as a malloc'd or stack copy the collector
 *     never sees.
 * The C body here forces a full collection, then allocates blocks of the
 * argument's exact size and kind with different contents: if the argument's
 * block had been swept, the block-parking allocator would hand it out again
 * and the comparison below would fail.
 *
 * A control run without the root shows that the same collection DOES reclaim
 * the argument's block, so the test can tell the difference.
 */
#include "proto.h"

static cs_value cs_g_garbage; /* a program global: registered as a root */

static int lost;
static int64_t freed_total;

/* What the C body of
 *     cfunc check(label: text, data: bytes, expect: text) -> int
 * does, plus a forced collection and block reuse in the middle. */
static int64_t cs_cf_check(const char* label, const uint8_t* data,
                           size_t data_len, const char* expect) {
  size_t i;
  freed_total += cs_builtin_collect();
  /* Reuse pressure: same-size bytes blocks filled with '#'. */
  for (i = 0; i < 64; i++) {
    cs_value junk = cs_add(cs_bytes_of("################################",
                                       data_len < 32 ? data_len : 32),
                           cs_bytes_of("################################",
                                       data_len < 32 ? 0 : data_len - 32),
                           0);
    (void)junk; /* unrooted: garbage at the next collection */
  }
  if (data_len != strlen(expect) || memcmp(data, expect, data_len) != 0 ||
      strncmp(label, "call ", 5) != 0) {
    lost++;
    return 0;
  }
  return 1;
}

static cs_value cs_w_check(cs_value label, cs_value data, cs_value expect,
                           int line) {
  proto_ctext tl, te;
  size_t dlen;
  const uint8_t* d;
  const char *cl, *ce;
  int64_t r;
  proto_check_text(label, "check", "label", line);
  d = proto_arg_bytes(data, &dlen, "check", "data", line);
  proto_check_text(expect, "check", "expect", line);
  cl = proto_copy_text(&tl, label, line);
  ce = proto_copy_text(&te, expect, line);
  r = cs_cf_check(cl, d, dlen, ce);
  proto_text_done(&tl);
  proto_text_done(&te);
  return cs_int(r);
}

int main(int argc, char** argv) {
  /* The caller's temp slots, as gen.c registers them for one statement:
   *     ok = ok + check("call " + str(i), encode(payload), payload) */
  cs_value t0 = cs_unset(), t1 = cs_unset(), t2 = cs_unset(), ok = cs_int(0);
#ifndef PROTO_UNROOTED
  cs_value* slots[4] = {&t0, &t1, &t2, &ok};
#else
  /* Mutation check (run.sh): the bytes argument is NOT registered, as if the
   * generator forgot to root it; the in-call collection must then lose it. */
  cs_value* slots[4] = {&t0, &t2, &ok, &ok};
#endif
  cs_value* roots[1] = {&cs_g_garbage};
  cs_frame f;
  int64_t i, before, after_rooted, after_unrooted;
  cs_init(argc, argv, "gc_stress.cst", roots, 1);
  cs_frame_begin(&f, slots, 4);

  for (i = 0; i < 2000; i++) {
    t0 = cs_add(CS_STR("call "), cs_builtin_str(cs_int(i), 10), 10);
    t2 = cs_add(CS_STR("payload number "), cs_builtin_str(cs_int(i * 7919), 10), 10);
    t1 = cs_add(cs_bytes_of(t2.as.s.p, t2.as.s.len), CS_BYTES(""), 10);
    ok = cs_add(ok, cs_w_check(t0, t1, t2, 10), 10);
    t0 = t1 = t2 = cs_unset(); /* statement end: temporaries cleared */
    cs_gc_maybe();             /* the next statement boundary's safe point */
  }
  printf("calls: 2000, arguments intact: %" PRId64 ", lost: %d\n", ok.as.i, lost);
  printf("blocks freed by the in-call collections: %s\n",
         freed_total > 2000 ? "many" : "too few");

  /* Control: the same bytes value, rooted vs. not, across one collection. */
  (void)cs_builtin_collect();
  t1 = cs_add(CS_BYTES("rooted payload"), CS_BYTES("!"), 20);
  before = cs_builtin_collect();
  after_rooted = before; /* t1 is rooted: it must not be counted */
  t1 = cs_unset();       /* drop the only reference */
  after_unrooted = cs_builtin_collect();
  printf("rooted block kept: %s; unrooted block reclaimed: %s\n",
         after_rooted == 0 ? "yes" : "no", after_unrooted == 1 ? "yes" : "no");

  cs_frame_end(&f);
  return lost == 0 ? 0 : 1;
}
