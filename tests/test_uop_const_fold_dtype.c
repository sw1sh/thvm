// test_uop_const_fold_dtype.c - CAST / BITCAST of a CONST keep the
// value the payload names.
//
// A float CONST payload holds an f64's 64 bits, or the f32 bits of the
// value truncated to a narrower dtype (tinygrad DType.const, dtype.py:79-84).  CAST(CONST)
// rebuilds the const at the destination dtype (symbolic.py:151-155)
// and BITCAST(CONST) reads the value's storage bits back at the
// destination width (fold_bitcast, symbolic.py:23-26; the cases mirror
// test/null/test_uop_symbolic.py test_bitcast_chain).  A graph rewrite that
// exposes a CONST under a CAST or BITCAST rebuilds the node through its
// constructor, which folds it.  Constructor and rewrite checks only:
// nothing dispatches.

#include "../src/thvm.c"
#include "test.h"

static u32 bits_of(f32 v) {
  u32 b;
  memcpy(&b, &v, sizeof b);
  return b;
}

// A CAST / BITCAST node built without the constructor's fold.
static Term raw_convert(u32 op, Term src, u32 dst_dtype) {
  u64 loc = heap_alloc(2);
  heap_set(loc + 0, src);
  heap_set(loc + 1, term_new(0, TAG_NUM, DT_INT32, dst_dtype));
  return term_new(0, TAG_UOP, op, loc);
}

// DETACH(x) -> x.
static Term rule_strip_detach(Term t, void *user) {
  (void)user;
  if (term_tag(t) != TAG_UOP || term_ext(t) != UOP_DETACH) {
    return 0;
  }
  return heap_read(term_val(t));
}

// Rewrites `op(DETACH(src))`: the source changes, so the rewriter rebuilds
// the node through its constructor.
static Term rebuilt_convert(u32 op, Term src, u32 dst_dtype) {
  static UOpGraphRewriteRule const rules[] = {{"strip-detach", rule_strip_detach}};
  return uop_graph_rewrite(raw_convert(op, uop_detach(src), dst_dtype), rules, 1, NULL);
}

int main(void) {
  thvm_init();

  Term f32_one  = uop_const(DT_FP32, bits_of(1.0f));
  Term bf16_one = uop_const(DT_BF16, bits_of(1.0f));
  Term f16_one  = uop_const(DT_FP16, bits_of(1.0f));
  // 1 + 2^-9: exact in f32 and f16, below half a bf16 ulp at 1.0.
  u32 near_one = bits_of(1.001953125f);

  TEST_BEGIN("const/narrow-float-payload-truncates-to-dtype");
  CHECK_EQ(uop_const(DT_BF16, near_one), bf16_one);
  CHECK(uop_const(DT_FP16, near_one) != f16_one);
  CHECK(uop_const(DT_FP32, near_one) != f32_one);
  CHECK_EQ(uop_const(DT_FP8E4M3, bits_of(1.03125f)),
           uop_const(DT_FP8E4M3, bits_of(1.0f)));

  TEST_BEGIN("cast-const/f32-to-bf16-keeps-value");
  CHECK_EQ(uop_cast(f32_one, DT_BF16), bf16_one);

  TEST_BEGIN("cast-const/f32-to-f64-keeps-value");
  CHECK_EQ(uop_cast(f32_one, DT_FP64), uop_const(DT_FP64, bits_of(1.0f)));

  TEST_BEGIN("cast-const/f16-to-bf16-keeps-value");
  CHECK_EQ(uop_cast(f16_one, DT_BF16), bf16_one);

  TEST_BEGIN("cast-const/round-trip-through-bf16-rounds");
  Term near = uop_const(DT_FP32, near_one);
  CHECK_EQ(uop_cast(uop_cast(near, DT_BF16), DT_FP32), f32_one);
  CHECK_EQ(uop_cast(uop_cast(near, DT_FP16), DT_FP32), near);

  TEST_BEGIN("bitcast-const/bf16-u16-round-trip");
  CHECK_EQ(uop_bitcast(bf16_one, DT_UINT16), uop_const(DT_UINT16, 16256));
  CHECK_EQ(uop_bitcast(uop_const(DT_UINT16, 16256), DT_BF16), bf16_one);

  TEST_BEGIN("bitcast-const/f16-u16-round-trip");
  CHECK_EQ(uop_bitcast(f16_one, DT_UINT16), uop_const(DT_UINT16, 15360));
  CHECK_EQ(uop_bitcast(uop_const(DT_UINT16, 15360), DT_FP16), f16_one);

  TEST_BEGIN("bitcast-const/f16-to-i16-sign-extends");
  Term f16_neg_one = uop_const(DT_FP16, bits_of(-1.0f));
  Term i16_bits    = uop_const(DT_INT16, (u32)(i32)-17408);
  CHECK_EQ(uop_bitcast(f16_neg_one, DT_INT16), i16_bits);
  CHECK_EQ(uop_bitcast(i16_bits, DT_FP16), f16_neg_one);
  CHECK_EQ(uop_bitcast(f16_neg_one, DT_UINT16), uop_const(DT_UINT16, 48128));

  TEST_BEGIN("bitcast-const/fp8-u8-round-trip");
  Term e4m3_one = uop_const(DT_FP8E4M3, bits_of(1.0f));
  Term e5m2_one = uop_const(DT_FP8E5M2, bits_of(1.0f));
  CHECK_EQ(uop_bitcast(e4m3_one, DT_UINT8), uop_const(DT_UINT8, 56));
  CHECK_EQ(uop_bitcast(uop_const(DT_UINT8, 56), DT_FP8E4M3), e4m3_one);
  CHECK_EQ(uop_bitcast(e5m2_one, DT_UINT8), uop_const(DT_UINT8, 60));
  CHECK_EQ(uop_bitcast(uop_const(DT_UINT8, 60), DT_FP8E5M2), e5m2_one);

  TEST_BEGIN("bitcast-const/f32-i32-unchanged");
  CHECK_EQ(uop_bitcast(f32_one, DT_INT32), uop_const(DT_INT32, 0x3F800000u));
  CHECK_EQ(uop_bitcast(uop_const(DT_INT32, 0x3F800000u), DT_FP32), f32_one);
  CHECK_EQ(uop_bitcast(uop_const(DT_FP32, bits_of(-2.0f)), DT_UINT32),
           uop_const(DT_UINT32, 0xC0000000u));

  TEST_BEGIN("bitcast-const/f64-i64-round-trip");
  Term f64_tenth = uop_const_of(DT_FP64, 0.1);
  CHECK_EQ(uop_bitcast(uop_const_of(DT_FP64, 1.0), DT_INT64), uop_const64(DT_INT64, 0x3FF0000000000000ULL));
  CHECK_EQ(uop_bitcast(f64_tenth, DT_UINT64), uop_const64(DT_UINT64, 0x3FB999999999999AULL));
  CHECK_EQ(uop_bitcast(uop_const64(DT_INT64, 0x3FB999999999999AULL), DT_FP64), f64_tenth);

  TEST_BEGIN("const/f64-keeps-64-bits");
  f64 v = 0;
  CHECK(uop_const_float(f64_tenth, &v) && v == 0.1);
  CHECK(uop_const_float(uop_const_of(DT_FP64, 1e300), &v) && v == 1e300);
  CHECK(uop_const_float(uop_const_of(DT_FP32, 0.1), &v) && v == (f64)0.1f);
  CHECK(!uop_const_float(uop_const_of(DT_INT64, 1), &v));
  CHECK_EQ(uop_const(DT_FP64, bits_of(0.5f)), uop_const_of(DT_FP64, 0.5));

  TEST_BEGIN("const/f64-with-a-zero-low-half-is-not-0");
  CHECK_EQ(uop_where(uop_const_of(DT_FP64, 1.0), f32_one, f16_one), f32_one);
  CHECK_EQ(uop_where(uop_const_of(DT_FP64, 0.0), f32_one, f16_one), f16_one);

  TEST_BEGIN("cast-const/f64-rounds-once");
  CHECK_EQ(uop_cast(f64_tenth, DT_FP32), uop_const(DT_FP32, bits_of(0.1f)));
  CHECK_EQ(uop_cast(uop_const(DT_FP32, bits_of(0.1f)), DT_FP64), uop_const_of(DT_FP64, (f64)0.1f));

  TEST_BEGIN("bitcast-const/int4-stays-a-node");
  Term i4    = uop_const(DT_INT4, (u32)(i32)-1);
  Term i4_bc = uop_bitcast(i4, DT_UINT4);
  CHECK_EQ(term_tag(i4_bc), TAG_UOP);
  CHECK_EQ(term_ext(i4_bc), UOP_BITCAST);
  CHECK_EQ(heap_read(term_val(i4_bc)), i4);

  TEST_BEGIN("rewrite/declined-bitcast-const-terminates");
  Term i4_out = rebuilt_convert(UOP_BITCAST, i4, DT_UINT4);
  CHECK_EQ(term_ext(i4_out), UOP_BITCAST);
  CHECK_EQ(heap_read(term_val(i4_out)), i4);

  TEST_BEGIN("rewrite/cast-node-over-const-folds");
  CHECK_EQ(rebuilt_convert(UOP_CAST, f32_one, DT_BF16), bf16_one);
  CHECK_EQ(rebuilt_convert(UOP_CAST, f32_one, DT_FP64), uop_const(DT_FP64, bits_of(1.0f)));

  TEST_BEGIN("rewrite/bitcast-node-over-const-folds");
  CHECK_EQ(rebuilt_convert(UOP_BITCAST, bf16_one, DT_UINT16), uop_const(DT_UINT16, 16256));

  thvm_free();
  TEST_REPORT();
}
