// test_uop_index_simplify.c - Phase B2: symbolic INDEX simplifier.
//
// Verifies the constructor-time folds in index_simplify.c fire on
// the canonical patterns movement-op index resolution emits, and
// don't fire on operands that aren't reducible.  Each block has both
// a "rule fires" and a "rule skips" case so a false positive (rule
// firing too aggressively) shows up as a regression on the skip
// assertion.

#include "../src/thvm.c"
#include "test.h"
#include <time.h>

// Structural hash of an index DAG over op, payload and children, never
// heap addresses, so a golden value holds across builds that allocate
// differently.  Memoised: the chains below share subterms heavily.
#define SHASH_SLOTS 8192
static Term shash_key[SHASH_SLOTS];
static u64  shash_val[SHASH_SLOTS];

static u64 shash_mix(u64 h, u64 v) { return (h ^ v) * 1099511628211ull; }

static u64 shash(Term t) {
  u32 h = (u32)(((u64)t * 0x9E3779B97F4A7C15ull) >> 51) & (SHASH_SLOTS - 1);
  for (u32 i = h; shash_key[i] != 0; i = (i + 1) & (SHASH_SLOTS - 1)) {
    if (shash_key[i] == t) {
      return shash_val[i];
    }
  }
  u64 v = shash_mix(1469598103934665603ull, term_tag(t));
  if (term_tag(t) == TAG_UOP) {
    u32 op  = term_ext(t);
    u64 loc = term_val(t);
    v = shash_mix(v, op);
    switch (op) {
      case UOP_CONST: v = shash_mix(v, term_val(heap_read(loc))); break;
      case UOP_RANGE:
        v = shash_mix(v, term_val(heap_read(loc)));
        v = shash_mix(v, term_val(heap_read(loc + 2)));
        break;
      case UOP_IADD: case UOP_ISUB: case UOP_IMUL: case UOP_IDIV:
      case UOP_IMOD: case UOP_ILT:  case UOP_IAND: case UOP_IOR:
      case UOP_IXOR: case UOP_ISHR:
        v = shash_mix(v, shash(heap_read(loc)));
        v = shash_mix(v, shash(heap_read(loc + 1)));
        break;
      case UOP_IWHERE:
        v = shash_mix(v, shash(heap_read(loc)));
        v = shash_mix(v, shash(heap_read(loc + 1)));
        v = shash_mix(v, shash(heap_read(loc + 2)));
        break;
      default: break;
    }
  }
  u32 i = h;
  while (shash_key[i] != 0) {
    i = (i + 1) & (SHASH_SLOTS - 1);
  }
  shash_key[i] = t;
  shash_val[i] = v;
  return v;
}

// Value of an index DAG with every RANGE leaf set to `x`, under the
// rendered C semantics: truncating `/` and `%`, arithmetic `>>`, 0/1
// compares.  An intermediate outside int32 (undefined behavior in the
// rendered `int` arithmetic), a zero divisor, or an op outside this set
// sets ieval_bad.
static int ieval_bad = 0;

static i64 ieval(Term t, i64 x) {
  if (term_tag(t) != TAG_UOP) {
    ieval_bad = 1;
    return 0;
  }
  u32 op  = term_ext(t);
  u64 loc = term_val(t);
  switch (op) {
    case UOP_CONST:  return (i64)(i32)term_val(heap_read(loc));
    case UOP_RANGE:  return x;
    case UOP_IWHERE: return ieval(heap_read(loc + (ieval(heap_read(loc), x) != 0 ? 1 : 2)), x);
    default:         break;
  }
  i64 a = ieval(heap_read(loc), x);
  i64 b = ieval(heap_read(loc + 1), x);
  i64 v = 0;
  switch (op) {
    case UOP_IADD: v = a + b;  break;
    case UOP_ISUB: v = a - b;  break;
    case UOP_IMUL: v = a * b;  break;
    case UOP_ISHR: v = a >> b; break;
    case UOP_ILT:  v = a < b;  break;
    case UOP_IAND: v = a & b;  break;
    case UOP_IOR:  v = a | b;  break;
    case UOP_IXOR: v = a ^ b;  break;
    case UOP_IDIV:
    case UOP_IMOD:
      if (b == 0) {
        ieval_bad = 1;
        return 0;
      }
      v = (op == UOP_IDIV) ? a / b : a % b;
      break;
    default:
      ieval_bad = 1;
      return 0;
  }
  if (v < INT32_MIN || v > INT32_MAX) {
    ieval_bad = 1;
  }
  return v;
}

// The points r in [lo, hi] where `p`, every RANGE set to r, differs from
// ref(r), the C value of the term before simplification.
static int ieval_mismatches(Term p, i64 (*ref)(i64), i64 lo, i64 hi) {
  int bad = 0;
  for (i64 r = lo; r <= hi; r++) {
    bad += ieval(p, r) != ref(r);
  }
  return bad;
}

// C values of the terms the "verified/" tests build, before simplification
// (docs/research/verified_simplifier.md lists the rules they pin).
static i64 ref_affine_div(i64 r)      { return (3 * (r - 64) + r % 3) / 3; }
static i64 ref_affine_mod(i64 r)      { return (3 * (r - 64) + r % 3) % 3; }
static i64 ref_deep_div_mul(i64 r)    { return (6 * (r - 64) + r % 3) / 3; }
static i64 ref_deep_div_frac(i64 r)   { return (3 * (r - 64) + r % 3) / 6; }
static i64 ref_deep_mod_mul(i64 r)    { return (6 * (r - 64) + r % 3) % 3; }
static i64 ref_deep_mod_frac(i64 r)   { return (3 * (r - 64) + r % 3) % 6; }
static i64 ref_ilt_add_const(i64 r)   { return (-1073741824 + (r ^ 536870911)) < 1610612736; }
static i64 ref_ilt_sub_const(i64 r)   { return ((r ^ 536870911) - 1073741824) < 1073741829; }
static i64 ref_div_add_div(i64 r)     { return ((r + 2147483640) / 2 + 4) / 3; }
static i64 ref_nested_mod(i64 r)      { return (r % 8 + (r + 3) % 16) % 4; }
static i64 ref_where_and(i64 r)       { return (r & 1) ? ((r & 2) ? r + 10 : 0) : 0; }
static i64 ref_add_const_fold(i64 r)  { return (r * -268435456 + 1073741824) + 1073741824; }
static i64 ref_distribute(i64 r)      { return 3 * (r + 5); }
static i64 ref_distribute_int32(i64 r) { return (r - 1073741820) * 2; }
static i64 ref_splitmod(i64 r)        { return (r + 13) % 4; }
static i64 ref_splitmod_negative(i64 r) { return (-r + 13) % 4; }
static i64 ref_gcddiv_negative(i64 r) { return (-6 * r + 4) / 10; }
static i64 ref_gcddiv_rem(i64 r)      { return (6 * r + 25) / 10; }
static i64 ref_gcddiv_rem_negative(i64 r) { return (-6 * r + 25) / 10; }
static i64 ref_comb3_any(i64 r)       { return r + (r + r * 2); }
static i64 ref_constend_any(i64 r)    { return (r + (r + 1)) + 1; }
static i64 ref_factorrem(i64 r)       { return (3 * r) / 2; }
static i64 ref_addcc_left(i64 r)      { return 2 + (r + 1); }
static i64 ref_factorrem_sum(i64 r)   { return (5 * r + (r % 3) * 2 + 7) / 3; }
static i64 ref_factorrem_negative(i64 r) { return ((r % 5) * 4 - r) / 3; }

// 1 iff the certificate recorded a step by `rule`.
static int cert_has(char const *rule) {
  for (u32 i = 0; i < uop_cert_len; i++) {
    if (strcmp(uop_cert_steps[i].rule, rule) == 0) return 1;
  }
  return 0;
}

int main(void) {
  // THVM_NO_FAST_IDIV=0 keeps the rewrite on, as tinygrad's DISABLE_FAST_IDIV=0
  // does; the rule reads the knob once, on its first call below.
  setenv("THVM_NO_FAST_IDIV", "0", 1);
  thvm_init();

  Term r = uop_range(0, KAX_LOOP, 8);
  Term r2 = uop_range(1, KAX_LOOP, 100);
  Term zero = uop_const(DT_INT32, 0);
  Term one  = uop_const(DT_INT32, 1);
  Term two  = uop_const(DT_INT32, 2);
  Term ten  = uop_const(DT_INT32, 10);

  // === IADD ===
  TEST_BEGIN("simplify/iadd-zero-identity");
  CHECK_EQ(uop_int_binary(UOP_IADD, r, zero), r);
  CHECK_EQ(uop_int_binary(UOP_IADD, zero, r), r);

  TEST_BEGIN("simplify/iadd-const-fold");
  Term sum = uop_int_binary(UOP_IADD, ten, two);
  CHECK_EQ(term_ext(sum), UOP_CONST);
  i64 sv;
  CHECK(term_tag(heap_read(term_val(sum))) == TAG_NUM);
  sv = (i64)(i32)term_val(heap_read(term_val(sum)));
  CHECK_EQ(sv, 12);

  TEST_BEGIN("simplify/iadd-skips-non-zero-non-const");
  Term s2 = uop_int_binary(UOP_IADD, r, two);
  CHECK_EQ(term_ext(s2), UOP_IADD);  // not folded

  // === ISUB ===
  TEST_BEGIN("simplify/isub-zero-identity");
  CHECK_EQ(uop_int_binary(UOP_ISUB, r, zero), r);

  TEST_BEGIN("simplify/isub-self-cancel");
  CHECK_EQ(uop_int_binary(UOP_ISUB, r, r), zero);

  TEST_BEGIN("simplify/isub-const-fold");
  Term sub = uop_int_binary(UOP_ISUB, ten, two);
  CHECK_EQ(term_ext(sub), UOP_CONST);

  // === IMUL ===
  TEST_BEGIN("simplify/imul-zero-annihilator");
  CHECK_EQ(uop_int_binary(UOP_IMUL, r, zero), zero);
  CHECK_EQ(uop_int_binary(UOP_IMUL, zero, r), zero);

  TEST_BEGIN("simplify/imul-one-identity");
  CHECK_EQ(uop_int_binary(UOP_IMUL, r, one), r);
  CHECK_EQ(uop_int_binary(UOP_IMUL, one, r), r);

  TEST_BEGIN("simplify/imul-const-fold");
  Term mul = uop_int_binary(UOP_IMUL, ten, two);
  CHECK_EQ(term_ext(mul), UOP_CONST);

  TEST_BEGIN("simplify/imul-skips-rangexvar");
  Term m2 = uop_int_binary(UOP_IMUL, r, two);
  CHECK_EQ(term_ext(m2), UOP_IMUL);

  // === IDIV ===
  TEST_BEGIN("simplify/idiv-by-one-identity");
  CHECK_EQ(uop_int_binary(UOP_IDIV, r, one), r);

  TEST_BEGIN("simplify/idiv-zero-numerator");
  CHECK_EQ(uop_int_binary(UOP_IDIV, zero, r2), zero);

  TEST_BEGIN("simplify/idiv-const-fold");
  Term div = uop_int_binary(UOP_IDIV, ten, two);
  CHECK_EQ(term_ext(div), UOP_CONST);

  // === IMOD ===
  TEST_BEGIN("simplify/imod-by-one-zero");
  CHECK_EQ(uop_int_binary(UOP_IMOD, r, one), zero);

  TEST_BEGIN("simplify/imod-range-bound-aware");
  // r has extent 8; r % 10 = r (range never reaches 10).
  CHECK_EQ(uop_int_binary(UOP_IMOD, r, ten), r);
  // r has extent 8; r % 8 = r (boundary case: extent <= mod operand).
  Term eight = uop_const(DT_INT32, 8);
  CHECK_EQ(uop_int_binary(UOP_IMOD, r, eight), r);

  TEST_BEGIN("simplify/imod-skips-when-extent-too-large");
  // r2 has extent 100; r2 % 8 stays as IMOD (extent > 8).
  Term mod_big = uop_int_binary(UOP_IMOD, r2, eight);
  CHECK_EQ(term_ext(mod_big), UOP_IMOD);

  // === ILT ===
  TEST_BEGIN("simplify/ilt-self-false");
  CHECK_EQ(uop_int_binary(UOP_ILT, r, r), zero);

  TEST_BEGIN("simplify/ilt-range-bound-aware");
  // r has extent 8; r < 10 is always true.
  CHECK_EQ(uop_int_binary(UOP_ILT, r, ten), one);

  TEST_BEGIN("simplify/ilt-const-fold");
  Term lt = uop_int_binary(UOP_ILT, two, ten);
  CHECK_EQ(term_ext(lt), UOP_CONST);

  TEST_BEGIN("simplify/ilt-skips-when-cond-not-bound");
  // r2 has extent 100; r2 < 50 is not statically true.
  Term fifty = uop_const(DT_INT32, 50);
  Term lt2 = uop_int_binary(UOP_ILT, r2, fifty);
  CHECK_EQ(term_ext(lt2), UOP_ILT);

  // === IAND ===
  TEST_BEGIN("simplify/iand-zero-annihilator");
  CHECK_EQ(uop_int_binary(UOP_IAND, r, zero), zero);
  CHECK_EQ(uop_int_binary(UOP_IAND, zero, r), zero);

  TEST_BEGIN("simplify/iand-one-identity");
  // x & 1 -> x only on a 0/1 x (tinygrad uop/symbolic.py:127, bool x); r spans [0,7].
  CHECK_EQ(uop_int_binary(UOP_IAND, lt2, one), lt2);
  CHECK_EQ(uop_int_binary(UOP_IAND, one, lt2), lt2);
  CHECK_EQ(term_ext(uop_int_binary(UOP_IAND, r, one)), UOP_IAND);

  TEST_BEGIN("simplify/iand-self-idempotent");
  CHECK_EQ(uop_int_binary(UOP_IAND, r, r), r);

  // === IWHERE ===
  TEST_BEGIN("simplify/iwhere-true-cond");
  CHECK_EQ(uop_iwhere(one, r, r2), r);

  TEST_BEGIN("simplify/iwhere-false-cond");
  CHECK_EQ(uop_iwhere(zero, r, r2), r2);

  TEST_BEGIN("simplify/iwhere-equal-branches");
  CHECK_EQ(uop_iwhere(r, r2, r2), r2);

  TEST_BEGIN("simplify/iwhere-skips-symbolic-cond");
  Term cond = uop_int_binary(UOP_ILT, r, r2);
  Term w = uop_iwhere(cond, r, r2);
  CHECK_EQ(term_ext(w), UOP_IWHERE);

  // === divandmod identity folds: (c*x + y) // c -> x ; (c*x + y) % c -> y ===
  TEST_BEGIN("simplify/divmod-affine-c-mul-x-divides-back-to-x");
  // c=3, x=r2 (extent 100), y=0: (3*r2)/3 -> r2.
  Term three = uop_const(DT_INT32, 3);
  Term mul3 = uop_int_binary(UOP_IMUL, r2, three);
  CHECK_EQ(uop_int_binary(UOP_IDIV, mul3, three), r2);

  TEST_BEGIN("simplify/divmod-affine-c-mul-x-mod-c-zero");
  // (3*r2) % 3 -> 0.
  Term mod3 = uop_int_binary(UOP_IMOD, mul3, three);
  CHECK_EQ(term_ext(mod3), UOP_CONST);

  TEST_BEGIN("simplify/divmod-affine-c-mul-x-plus-y-div-c-distributes");
  // (3*r2 + r) / 3.  r.extent (8) > 3, so the shallow `(c*x+y)/c -> x`
  // fold can't fire (y not provably < c).  The generalised div-of-affine
  // rule (d | c, m=1) still applies: (3*r2 + r)/3 -> r2 + r/3.
  Term mix = uop_int_binary(UOP_IADD, mul3, r);
  Term div_distr = uop_int_binary(UOP_IDIV, mix, three);
  CHECK_EQ(term_ext(div_distr), UOP_IADD);
  CHECK_EQ(heap_read(term_val(div_distr) + 0), r2);
  Term div_distr_rhs = heap_read(term_val(div_distr) + 1);
  CHECK_EQ(term_ext(div_distr_rhs), UOP_IDIV);
  CHECK_EQ(heap_read(term_val(div_distr_rhs) + 0), r);

  TEST_BEGIN("simplify/divmod-affine-c-mul-x-plus-y-divides-when-y-in-range");
  // (3*r2 + ya) / 3 -> r2 when ya in [0, 3).  Use a RANGE with extent 3.
  Term ya = uop_range(99, KAX_LOOP, 3);
  Term mix3 = uop_int_binary(UOP_IADD, mul3, ya);
  CHECK_EQ(uop_int_binary(UOP_IDIV, mix3, three), r2);
  // (3*r2 + ya) % 3 -> ya.
  CHECK_EQ(uop_int_binary(UOP_IMOD, mix3, three), ya);

  // === Affine normalization (B2 rest) ===
  TEST_BEGIN("simplify/affine-c1x-plus-c2x-collapses");
  // (3*r) + (5*r) -> 8*r
  Term r3 = uop_int_binary(UOP_IMUL, r, three);
  Term five = uop_const(DT_INT32, 5);
  Term r5 = uop_int_binary(UOP_IMUL, r, five);
  Term sum_collapsed = uop_int_binary(UOP_IADD, r3, r5);
  CHECK_EQ(term_ext(sum_collapsed), UOP_IMUL);
  CHECK_EQ(heap_read(term_val(sum_collapsed) + 0), r);

  TEST_BEGIN("simplify/affine-x-plus-cx-collapses");
  // r + (3*r) -> 4*r
  Term plus_self = uop_int_binary(UOP_IADD, r, r3);
  CHECK_EQ(term_ext(plus_self), UOP_IMUL);
  CHECK_EQ(heap_read(term_val(plus_self) + 0), r);
  Term coef = heap_read(term_val(plus_self) + 1);
  CHECK_EQ(term_ext(coef), UOP_CONST);

  TEST_BEGIN("simplify/affine-cx-plus-x-collapses-also");
  // (3*r) + r -> 4*r
  Term plus_self_rev = uop_int_binary(UOP_IADD, r3, r);
  CHECK_EQ(term_ext(plus_self_rev), UOP_IMUL);
  CHECK_EQ(heap_read(term_val(plus_self_rev) + 0), r);

  TEST_BEGIN("simplify/affine-skips-different-vars");
  // (3*r) + (5*r2) doesn't collapse; r != r2.
  Term r2_5 = uop_int_binary(UOP_IMUL, r2, five);
  Term mixed = uop_int_binary(UOP_IADD, r3, r2_5);
  CHECK_EQ(term_ext(mixed), UOP_IADD);

  TEST_BEGIN("simplify/divmod-recombination-collapses");
  // (r2 // 7) * 7 + (r2 % 7) -> r2.
  Term seven = uop_const(DT_INT32, 7);
  Term div7  = uop_int_binary(UOP_IDIV, r2, seven);
  Term div7_mul7 = uop_int_binary(UOP_IMUL, div7, seven);
  Term mod7  = uop_int_binary(UOP_IMOD, r2, seven);
  Term recombined = uop_int_binary(UOP_IADD, div7_mul7, mod7);
  CHECK_EQ(recombined, r2);

  TEST_BEGIN("simplify/divmod-recombination-skips-different-divisors");
  // (r2 // 7) * 7 + (r2 % 11) doesn't collapse; divisors differ.
  Term eleven = uop_const(DT_INT32, 11);
  Term mod11 = uop_int_binary(UOP_IMOD, r2, eleven);
  Term not_recombined = uop_int_binary(UOP_IADD, div7_mul7, mod11);
  CHECK_EQ(term_ext(not_recombined), UOP_IADD);

  TEST_BEGIN("simplify/idiv-gcd-aware-c-mul-x-div-c-times-y");
  // (3 * r2) // 6 -> r2 // 2 (gcd factors out the common 3).
  Term r2_times_3 = uop_int_binary(UOP_IMUL, r2, three);
  Term six = uop_const(DT_INT32, 6);
  Term gcd_div = uop_int_binary(UOP_IDIV, r2_times_3, six);
  CHECK_EQ(term_ext(gcd_div), UOP_IDIV);
  CHECK_EQ(heap_read(term_val(gcd_div) + 0), r2);
  Term gcd_div_b = heap_read(term_val(gcd_div) + 1);
  CHECK_EQ(term_ext(gcd_div_b), UOP_CONST);

  TEST_BEGIN("simplify/idiv-gcd-aware-skips-non-divisible");
  // (3 * r2) // 7 doesn't simplify (7 % 3 != 0).
  Term seven_b = uop_const(DT_INT32, 7);
  Term not_gcd = uop_int_binary(UOP_IDIV, r2_times_3, seven_b);
  CHECK_EQ(term_ext(not_gcd), UOP_IDIV);
  // Should NOT have rewritten the LHS (no fold should fire).
  CHECK_EQ(heap_read(term_val(not_gcd) + 0), r2_times_3);

  TEST_BEGIN("simplify/iadd-of-iadd-collapses-consts");
  // (r2 + 3) + 5 -> r2 + 8.
  Term r2_plus_3 = uop_int_binary(UOP_IADD, r2, three);
  Term r2_plus_8 = uop_int_binary(UOP_IADD, r2_plus_3, five);
  CHECK_EQ(term_ext(r2_plus_8), UOP_IADD);
  CHECK_EQ(heap_read(term_val(r2_plus_8) + 0), r2);
  Term plus_const = heap_read(term_val(r2_plus_8) + 1);
  CHECK_EQ(term_ext(plus_const), UOP_CONST);

  TEST_BEGIN("simplify/iadd-of-isub-collapses");
  // (r2 - 3) + 8 -> r2 + 5.
  Term ate = uop_const(DT_INT32, 8);
  Term r2_minus_3 = uop_int_binary(UOP_ISUB, r2, three);
  Term net5 = uop_int_binary(UOP_IADD, r2_minus_3, ate);
  CHECK_EQ(term_ext(net5), UOP_IADD);
  CHECK_EQ(heap_read(term_val(net5) + 0), r2);

  TEST_BEGIN("simplify/imul-of-imul-collapses-consts");
  // (r2 * 3) * 5 -> r2 * 15.
  Term r2_times_15 = uop_int_binary(UOP_IMUL, r2_times_3, five);
  CHECK_EQ(term_ext(r2_times_15), UOP_IMUL);
  CHECK_EQ(heap_read(term_val(r2_times_15) + 0), r2);
  Term mul_const = heap_read(term_val(r2_times_15) + 1);
  CHECK_EQ(term_ext(mul_const), UOP_CONST);

  TEST_BEGIN("simplify/isub-of-iadd-collapses");
  // (r2 + 8) - 3 -> r2 + 5.
  Term r2_plus_8b = uop_int_binary(UOP_IADD, r2, ate);
  Term sub_iadd = uop_int_binary(UOP_ISUB, r2_plus_8b, three);
  CHECK_EQ(term_ext(sub_iadd), UOP_IADD);
  CHECK_EQ(heap_read(term_val(sub_iadd) + 0), r2);

  TEST_BEGIN("simplify/isub-of-isub-collapses");
  // (r2 - 3) - 5 -> r2 - 8.
  Term r2_minus_3_b = uop_int_binary(UOP_ISUB, r2, three);
  Term sub_isub = uop_int_binary(UOP_ISUB, r2_minus_3_b, five);
  CHECK_EQ(term_ext(sub_isub), UOP_ISUB);
  CHECK_EQ(heap_read(term_val(sub_isub) + 0), r2);

  TEST_BEGIN("simplify/nested-div-mod");
  // (r2 % 6) // 2 -> (r2 // 2) % 3.  6 = 2*3, c=2, k=3.
  Term six_b = uop_const(DT_INT32, 6);
  Term mod_6 = uop_int_binary(UOP_IMOD, r2, six_b);
  Term div_2 = uop_int_binary(UOP_IDIV, mod_6, two);
  CHECK_EQ(term_ext(div_2), UOP_IMOD);
  // Right operand is k = 3.
  Term mod_const = heap_read(term_val(div_2) + 1);
  CHECK_EQ(term_ext(mod_const), UOP_CONST);

  TEST_BEGIN("simplify/nested-div-mod-skips-non-multiple");
  // (r2 % 7) // 2 doesn't simplify (7 not divisible by 2).
  Term seven_c = uop_const(DT_INT32, 7);
  Term mod_7 = uop_int_binary(UOP_IMOD, r2, seven_c);
  Term div_2_b = uop_int_binary(UOP_IDIV, mod_7, two);
  CHECK_EQ(term_ext(div_2_b), UOP_IDIV);  // not folded

  TEST_BEGIN("simplify/nested-idiv-collapses");
  // (r2 // 6) // 2 -> r2 // 12 (6*2).  r2 is RANGE so non-negative.
  Term r2_div6 = uop_int_binary(UOP_IDIV, r2, six_b);
  Term nested_div = uop_int_binary(UOP_IDIV, r2_div6, two);
  CHECK_EQ(term_ext(nested_div), UOP_IDIV);
  CHECK_EQ(heap_read(term_val(nested_div) + 0), r2);
  Term nested_div_den = heap_read(term_val(nested_div) + 1);
  CHECK_EQ(term_ext(nested_div_den), UOP_CONST);
  i64 nd_den;
  CHECK(uop_iconst_value(nested_div_den, &nd_den));
  CHECK_EQ(nd_den, 12);

  TEST_BEGIN("simplify/nested-idiv-skips-non-const-inner-divisor");
  // (r2 // r) // 2 -- inner divisor not a const -> no collapse.
  Term div_var_den = uop_int_binary(UOP_IDIV, r2, r);
  Term nested_div_skip = uop_int_binary(UOP_IDIV, div_var_den, two);
  CHECK_EQ(term_ext(nested_div_skip), UOP_IDIV);
  CHECK_EQ(heap_read(term_val(nested_div_skip) + 0), div_var_den);

  TEST_BEGIN("simplify/nested-mod-mod");
  // (r2 % 6) % 2 -> r2 % 2 (since 2 | 6).
  Term mod6_b = uop_int_binary(UOP_IMOD, r2, six_b);
  Term mod_2 = uop_int_binary(UOP_IMOD, mod6_b, two);
  CHECK_EQ(term_ext(mod_2), UOP_IMOD);
  CHECK_EQ(heap_read(term_val(mod_2) + 0), r2);
  Term mod_2_const = heap_read(term_val(mod_2) + 1);
  CHECK_EQ(term_ext(mod_2_const), UOP_CONST);

  TEST_BEGIN("simplify/nested-mod-mod-skips-non-multiple");
  // (r2 % 7) % 2 doesn't simplify.
  Term mod_7_2 = uop_int_binary(UOP_IMOD, mod_7, two);
  CHECK_EQ(term_ext(mod_7_2), UOP_IMOD);
  // Make sure it's the OUTER mod, not folded into r2.
  CHECK_EQ(heap_read(term_val(mod_7_2) + 0), mod_7);

  TEST_BEGIN("simplify/add-div-split");
  // (r + 8) // 3 -> (r + 2) // 3 + 2 (since 8 = 2*3 + 2, and r >= 0).
  // r is RANGE so non-negative.  c=8, d=3, c/d=2, c%d=2.
  Term split = uop_int_binary(UOP_IDIV,
                  uop_int_binary(UOP_IADD, r, uop_const(DT_INT32, 8)),
                  uop_const(DT_INT32, 3));
  // Expected outer shape: IADD(IDIV(...), 2).
  CHECK_EQ(term_ext(split), UOP_IADD);
  Term split_lhs = heap_read(term_val(split) + 0);
  Term split_rhs = heap_read(term_val(split) + 1);
  CHECK_EQ(term_ext(split_lhs), UOP_IDIV);
  CHECK_EQ(term_ext(split_rhs), UOP_CONST);

  TEST_BEGIN("simplify/add-div-split-skips-c-less-than-d");
  // (r + 2) // 3 -- c < d, doesn't split.
  Term no_split = uop_int_binary(UOP_IDIV,
                     uop_int_binary(UOP_IADD, r, two),
                     uop_const(DT_INT32, 3));
  CHECK_EQ(term_ext(no_split), UOP_IDIV);  // unchanged

  TEST_BEGIN("simplify/divmod-affine-roundtrip-end-to-end");
  // Resolve a 1D->1D identity-via-flat reshape: ndim=2, dims=[2,3].
  // resolve builds: flat = i0*3 + i1; in_iters[0] = flat / 3,
  // in_iters[1] = flat % 3 (for the 2-axis output side; 1-axis input
  // bottom).  We test the fold path directly here: with i0 ext>=, i1 ext=3,
  // (i0*3 + i1) / 3 -> i0 and (i0*3 + i1) % 3 -> i1.
  Term i0 = uop_range(200, KAX_LOOP, 2);
  Term i1 = uop_range(201, KAX_LOOP, 3);
  Term reshape_flat = uop_int_binary(UOP_IADD,
                       uop_int_binary(UOP_IMUL, i0, three), i1);
  CHECK_EQ(uop_int_binary(UOP_IDIV, reshape_flat, three), i0);
  CHECK_EQ(uop_int_binary(UOP_IMOD, reshape_flat, three), i1);

  // === Composition: PAD-style mask collapses to true ===
  TEST_BEGIN("simplify/pad-style-mask-folds-when-iter-fully-in-bounds");
  // (r < 10) & (1 - (r < 0)).  r has extent 8.  (r < 10) -> 1, (r < 0) -> 0,
  // 1 - 0 -> 1, 1 & 1 -> 1.
  Term lt_hi = uop_int_binary(UOP_ILT, r, ten);
  CHECK_EQ(lt_hi, one);
  Term lt_lo = uop_int_binary(UOP_ILT, r, zero);
  CHECK_EQ(lt_lo, zero);
  Term ge_lo = uop_int_binary(UOP_ISUB, one, lt_lo);
  CHECK_EQ(ge_lo, one);
  Term axis_ok = uop_int_binary(UOP_IAND, lt_hi, ge_lo);
  CHECK_EQ(axis_ok, one);
  // IWHERE(1, load, INVALID) -> load.
  Term load = uop_const(DT_INT32, 42);
  Term guarded = uop_iwhere(axis_ok, load, uop_invalid());
  CHECK_EQ(guarded, load);

  // === uop_int_bounds: conservative [lo, hi] interval inference =========
  // The primitive is NOT wired into any rule; these tests pin its exact
  // contract on the canonical shapes a later increment will consume.
  {
    i64 blo, bhi;

    TEST_BEGIN("bounds/const");
    Term c7 = uop_const(DT_INT32, 7);
    CHECK_EQ(uop_int_bounds(c7, &blo, &bhi), 1);
    CHECK_EQ(blo, 7);
    CHECK_EQ(bhi, 7);

    TEST_BEGIN("bounds/negative-const");
    Term cneg = uop_const(DT_INT32, (u32)(i32)-5);
    CHECK_EQ(uop_int_bounds(cneg, &blo, &bhi), 1);
    CHECK_EQ(blo, -5);
    CHECK_EQ(bhi, -5);

    TEST_BEGIN("bounds/range");
    // r0 has extent 4 -> iter in [0, 3].
    Term r0 = uop_range(300, KAX_LOOP, 4);
    CHECK_EQ(uop_int_bounds(r0, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 3);

    TEST_BEGIN("bounds/add");
    // r0 in [0,3], r1 in [0,9] -> sum in [0, 12].
    Term r1 = uop_range(301, KAX_LOOP, 10);
    Term add01 = uop_int_binary(UOP_IADD, r0, r1);
    CHECK_EQ(uop_int_bounds(add01, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 12);

    TEST_BEGIN("bounds/sub");
    // r0 in [0,3], r1 in [0,9] -> r0 - r1 in [0-9, 3-0] = [-9, 3].
    Term sub01 = uop_int_binary(UOP_ISUB, r0, r1);
    CHECK_EQ(uop_int_bounds(sub01, &blo, &bhi), 1);
    CHECK_EQ(blo, -9);
    CHECK_EQ(bhi, 3);

    TEST_BEGIN("bounds/mul-positive-const");
    // 10 * r0, r0 in [0,3] -> [0, 30].
    Term mul10 = uop_int_binary(UOP_IMUL, r0, uop_const(DT_INT32, 10));
    CHECK_EQ(uop_int_bounds(mul10, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 30);

    TEST_BEGIN("bounds/mul-negative-const-swaps");
    // (-3) * r0, r0 in [0,3] -> [-9, 0] (endpoints swap for c < 0).
    Term mulneg = uop_int_binary(UOP_IMUL, r0, uop_const(DT_INT32, (u32)(i32)-3));
    CHECK_EQ(uop_int_bounds(mulneg, &blo, &bhi), 1);
    CHECK_EQ(blo, -9);
    CHECK_EQ(bhi, 0);

    TEST_BEGIN("bounds/mul-two-vars-corners");
    // (r0 - 2) * (r1 - 4): a in [-2, 1], b in [-4, 5].
    // corners: -2*-4=8, -2*5=-10, 1*-4=-4, 1*5=5 -> [-10, 8].
    Term a_off = uop_int_binary(UOP_ISUB, r0, uop_const(DT_INT32, 2));
    Term b_off = uop_int_binary(UOP_ISUB, r1, uop_const(DT_INT32, 4));
    Term mul_vv = uop_int_binary(UOP_IMUL, a_off, b_off);
    CHECK_EQ(uop_int_bounds(mul_vv, &blo, &bhi), 1);
    CHECK_EQ(blo, -10);
    CHECK_EQ(bhi, 8);

    TEST_BEGIN("bounds/idiv-positive-const");
    // r1 in [0,9], r1 / 3 -> [0, 3].
    Term div3 = uop_int_binary(UOP_IDIV, r1, uop_const(DT_INT32, 3));
    CHECK_EQ(uop_int_bounds(div3, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 3);

    TEST_BEGIN("bounds/idiv-possibly-negative-numerator-unknown");
    // (r0 - 5) / 3: the numerator can be negative (r0 < 5), where thvm's
    // C-truncated `/` disagrees with floor, so a bound would be unsound.
    // The estimator returns 0 (unknown) for a possibly-negative IDIV
    // numerator (index exprs are non-negative; this only loses synthetic
    // negatives).
    Term neg_num = uop_int_binary(UOP_ISUB, r0, uop_const(DT_INT32, 5));
    Term div_neg = uop_int_binary(UOP_IDIV, neg_num, uop_const(DT_INT32, 3));
    CHECK_EQ(uop_int_bounds(div_neg, &blo, &bhi), 0);

    TEST_BEGIN("bounds/imod-conservative");
    // r1 in [0,9], r1 % 4: numerator can exceed 4 (9 >= 4), so the safe
    // conservative bound [0, c-1] = [0, 3] applies.
    Term mod4 = uop_int_binary(UOP_IMOD, r1, uop_const(DT_INT32, 4));
    CHECK_EQ(uop_int_bounds(mod4, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 3);

    TEST_BEGIN("bounds/imod-tightened-when-numerator-below-modulus");
    // r0 in [0,3], r0 % 5: numerator provably < 5, so x % 5 == x and the
    // bound tightens to [0, 3].
    Term mod5 = uop_int_binary(UOP_IMOD, r0, uop_const(DT_INT32, 5));
    CHECK_EQ(uop_int_bounds(mod5, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 3);

    TEST_BEGIN("bounds/where-union");
    // select(cond, r0, r1+100): branches [0,3] and [100,109] -> [0, 109].
    Term r1_100 = uop_int_binary(UOP_IADD, r1, uop_const(DT_INT32, 100));
    Term cmp = uop_int_binary(UOP_ILT, r0, r1);
    Term sel = uop_iwhere(cmp, r0, r1_100);
    CHECK_EQ(uop_int_bounds(sel, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 109);

    TEST_BEGIN("bounds/where-invalid-branch-skipped");
    // select(cond, r1, INVALID): the INVALID else-branch is a masking
    // sentinel; the bound is just the live branch r1 -> [0, 9].
    Term sel_inv = uop_iwhere(cmp, r1, uop_invalid());
    CHECK_EQ(uop_int_bounds(sel_inv, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 9);

    TEST_BEGIN("bounds/cmplt-boolean");
    // r0 < r1 -> boolean [0, 1].
    CHECK_EQ(uop_int_bounds(cmp, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 1);

    TEST_BEGIN("bounds/iand-boolean");
    // (r0 < r1) & (r1 < r0) -> both boolean -> [0, 1].
    Term cmp2 = uop_int_binary(UOP_ILT, r1, r0);
    Term and_bb = uop_int_binary(UOP_IAND, cmp, cmp2);
    CHECK_EQ(uop_int_bounds(and_bb, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 1);

    TEST_BEGIN("bounds/nested-pack-r0x10-plus-r1");
    // (r0*10 + r1), r0 in [0,3], r1 in [0,9] -> [0, 39].
    Term packed = uop_int_binary(UOP_IADD,
                    uop_int_binary(UOP_IMUL, r0, uop_const(DT_INT32, 10)), r1);
    CHECK_EQ(uop_int_bounds(packed, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 39);

    TEST_BEGIN("bounds/nested-pack-div11");
    // (r0*10 + r1) / 11, numerator in [0, 39] -> [0, 3].
    Term packed_div = uop_int_binary(UOP_IDIV, packed, uop_const(DT_INT32, 11));
    CHECK_EQ(uop_int_bounds(packed_div, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 3);

    TEST_BEGIN("bounds/nested-pack-mod11");
    // (r0*10 + r1) % 11, numerator in [0, 39] (>= 11) -> [0, 10].
    Term packed_mod = uop_int_binary(UOP_IMOD, packed, uop_const(DT_INT32, 11));
    CHECK_EQ(uop_int_bounds(packed_mod, &blo, &bhi), 1);
    CHECK_EQ(blo, 0);
    CHECK_EQ(bhi, 10);

    TEST_BEGIN("bounds/unknown-buffer-returns-zero");
    // A bare BUFFER is not an int index expr -> no info.
    u32 dims[1] = { 16 };
    Term buf = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 1, dims);
    CHECK_EQ(uop_int_bounds(buf, &blo, &bhi), 0);

    TEST_BEGIN("bounds/idiv-non-const-divisor-returns-zero");
    // r1 / r0 -- divisor not a positive const -> unknown.
    Term div_var = uop_int_binary(UOP_IDIV, r1, r0);
    CHECK_EQ(uop_int_bounds(div_var, &blo, &bhi), 0);
  }

  // === fast_idiv: magicgu + IDIV/IMOD -> mul-shift late lowering ===
  {
    // magicgu correctness: (x*m)>>s == x/d for every 0<=x<=vmax, for the
    // conv _pool intermediate widths (9, 11, 24, 25, 28).  This is the
    // exact identity the render-time lowering relies on.
    i64 widths[5] = { 9, 11, 24, 25, 28 };
    i64 vmaxes[5] = { 31, 39, 143, 143, 167 };
    for (int wi = 0; wi < 5; wi++) {
      i64 d = widths[wi], vmax = vmaxes[wi], m = 0, s = 0;
      char nm[64];
      snprintf(nm, sizeof nm, "fastidiv/magicgu-d%lld", (long long)d);
      TEST_BEGIN(nm);
      CHECK_EQ(thvm_magicgu(vmax, d, &m, &s), 1);
      int all_ok = 1;
      for (i64 x = 0; x <= vmax; x++) {
        // signed arithmetic right-shift, matching the rendered (int) cast.
        if ((i64)(((i32)(x * m)) >> (i32)s) != x / d) { all_ok = 0; break; }
      }
      CHECK_EQ(all_ok, 1);
    }

    Term fr0 = uop_range(400, KAX_LOOP, 4);   // [0,3]
    Term fr1 = uop_range(401, KAX_LOOP, 10);  // [0,9]
    Term fnum = uop_int_binary(UOP_IADD,
                  uop_int_binary(UOP_IMUL, fr0, uop_const(DT_INT32, 10)), fr1);

    // fast_idiv-node: bounded non-negative `(r*10 + r1) / 11` (num in
    // [0,39]) lowers to ISHR(IMUL(num, m), s).
    TEST_BEGIN("fastidiv/idiv-node-lowers-to-shr");
    Term div11 = uop_int_binary(UOP_IDIV, fnum, uop_const(DT_INT32, 11));
    CHECK_EQ(term_ext(div11), UOP_IDIV);  // simplifier leaves it IDIV
    Term lowered = uop_fast_idiv_node(div11);
    CHECK(lowered != 0);
    CHECK_EQ(term_ext(lowered), UOP_ISHR);
    CHECK_EQ(term_ext(heap_read(term_val(lowered) + 0)), UOP_IMUL);
    TEST_BEGIN("fastidiv/knob-zero-keeps-the-rule");
    CHECK(uop_fast_idiv_rule(div11, NULL) != 0);

    // The magic multiply takes the whole numerator, a sum with a constant
    // included, as tinygrad's late decompositions run without distribution.
    TEST_BEGIN("fastidiv/magic-multiply-not-distributed");
    Term fnum7 = uop_int_binary(UOP_IADD, fnum, uop_const(DT_INT32, 7));
    Term low7  = uop_fast_idiv_node(uop_int_binary(UOP_IDIV, fnum7, uop_const(DT_INT32, 11)));
    CHECK(low7 != 0 && term_ext(low7) == UOP_ISHR);
    Term mul7 = heap_read(term_val(low7) + 0);
    CHECK(term_ext(mul7) == UOP_IMUL && heap_read(term_val(mul7) + 0) == fnum7);

    // fast_idiv-node: `num % 11` lowers to ISUB(num, IMUL(div, 11)) with NO
    // residual IDIV/IMOD.
    TEST_BEGIN("fastidiv/imod-node-lowers-to-sub-mul-shr");
    Term mod11 = uop_int_binary(UOP_IMOD, fnum, uop_const(DT_INT32, 11));
    Term modlow = uop_fast_idiv_node(mod11);
    CHECK(modlow != 0);
    CHECK_EQ(term_ext(modlow), UOP_ISUB);
    Term sub_rhs = heap_read(term_val(modlow) + 1);
    CHECK_EQ(term_ext(sub_rhs), UOP_IMUL);

    // skip: power-of-two divisor is NOT lowered (signed >> is not a valid
    // truncating divide there; left to the existing/simpler fold).
    TEST_BEGIN("fastidiv/skips-power-of-two");
    Term div8 = uop_int_binary(UOP_IDIV, fnum, uop_const(DT_INT32, 8));
    CHECK_EQ(uop_fast_idiv_node(div8), 0);

    // skip: a non-const (unbounded) divisor path is NOT lowered.
    TEST_BEGIN("fastidiv/skips-non-const-divisor");
    Term divvar = uop_int_binary(UOP_IDIV, fr1, fr0);
    CHECK_EQ(uop_fast_idiv_node(divvar), 0);

    // regression (silent-corruption guard): a GATED numerator proven BELOW
    // the divisor -- IWHERE(cond, r1[0,9], INVALID) // 25 -- must lower to the
    // EXACT value (x//25 == 0, x%25 == x), NOT the degenerate magicgu identity
    // m=1,s=0 that mis-lowers x//25 to (x*1)>>0 == x.  This shape evades the
    // constructor's x//c->0 fold (which uses the IWHERE-blind max-value path)
    // but reaches fast_idiv (whose uop_int_bounds DOES see through IWHERE).
    TEST_BEGIN("fastidiv/gated-numerator-below-divisor-folds-exact");
    Term gcond = uop_int_binary(UOP_ILT, fr0, fr1);     // symbolic, won't fold
    Term gated = uop_iwhere(gcond, fr1, uop_invalid()); // bounds [0,9], stays IWHERE
    CHECK_EQ(term_ext(gated), UOP_IWHERE);
    Term gdiv = uop_int_binary(UOP_IDIV, gated, uop_const(DT_INT32, 25));
    CHECK_EQ(term_ext(gdiv), UOP_IDIV);                 // not pre-folded
    Term gdiv_low = uop_fast_idiv_node(gdiv);
    CHECK(gdiv_low != 0);
    CHECK_EQ(term_ext(gdiv_low), UOP_CONST);            // == 0, NOT x
    i64 gdv;
    CHECK(uop_iconst_value(gdiv_low, &gdv));
    CHECK_EQ(gdv, 0);
    Term gmod = uop_int_binary(UOP_IMOD, gated, uop_const(DT_INT32, 25));
    CHECK_EQ(uop_fast_idiv_node(gmod), gated);          // x%25 == x for x<25

    // shift retry (tinygrad codegen/decomp/op.py:26-27): over x in
    // [0, 2^20) the direct magic for 448 = 2^6*7 is m = 1198373, and m*hi
    // overflows int32.  Shifting 2^6 out of both operands leaves x>>6 in
    // [0, 2^14) over 7, whose m = 18725 fits: ((x>>6)*18725)>>17.
    TEST_BEGIN("fastidiv/shift-retry-even-divisor-lowers");
    Term fx20    = uop_range(402, KAX_LOOP, 1u << 20);
    Term c448    = uop_const(DT_INT32, 448);
    Term low448  = uop_fast_idiv_node(uop_int_binary(UOP_IDIV, fx20, c448));
    Term want448 = uop_int_binary(UOP_ISHR,
                     uop_int_binary(UOP_IMUL,
                       uop_int_binary(UOP_ISHR, fx20, uop_const(DT_INT32, 6)),
                       uop_const(DT_INT32, 18725)),
                     uop_const(DT_INT32, 17));
    CHECK_EQ(low448, want448);
    TEST_BEGIN("fastidiv/shift-retry-imod-keeps-original-divisor");
    Term lowm448 = uop_fast_idiv_node(uop_int_binary(UOP_IMOD, fx20, c448));
    CHECK_EQ(lowm448, uop_int_binary(UOP_ISUB, fx20,
                                     uop_int_binary(UOP_IMUL, want448, c448)));
    TEST_BEGIN("fastidiv/shift-retry-exhaustive");
    int agree448 = low448 != 0 && lowm448 != 0;
    ieval_bad = 0;
    for (i64 x = 0; agree448 && x < (1 << 20); x++) {
      agree448 = ieval(low448, x) == x / 448 && ieval(lowm448, x) == x % 448;
    }
    CHECK_EQ(agree448, 1);
    CHECK_EQ(ieval_bad, 0);

    // skip: over [0, 2^24) the shifted numerator x>>6 spans [0, 2^18) and
    // its magic for 7 overflows int32 too, so the literal divide stays.
    TEST_BEGIN("fastidiv/shift-retry-declines-when-shifted-overflows");
    Term fx24 = uop_range(403, KAX_LOOP, 1u << 24);
    CHECK_EQ(uop_fast_idiv_node(uop_int_binary(UOP_IDIV, fx24, c448)), 0);
    CHECK_EQ(uop_fast_idiv_node(uop_int_binary(UOP_IMOD, fx24, c448)), 0);

    // skip: an odd divisor has no power of two to shift out, so an
    // overflowing magic (7 over [0, 2^20): m = 1198373) still declines.
    TEST_BEGIN("fastidiv/shift-retry-skips-odd-divisor");
    CHECK_EQ(uop_fast_idiv_node(uop_int_binary(UOP_IDIV, fx20, uop_const(DT_INT32, 7))), 0);
  }

  // === Ported tinygrad symbolic rules (29-rule batch) ====================
  {
    Term ra = uop_range(500, KAX_LOOP, 8);    // [0,7]
    Term rb = uop_range(501, KAX_LOOP, 100);  // [0,99]
    Term c2 = uop_const(DT_INT32, 2);
    Term c3 = uop_const(DT_INT32, 3);
    Term c5 = uop_const(DT_INT32, 5);
    Term c6 = uop_const(DT_INT32, 6);
    Term c7 = uop_const(DT_INT32, 7);

    // Rule 1: (x//c + a)//d -> (x + a*c)//(c*d).  (rb//3 + 2)//5.
    TEST_BEGIN("ported/fast-inline-div-add-div");
    Term r1n = uop_int_binary(UOP_IADD,
                 uop_int_binary(UOP_IDIV, rb, c3), c2);
    Term r1 = uop_int_binary(UOP_IDIV, r1n, c5);
    CHECK_EQ(term_ext(r1), UOP_IDIV);
    // numerator is (rb + 6), divisor 15.
    {
      i64 dd;
      CHECK(uop_iconst_value(heap_read(term_val(r1) + 1), &dd));
      CHECK_EQ(dd, 15);
    }
    TEST_BEGIN("ported/fast-inline-div-add-div-skips-nonconst-addend");
    // (rb//3 + ra)//5 -- addend ra non-const -> no fast-inline collapse.
    Term r1ns = uop_int_binary(UOP_IADD,
                  uop_int_binary(UOP_IDIV, rb, c3), ra);
    Term r1s = uop_int_binary(UOP_IDIV, r1ns, c5);
    CHECK_EQ(term_ext(r1s), UOP_IDIV);
    {
      i64 dd;
      CHECK(uop_iconst_value(heap_read(term_val(r1s) + 1), &dd));
      CHECK_EQ(dd, 5);  // divisor unchanged
    }

    // Rule 2: (a%(k*c) + b)%c -> (a+b)%c.  ((rb%6) + ra)%3.
    TEST_BEGIN("ported/remove-nested-mod-in-sum");
    Term r2in = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMOD, rb, c6), ra);
    Term r2r = uop_int_binary(UOP_IMOD, r2in, c3);
    CHECK_EQ(term_ext(r2r), UOP_IMOD);
    {
      // inner mod must be gone: numerator is (rb + ra), no IMOD leaf.
      Term num = heap_read(term_val(r2r) + 0);
      CHECK_EQ(term_ext(num), UOP_IADD);
      Term l = heap_read(term_val(num) + 0);
      CHECK(term_ext(l) != UOP_IMOD);
    }
    TEST_BEGIN("ported/remove-nested-mod-skips-non-multiple");
    // ((rb%7) + ra)%3 -- 7 not a multiple of 3 -> inner mod stays.
    Term r2ns = uop_int_binary(UOP_IMOD,
                  uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMOD, rb, c7), ra),
                  c3);
    CHECK_EQ(term_ext(r2ns), UOP_IMOD);

    // Rule 4: cancel_divmod.  (ra + 64)//8 -> qv (ra in [0,7] -> num in
    // [64,71] -> 64/8==71/8==8, single interval).
    TEST_BEGIN("ported/cancel-divmod-single-interval");
    Term r4n = uop_int_binary(UOP_IADD, ra, uop_const(DT_INT32, 64));
    Term r4 = uop_int_binary(UOP_IDIV, r4n, uop_const(DT_INT32, 8));
    CHECK_EQ(term_ext(r4), UOP_CONST);
    {
      i64 qv;
      CHECK(uop_iconst_value(r4, &qv));
      CHECK_EQ(qv, 8);
    }
    // mod companion: (ra+64)%8 -> num - 8*8 = (ra+64) - 64 = ra.
    Term r4m = uop_int_binary(UOP_IMOD, r4n, uop_const(DT_INT32, 8));
    CHECK_EQ(r4m, ra);
    TEST_BEGIN("ported/cancel-divmod-skips-multi-interval");
    // rb//8 spans many intervals (rb in [0,99]) -> no const fold.
    Term r4s = uop_int_binary(UOP_IDIV, rb, uop_const(DT_INT32, 8));
    CHECK_EQ(term_ext(r4s), UOP_IDIV);

    // Rule 5: x % x -> 0.
    TEST_BEGIN("ported/mod-self-zero");
    CHECK_EQ(uop_int_binary(UOP_IMOD, rb, rb), zero);
    TEST_BEGIN("ported/mod-self-skips-distinct");
    Term r5s = uop_int_binary(UOP_IMOD, rb, ra);
    CHECK_EQ(term_ext(r5s), UOP_IMOD);

    // y*(x + c) -> x*y + c*y (tinygrad uop/symbolic.py:249): 2*(rb+3) is
    // rb*2 + 6.  The late fast_idiv keeps its magic multiply whole
    // (fastidiv/magic-multiply-not-distributed).
    TEST_BEGIN("ported/distribute-const-over-add");
    Term r10 = uop_int_binary(UOP_IMUL, c2, uop_int_binary(UOP_IADD, rb, c3));
    CHECK_EQ(term_ext(r10), UOP_IADD);
    {
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(r10) + 1), &cc) && cc == 6);
    }

    // Rule 12: (x*c1)*y -> (x*y)*c1.  (rb*3)*ra -> (rb*ra)*3.
    TEST_BEGIN("ported/hoist-const-factor");
    Term r12 = uop_int_binary(UOP_IMUL, uop_int_binary(UOP_IMUL, rb, c3), ra);
    CHECK_EQ(term_ext(r12), UOP_IMUL);
    {
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(r12) + 1), &cc));
      CHECK_EQ(cc, 3);
      Term inner = heap_read(term_val(r12) + 0);
      CHECK_EQ(term_ext(inner), UOP_IMUL);  // (rb*ra)
    }
    TEST_BEGIN("ported/hoist-skips-both-nonconst");
    Term r12s = uop_int_binary(UOP_IMUL, rb, ra);
    CHECK_EQ(term_ext(r12s), UOP_IMUL);
    CHECK_EQ(heap_read(term_val(r12s) + 0), rb);

    // Rule 13/15: (y + x*c0) + x*c1 -> y + x*(c0+c1).
    TEST_BEGIN("ported/combine-buried-const-mults");
    Term yx2 = uop_int_binary(UOP_IADD, ra, uop_int_binary(UOP_IMUL, rb, c2));
    Term r13 = uop_int_binary(UOP_IADD, yx2, uop_int_binary(UOP_IMUL, rb, c3));
    CHECK_EQ(term_ext(r13), UOP_IADD);
    {
      // result is ra + rb*5.
      Term comb = heap_read(term_val(r13) + 1);
      CHECK_EQ(term_ext(comb), UOP_IMUL);
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(comb) + 1), &cc));
      CHECK_EQ(cc, 5);
    }
    TEST_BEGIN("ported/combine-buried-skips-different-x");
    // (ra + rb*2) + r*3 with r != rb -> no combine.
    Term r13s = uop_int_binary(UOP_IADD,
                  uop_int_binary(UOP_IADD, ra, uop_int_binary(UOP_IMUL, rb, c2)),
                  uop_int_binary(UOP_IMUL, r, c3));
    {
      // top is still an IADD whose rhs is r*3 (not combined into rb).
      CHECK_EQ(term_ext(r13s), UOP_IADD);
    }

    // Rule 14: x + x -> x*2.
    TEST_BEGIN("ported/add-self-doubles");
    Term r14 = uop_int_binary(UOP_IADD, rb, rb);
    CHECK_EQ(term_ext(r14), UOP_IMUL);
    {
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(r14) + 1), &cc));
      CHECK_EQ(cc, 2);
    }
    TEST_BEGIN("ported/add-self-skips-distinct");
    Term r14s = uop_int_binary(UOP_IADD, rb, ra);
    CHECK_EQ(term_ext(r14s), UOP_IADD);

    // Rule 16: (x + c1) + y -> (x + y) + c1.  (rb + 5) + ra.
    TEST_BEGIN("ported/move-add-const-to-end");
    Term r16 = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IADD, rb, c5), ra);
    CHECK_EQ(term_ext(r16), UOP_IADD);
    {
      // const 5 ends up at the outer rhs.
      Term r16r = heap_read(term_val(r16) + 1);
      i64 cc;
      CHECK(uop_iconst_value(r16r, &cc));
      CHECK_EQ(cc, 5);
    }
    TEST_BEGIN("ported/move-add-const-skips-when-y-const");
    // (rb + 5) + 3 -> rb + 8 (the existing const-collapse, not the reassoc).
    Term r16s = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IADD, rb, c5), c3);
    CHECK_EQ(term_ext(r16s), UOP_IADD);
    {
      Term r16sr = heap_read(term_val(r16s) + 1);
      i64 cc;
      CHECK(uop_iconst_value(r16sr, &cc));
      CHECK_EQ(cc, 8);
    }

    // Rule 17: bound-fold via uop_int_bounds.  (rb%4) < 10 -> 1 (hi=3<10).
    TEST_BEGIN("ported/ilt-bound-fold-true");
    Term mod4 = uop_int_binary(UOP_IMOD, rb, uop_const(DT_INT32, 4));
    CHECK_EQ(uop_int_binary(UOP_ILT, mod4, ten), one);
    // (ra*10) < 5 -> 0 (lo=0 >= 5? no... use a shifted lower bound).
    TEST_BEGIN("ported/ilt-bound-fold-false");
    // (ra + 20) < 10 -> 0 (lo=20 >= 10).
    Term shifted = uop_int_binary(UOP_IADD, ra, uop_const(DT_INT32, 20));
    CHECK_EQ(uop_int_binary(UOP_ILT, shifted, ten), zero);
    TEST_BEGIN("ported/ilt-bound-fold-skips-unknown");
    // rb < 50 -> rb in [0,99], not decidable -> stays ILT.
    Term r17s = uop_int_binary(UOP_ILT, rb, uop_const(DT_INT32, 50));
    CHECK_EQ(term_ext(r17s), UOP_ILT);

    // Rule 18: (c0 + x) < c1 -> x < (c1 - c0).  (5 + ra) < 12 -> ra < 7.
    TEST_BEGIN("ported/ilt-shift-const");
    Term r18 = uop_int_binary(UOP_ILT,
                 uop_int_binary(UOP_IADD, c5, ra), uop_const(DT_INT32, 12));
    // ra in [0,7]; ra < 7 -> not statically decidable -> stays ILT(ra, 7).
    CHECK_EQ(term_ext(r18), UOP_ILT);
    CHECK_EQ(heap_read(term_val(r18) + 0), ra);
    {
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(r18) + 1), &cc));
      CHECK_EQ(cc, 7);
    }
    // (ra - 2) < 10 -> ra < 12.
    TEST_BEGIN("ported/ilt-shift-const-sub");
    Term r18b = uop_int_binary(UOP_ILT,
                  uop_int_binary(UOP_ISUB, ra, c2), ten);
    // ra in [0,7] < 12 -> always true via bound-fold (folds to 1).
    CHECK_EQ(r18b, one);

    // Rule 19: (c0*x) < c1 -> x < ceil(c1/c0).  (3*rb) < 10 -> rb < 4.
    TEST_BEGIN("ported/ilt-pos-coeff-ceil");
    Term r19 = uop_int_binary(UOP_ILT,
                 uop_int_binary(UOP_IMUL, c3, rb), ten);
    CHECK_EQ(term_ext(r19), UOP_ILT);
    CHECK_EQ(heap_read(term_val(r19) + 0), rb);
    {
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(r19) + 1), &cc));
      CHECK_EQ(cc, 4);  // ceil(10/3) == 4
    }
    TEST_BEGIN("ported/ilt-pos-coeff-nonpositive-c1-bound-folds");
    // (3*rb) < 0: rb is a RANGE, so the bound fold decides it before the
    // c0*x rule does.
    Term r19s = uop_int_binary(UOP_ILT,
                  uop_int_binary(UOP_IMUL, c3, rb), zero);
    CHECK_EQ(r19s, zero);  // 3*rb in [0,297] -> lo=0 >= 0 -> 0

    // The generic c0*x < c1 rule, tinygrad/uop/symbolic.py:286-288:
    // (c0*x) < c1 -> (x if c0 > 0 else -x) < ceil(c1/|c0|) for |c0| > 1.
    // x is an INDEX_E load, whose bounds are unknown, so the bound fold
    // cannot decide first.
    u32  xdims[1] = { 16 };
    Term xo = uop_index_e(uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_INT32, 1, xdims, 1), rb);
    Term neg_xo = uop_int_binary(UOP_IMUL, xo, uop_iconst(-1));
    {
      i64 blo, bhi;
      CHECK_EQ(uop_int_bounds(xo, &blo, &bhi), 0);
    }
    TEST_BEGIN("ported/ilt-const-mul-new-sign-pairs");
    // 2*x < -3 -> x < -1 and -2*x < 3 -> -x < 2.
    CHECK_EQ(uop_int_binary(UOP_ILT, uop_int_binary(UOP_IMUL, c2, xo), uop_iconst(-3)),
             uop_int_binary(UOP_ILT, xo, uop_iconst(-1)));
    CHECK_EQ(uop_int_binary(UOP_ILT, uop_int_binary(UOP_IMUL, uop_iconst(-2), xo), uop_iconst(3)),
             uop_int_binary(UOP_ILT, neg_xo, uop_iconst(2)));
    TEST_BEGIN("ported/ilt-const-mul-old-sign-pairs");
    // 3*x < 10 -> x < 4 and -3*x < -7 -> -x < -2.
    CHECK_EQ(uop_int_binary(UOP_ILT, uop_int_binary(UOP_IMUL, c3, xo), ten),
             uop_int_binary(UOP_ILT, xo, uop_iconst(4)));
    CHECK_EQ(uop_int_binary(UOP_ILT, uop_int_binary(UOP_IMUL, uop_iconst(-3), xo), uop_iconst(-7)),
             uop_int_binary(UOP_ILT, neg_xo, uop_iconst(-2)));
    TEST_BEGIN("ported/ilt-const-mul-exhaustive");
    {
      int bad = 0;
      for (i64 k0 = -5; k0 <= 5; k0++) {
        if (k0 >= -1 && k0 <= 1) {
          continue;
        }
        for (i64 k1 = -9; k1 <= 9; k1++) {
          Term t = uop_int_binary(UOP_ILT, uop_int_binary(UOP_IMUL, uop_iconst(k0), xo),
                                  uop_iconst(k1));
          i64  q = 0;
          int  shaped = term_ext(t) == UOP_ILT
                     && uop_iconst_value(heap_read(term_val(t) + 1), &q)
                     && heap_read(term_val(t) + 0) == (k0 > 0 ? xo : neg_xo);
          if (!shaped) {
            bad++;
            continue;
          }
          for (i64 v = -20; v <= 20; v++) {
            bad += (k0 * v < k1) != ((k0 > 0 ? v : -v) < q);
          }
        }
      }
      CHECK_EQ(bad, 0);
    }
    TEST_BEGIN("ported/ilt-const-mul-nested-terminates");
    // -6*(x*2) < 5, i.e. -12*x < 5: the rewrite re-matches -2*x once and
    // stops at -x < 1.
    {
      Term t = uop_int_binary(UOP_ILT,
                 uop_int_binary(UOP_IMUL, uop_iconst(-6), uop_int_binary(UOP_IMUL, xo, c2)),
                 c5);
      CHECK_EQ(t, uop_int_binary(UOP_ILT, neg_xo, one));
    }

    // Rule 20/9: (x//d) < c -> x < (c*d) for d>0, nonneg(x).
    TEST_BEGIN("ported/ilt-div-eliminate");
    Term r20 = uop_int_binary(UOP_ILT,
                 uop_int_binary(UOP_IDIV, rb, c3), c5);
    CHECK_EQ(term_ext(r20), UOP_ILT);
    CHECK_EQ(heap_read(term_val(r20) + 0), rb);
    {
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(r20) + 1), &cc));
      CHECK_EQ(cc, 15);  // c*d == 5*3
    }
    TEST_BEGIN("ported/ilt-div-eliminate-skips-neg-numerator");
    // ((ra - 5)//3) < 1 -- numerator possibly negative -> no x<c*d rewrite.
    Term negn = uop_int_binary(UOP_ISUB, ra, c5);
    Term r20s = uop_int_binary(UOP_ILT,
                  uop_int_binary(UOP_IDIV, negn, c3), one);
    // The (x//d)<c rule must not fire; result stays an ILT over the IDIV.
    CHECK_EQ(term_ext(r20s), UOP_ILT);
    CHECK_EQ(term_ext(heap_read(term_val(r20s) + 0)), UOP_IDIV);

    // c*d outside int32 must not be packed into a truncated constant.  A
    // kvar id past the registry has no static bound, which leaves the
    // numerator non-negative but unbounded, so the bound fold cannot decide
    // first; x//65536 < 65536 holds for every int32 x >= 0, while the
    // truncated x < 0 is always false.
    TEST_BEGIN("ported/ilt-div-eliminate-skips-int32-overflow");
    Term rk = uop_range(505, KAX_LOOP, kvar_pack_extent(KVAR_CAP));
    {
      i64 blo, bhi;
      CHECK_EQ(uop_int_bounds(rk, &blo, &bhi), 0);
    }
    Term r20o = uop_int_binary(UOP_ILT,
                  uop_int_binary(UOP_IDIV, rk, uop_iconst(65536)), uop_iconst(65536));
    CHECK_EQ(term_ext(r20o), UOP_ILT);
    CHECK_EQ(term_ext(heap_read(term_val(r20o) + 0)), UOP_IDIV);

    // (x//d) < c -> c*d < x for d < 0 (tinygrad/uop/symbolic.py:289-291).
    // tinygrad's // floors and thvm's IDIV truncates; they agree where x <= 0
    // or d == -1.  x = r - 64 spans [-64, 0] for r in [0, 64] and [-64, 64]
    // for r in [0, 128].
    Term xneg = uop_int_binary(UOP_ISUB, uop_range(503, KAX_LOOP, 65), uop_iconst(64));
    Term xmix = uop_int_binary(UOP_ISUB, uop_range(504, KAX_LOOP, 129), uop_iconst(64));
    TEST_BEGIN("ported/ilt-div-neg-divisor-eliminate");
    // (x // -3) < 5 over x in [-64, 0] -> -15 < x.
    CHECK_EQ(uop_int_binary(UOP_ILT, uop_int_binary(UOP_IDIV, xneg, uop_iconst(-3)), c5),
             uop_int_binary(UOP_ILT, uop_iconst(-15), xneg));
    TEST_BEGIN("ported/ilt-div-neg-divisor-minus-one-any-numerator");
    // x // -1 is exact, so the rewrite needs no bound on x.
    CHECK_EQ(uop_int_binary(UOP_ILT, uop_int_binary(UOP_IDIV, xo, uop_iconst(-1)), c5),
             uop_int_binary(UOP_ILT, uop_iconst(-5), xo));
    TEST_BEGIN("ported/ilt-div-neg-divisor-skips-positive-numerator");
    // x = 1 in [-64, 64]: 1 / -3 truncates to 0 where floor gives -1, so
    // (x // -3) < 0 must not become 0 < x.
    Term r20n = uop_int_binary(UOP_ILT, uop_int_binary(UOP_IDIV, xmix, uop_iconst(-3)), zero);
    CHECK_EQ(term_ext(r20n), UOP_ILT);
    CHECK_EQ(term_ext(heap_read(term_val(r20n) + 0)), UOP_IDIV);
    TEST_BEGIN("ported/ilt-div-neg-divisor-skips-int32-overflow");
    // 65536 * -65536 does not fit int32; (x // -65536) < 65536 is true on
    // [-64, 0], and the truncated 0 < x would be false.
    Term r20no = uop_int_binary(UOP_ILT,
                   uop_int_binary(UOP_IDIV, xneg, uop_iconst(-65536)), uop_iconst(65536));
    CHECK_EQ(term_ext(r20no), UOP_ILT);
    CHECK_EQ(term_ext(heap_read(term_val(r20no) + 0)), UOP_IDIV);
    TEST_BEGIN("ported/ilt-div-neg-divisor-exhaustive");
    {
      // Every d in [-7, -1] and c in [-20, 20]: the rule removes the IDIV
      // on [-64, 0] (287 cases) and on [-64, 64] only for d == -1 (41), and
      // each built predicate matches C `(x / d) < c` at every point.
      Term xs[2]   = { xneg, xmix };
      i64  rmax[2] = { 64, 128 };
      int  bad     = 0;
      int  folded  = 0;
      ieval_bad = 0;
      for (int xi = 0; xi < 2; xi++) {
        for (i64 d = -7; d <= -1; d++) {
          for (i64 c = -20; c <= 20; c++) {
            Term p = uop_int_binary(UOP_ILT, uop_int_binary(UOP_IDIV, xs[xi], uop_iconst(d)),
                                    uop_iconst(c));
            folded += !(term_ext(p) == UOP_ILT
                        && term_ext(heap_read(term_val(p) + 0)) == UOP_IDIV);
            for (i64 r = 0; r <= rmax[xi]; r++) {
              bad += ieval(p, r) != ((r - 64) / d < c);
            }
          }
        }
      }
      CHECK_EQ(bad, 0);
      CHECK_EQ(ieval_bad, 0);
      CHECK_EQ(folded, 287 + 41);
    }

    // Rule 21: lt_folding.  (rb*4 + ra) < 8, ra in [0,7] < 4? no.  Use a
    // p-term that fits: (rb*4 + r0p) < 8 with r0p in [0,3].
    TEST_BEGIN("ported/lt-folding-gcd");
    Term r0p = uop_range(502, KAX_LOOP, 4);  // [0,3]
    Term ltf_n = uop_int_binary(UOP_IADD,
                   uop_int_binary(UOP_IMUL, rb, uop_const(DT_INT32, 4)), r0p);
    Term r21 = uop_int_binary(UOP_ILT, ltf_n, uop_const(DT_INT32, 8));
    // g = gcd(4, 8) = 4; p=r0p in [0,3] < 4 -> rb < 2.
    CHECK_EQ(term_ext(r21), UOP_ILT);
    CHECK_EQ(heap_read(term_val(r21) + 0), rb);
    {
      i64 cc;
      CHECK(uop_iconst_value(heap_read(term_val(r21) + 1), &cc));
      CHECK_EQ(cc, 2);  // c//g == 8/4
    }
    TEST_BEGIN("ported/lt-folding-skips-when-p-too-large");
    // (rb*4 + ra) < 8 with ra in [0,7] >= 4 -> p-sum hi (7) >= g (4) -> no fold.
    Term ltf_n2 = uop_int_binary(UOP_IADD,
                    uop_int_binary(UOP_IMUL, rb, uop_const(DT_INT32, 4)), ra);
    Term r21s = uop_int_binary(UOP_ILT, ltf_n2, uop_const(DT_INT32, 8));
    CHECK_EQ(term_ext(r21s), UOP_ILT);
    // LHS must still be the full sum, not reduced.
    CHECK_EQ(term_ext(heap_read(term_val(r21s) + 0)), UOP_IADD);

    // Rule 22: x*-1 < y*-1 -> y < x.
    TEST_BEGIN("ported/ilt-negate-both-flip");
    Term neg_ra = uop_int_binary(UOP_IMUL, ra, uop_const(DT_INT32, (u32)(i32)-1));
    Term neg_rb = uop_int_binary(UOP_IMUL, rb, uop_const(DT_INT32, (u32)(i32)-1));
    Term r22 = uop_int_binary(UOP_ILT, neg_ra, neg_rb);
    // -> rb < ra ; rb in [0,99], ra in [0,7]; rb<ra not decidable -> stays ILT.
    CHECK_EQ(term_ext(r22), UOP_ILT);
    CHECK_EQ(heap_read(term_val(r22) + 0), rb);
    CHECK_EQ(heap_read(term_val(r22) + 1), ra);
    TEST_BEGIN("ported/ilt-negate-skips-non-neg-one");
    // (ra*-2) < (rb*-1) -- coeff -2 != -1 -> no flip rule.
    Term r22s = uop_int_binary(UOP_ILT,
                  uop_int_binary(UOP_IMUL, ra, uop_const(DT_INT32, (u32)(i32)-2)),
                  neg_rb);
    CHECK_EQ(term_ext(r22s), UOP_ILT);

    // Rule 23: the c0*x < c1 rule with c0 < -1: (c0*x) < c1 -> (-x) < ceil(c1/|c0|).
    TEST_BEGIN("ported/ilt-neg-coeff");
    // (-3*ra) < -6 -> (-ra) < -floor(6/3) = -2.
    Term r23 = uop_int_binary(UOP_ILT,
                 uop_int_binary(UOP_IMUL, uop_const(DT_INT32, (u32)(i32)-3), ra),
                 uop_const(DT_INT32, (u32)(i32)-6));
    CHECK_EQ(term_ext(r23), UOP_ILT);
    {
      // LHS is (-1)*ra; RHS const is -2.
      Term lhs = heap_read(term_val(r23) + 0);
      i64 cc; Term lx;
      CHECK(uop_match_const_mul(lhs, &cc, &lx));
      CHECK_EQ(cc, -1);
      CHECK_EQ(lx, ra);
      CHECK(uop_iconst_value(heap_read(term_val(r23) + 1), &cc));
      CHECK_EQ(cc, -2);
    }
    TEST_BEGIN("ported/ilt-neg-coeff-positive-c1-bound-folds");
    // (-3*ra) < 6: ra is a RANGE, so the bound fold decides it before the
    // c0*x rule does.
    Term r23s = uop_int_binary(UOP_ILT,
                  uop_int_binary(UOP_IMUL, uop_const(DT_INT32, (u32)(i32)-3), ra),
                  c6);
    // -3*ra in [-21, 0] -> all < 6 -> bound-fold returns 1.
    CHECK_EQ(r23s, one);

    // Rule 24: x ^ 0 -> x.
    TEST_BEGIN("ported/xor-zero-identity");
    CHECK_EQ(uop_int_binary(UOP_IXOR, rb, zero), rb);
    CHECK_EQ(uop_int_binary(UOP_IXOR, zero, rb), rb);
    TEST_BEGIN("ported/xor-zero-skips-nonzero");
    Term r24s = uop_int_binary(UOP_IXOR, rb, c3);
    CHECK_EQ(term_ext(r24s), UOP_IXOR);

    // Rule 25: x ^ x -> 0.
    TEST_BEGIN("ported/xor-self-zero");
    CHECK_EQ(uop_int_binary(UOP_IXOR, rb, rb), zero);
    TEST_BEGIN("ported/xor-self-skips-distinct");
    Term r25s = uop_int_binary(UOP_IXOR, rb, ra);
    CHECK_EQ(term_ext(r25s), UOP_IXOR);

    // Rule 26: (x ^ y) ^ y -> x.
    TEST_BEGIN("ported/xor-cancel");
    Term xy = uop_int_binary(UOP_IXOR, rb, ra);
    CHECK_EQ(uop_int_binary(UOP_IXOR, xy, ra), rb);
    TEST_BEGIN("ported/xor-cancel-skips-different");
    Term r26s = uop_int_binary(UOP_IXOR, xy, r);  // y mismatched
    CHECK_EQ(term_ext(r26s), UOP_IXOR);

    // Rule 27: x | c -> c if c else x.
    TEST_BEGIN("ported/or-const");
    CHECK_EQ(uop_int_binary(UOP_IOR, rb, zero), rb);  // x|0 -> x
    CHECK_EQ(term_ext(uop_int_binary(UOP_IOR, rb, one)), UOP_IOR);  // a value OR keeps its bits
    Term lt27 = uop_int_binary(UOP_ILT, ra, rb);
    CHECK_EQ(uop_int_binary(UOP_IOR, lt27, one), one);  // a 0/1 x: x|1 -> 1
    TEST_BEGIN("ported/or-self-idempotent");
    CHECK_EQ(uop_int_binary(UOP_IOR, rb, rb), rb);

    // Rule 28: (x AND c1) AND c2 -> x AND (c1 AND c2); OR version.
    TEST_BEGIN("ported/and-two-stage");
    // (rb & 5) & 3 -> rb & (5&3 == 1), which stays: rb spans [0,99].
    Term and5 = uop_int_binary(UOP_IAND, rb, c5);
    CHECK_EQ(term_ext(and5), UOP_IAND);
    Term r28 = uop_int_binary(UOP_IAND, and5, c3);
    CHECK_EQ(r28, uop_int_binary(UOP_IAND, rb, one));
    TEST_BEGIN("ported/or-two-stage");
    // (rb | 5) | 2 -> rb | 7.
    Term or5 = uop_int_binary(UOP_IOR, rb, c5);
    CHECK_EQ(term_ext(or5), UOP_IOR);
    Term r28b = uop_int_binary(UOP_IOR, or5, c2);
    CHECK_EQ(r28b, uop_int_binary(UOP_IOR, rb, uop_const(DT_INT32, 7)));

    // Rule 29: an op over an invalid gate is not pushed inside it.
    TEST_BEGIN("ported/no-gate-push-through-ixor");
    {
      Term gcond = uop_int_binary(UOP_ILT, ra, rb);
      Term gated29 = uop_iwhere(gcond, ra, uop_invalid());
      Term pushed = uop_int_binary(UOP_IXOR, gated29, c3);
      CHECK_EQ(term_ext(pushed), UOP_IXOR);
    }
  }

  // === IWHERE closure fold and gate merges (tinygrad symbolic.py:228-259) ===
  {
    Term wx = uop_range(600, KAX_LOOP, 11);
    Term wy = uop_range(601, KAX_LOOP, 11);
    Term wa = uop_range(602, KAX_LOOP, 4);
    Term wc = uop_int_binary(UOP_ILT, wx, uop_iconst(5));
    Term wg = uop_int_binary(UOP_ILT, wy, uop_iconst(7));
    Term cg = uop_int_binary(UOP_IAND, wc, wg);

    // The outer cond folds to 1 inside the inner gate before the two
    // gates merge, so the merged gate carries no repeated conjunct
    // (test_where_closure_folding_before_gate_merge, #18268).
    TEST_BEGIN("where/closure-before-gate-merge");
    CHECK_EQ(uop_iwhere(wc, uop_iwhere(cg, wa, zero), zero), uop_iwhere(cg, wa, zero));

    TEST_BEGIN("where/closure-else-branch");
    // Inside the else branch the cond is 0: c ? a : (c ? 1 : y) -> c ? a : y.
    CHECK_EQ(uop_iwhere(wc, wa, uop_iwhere(wc, one, wy)), uop_iwhere(wc, wa, wy));

    TEST_BEGIN("where/else-branch-merge");
    // a.where(c, b.where(c, d)) -> (a|b).where(c, d).
    CHECK_EQ(uop_iwhere(wc, wa, uop_iwhere(wg, wa, zero)),
             uop_iwhere(uop_int_binary(UOP_IOR, wc, wg), wa, zero));

    TEST_BEGIN("where/closure-skips-non-bool-cond");
    // k = x & 3 is not 0/1, so k != 0 does not make k == 1 in the then branch.
    Term wk = uop_int_binary(UOP_IAND, wx, uop_iconst(3));
    Term wkk = uop_int_binary(UOP_IMUL, wk, two);
    Term wnb = uop_iwhere(wk, wkk, zero);
    CHECK_EQ(term_ext(wnb), UOP_IWHERE);
    CHECK_EQ(heap_read(term_val(wnb) + 1), wkk);

    TEST_BEGIN("where/closure-skips-index-gates");
    // A load under the gate or in its cond belongs to the valid machinery
    // (tinygrad's op_in_backward_slice_with_self(Ops.INDEX) guard).
    u32  wdims[1] = { 16 };
    Term wld = uop_index_e(uop_buffer_inst(UOP_SCOPE_GLOBAL, DT_INT32, 1, wdims, 2), wx);
    Term wsum = uop_int_binary(UOP_IADD, wld, wc);
    Term wix = uop_iwhere(wc, wsum, zero);
    CHECK_EQ(heap_read(term_val(wix) + 1), wsum);
    Term wlc = uop_int_binary(UOP_ILT, wld, uop_iconst(5));
    Term wlt = uop_int_binary(UOP_IADD, wlc, wx);
    Term wix2 = uop_iwhere(wlc, wlt, zero);
    CHECK_EQ(heap_read(term_val(wix2) + 1), wlt);

    // Deep shared chains: the closure scan stays bounded on them and the
    // fold never fires, so both build to fixed terms, pinned here by
    // structural hash.  The clamp chain is reduce_collapse's min shape;
    // the gate chain nests PAD gates the way the col2im index composes
    // them.
    TEST_BEGIN("where/deep-chains-unchanged");
    clock_t t0 = clock();
    Term wm = uop_range(610, KAX_LOOP, 11);
    for (u32 i = 0; i < 40; i++) {
      Term k = uop_iconst(5 + (i % 3));
      wm = uop_iwhere(uop_int_binary(UOP_ILT, wm, k), wm, k);
    }
    Term wp = uop_range(611, KAX_LOOP, 64);
    for (u32 i = 0; i < 40; i++) {
      Term valid = uop_int_binary(UOP_IAND, uop_int_binary(UOP_ILT, zero, wp),
                                            uop_int_binary(UOP_ILT, wp, uop_iconst(63 - i)));
      wp = uop_iwhere(valid, uop_int_binary(UOP_ISUB, wp, one), uop_invalid());
    }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    CHECK(secs < 2.0);
    CHECK_EQ(shash(wm), 0x3d989531e7008ff8ull);
    CHECK_EQ(shash(wp), 0x127cb1947f463466ull);
  }

  // === Counterexamples of tests/atp/uop_rules (docs/research/verified_simplifier.md) ===
  // Each term is built through the simplifier and must keep, at every point,
  // the value C gives the unsimplified term, with no int32 overflow and no
  // zero divisor on the way.
  {
    Term vr   = uop_range(700, KAX_LOOP, 65);
    Term vx   = uop_int_binary(UOP_ISUB, vr, uop_iconst(64));  // [-64, 0]
    Term vy   = uop_int_binary(UOP_IMOD, vr, uop_iconst(3));   // [0, 2]
    Term v3x  = uop_int_binary(UOP_IMUL, uop_iconst(3), vx);
    Term v6x  = uop_int_binary(UOP_IMUL, uop_iconst(6), vx);
    Term v3xy = uop_int_binary(UOP_IADD, v3x, vy);
    Term v6xy = uop_int_binary(UOP_IADD, v6x, vy);
    Term v8   = uop_range(701, KAX_LOOP, 8);
    Term vbr  = uop_range(702, KAX_LOOP, 2147483647);         // [0, 2^31 - 2]
    Term vxor = uop_int_binary(UOP_IXOR, v8, uop_iconst(536870911));  // no bounds

    // (c*x + y) / c -> x holds under floor division only: C truncates
    // (3*-1 + 1) / 3 to 0, not -1.
    TEST_BEGIN("verified/affine-div-negative-x");
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_IDIV, v3xy, uop_iconst(3)), ref_affine_div, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);
    TEST_BEGIN("verified/affine-mod-negative-x");
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_IMOD, v3xy, uop_iconst(3)), ref_affine_mod, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);
    TEST_BEGIN("verified/deep-affine-negative-x");
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_IDIV, v6xy, uop_iconst(3)), ref_deep_div_mul, 0, 64), 0);
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_IDIV, v3xy, uop_iconst(6)), ref_deep_div_frac, 0, 64), 0);
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_IMOD, v6xy, uop_iconst(3)), ref_deep_mod_mul, 0, 64), 0);
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_IMOD, v3xy, uop_iconst(6)), ref_deep_mod_frac, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);

    // A constant moved across `<` is folded on the host; 1610612736 + 2^30
    // is no int32, and its wrapped value flips the compare.  (The XOR has no
    // bounds, so the bounds fold does not decide the compare first.)
    TEST_BEGIN("verified/ilt-const-move-int32");
    ieval_bad = 0;
    Term vadd = uop_int_binary(UOP_IADD, uop_iconst(-1073741824), vxor);
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_ILT, vadd, uop_iconst(1610612736)), ref_ilt_add_const, 0, 7), 0);
    Term vsub = uop_int_binary(UOP_ISUB, vxor, uop_iconst(1073741824));
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_ILT, vsub, uop_iconst(1073741829)), ref_ilt_sub_const, 0, 7), 0);
    CHECK_EQ(ieval_bad, 0);

    // Rewrites whose right side adds back what the left side divided or
    // reduced away overflow near INT32_MAX.
    TEST_BEGIN("verified/div-add-div-int32");
    ieval_bad = 0;
    Term vbig = uop_int_binary(UOP_IADD, v8, uop_iconst(2147483640));
    Term vdad = uop_int_binary(UOP_IDIV,
                  uop_int_binary(UOP_IADD, uop_int_binary(UOP_IDIV, vbig, two), uop_iconst(4)), uop_iconst(3));
    CHECK_EQ(ieval_mismatches(vdad, ref_div_add_div, 0, 7), 0);
    CHECK_EQ(ieval_bad, 0);
    TEST_BEGIN("verified/nested-mod-int32");
    ieval_bad = 0;
    Term vnm = uop_int_binary(UOP_IMOD,
                 uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMOD, vbr, uop_iconst(8)),
                                          uop_int_binary(UOP_IMOD, uop_int_binary(UOP_IADD, vbr, uop_iconst(3)),
                                                         uop_iconst(16))), uop_iconst(4));
    CHECK_EQ(ieval_mismatches(vnm, ref_nested_mod, 2147483630, 2147483644), 0);
    CHECK_EQ(ieval_bad, 0);

    // a.where(b.where(t, f), f) -> (a & b).where(t, f) needs 0/1 conditions:
    // r & 1 and r & 2 are both nonzero at r = 3, their AND is 0.
    TEST_BEGIN("verified/where-and-non-bool");
    ieval_bad = 0;
    Term va  = uop_int_binary(UOP_IAND, v8, one);
    Term vb  = uop_int_binary(UOP_IAND, v8, two);
    Term vwa = uop_iwhere(va, uop_iwhere(vb, uop_int_binary(UOP_IADD, v8, ten), zero), zero);
    CHECK_EQ(ieval_mismatches(vwa, ref_where_and, 0, 7), 0);
    CHECK_EQ(ieval_bad, 0);

    // (x + 2^30) + 2^30 must not fold to x + INT32_MIN: for x in
    // [-7*2^28, -2^28] the left side fits and the folded one overflows.
    TEST_BEGIN("verified/add-const-fold-int32");
    ieval_bad = 0;
    Term vm  = uop_int_binary(UOP_IMUL, v8, uop_iconst(-268435456));
    Term vac = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IADD, vm, uop_iconst(1073741824)), uop_iconst(1073741824));
    CHECK_EQ(ieval_mismatches(vac, ref_add_const_fold, 1, 7), 0);
    CHECK_EQ(ieval_bad, 0);

    // C leaves a shift by a count outside [0, 31] undefined, on the host that
    // folds two constants as on the device: such a shift stays a node.
    TEST_BEGIN("verified/shift-fold-count-in-range");
    CHECK_EQ(term_ext(uop_int_binary(UOP_ISHR, uop_iconst(5), uop_iconst(32))), UOP_ISHR);
    CHECK_EQ(term_ext(uop_int_binary(UOP_ISHR, uop_iconst(5), uop_iconst(-1))), UOP_ISHR);
    CHECK_EQ(term_ext(uop_int_binary(UOP_ISHL, uop_iconst(5), uop_iconst(32))), UOP_ISHL);
    i64 shv;
    CHECK(uop_iconst_value(uop_int_binary(UOP_ISHR, uop_iconst(-8), one), &shv) && shv == -4);
    CHECK(uop_iconst_value(uop_int_binary(UOP_ISHL, uop_iconst(3), uop_iconst(31)), &shv) && shv == INT32_MIN);
  }

  // === tinygrad's rules thvm lacked (docs/research/verified_simplifier.md, "Missing rules") ===
  // Each fires by name, keeps C's value at every point, and stays off where
  // truncation or int32 would make it wrong.
  {
    Term mr   = uop_range(900, KAX_LOOP, 65);
    Term my   = uop_range(901, KAX_LOOP, 6);
    Term mneg = uop_int_binary(UOP_IMUL, mr, uop_iconst(-1));   // [-64, 0]
    Term mbig = uop_range(902, KAX_LOOP, 2147483647);
    Term t, lhs, rhs;
    i64 cv;

    TEST_BEGIN("missing/distribute");
    uop_cert_begin();
    t = uop_int_binary(UOP_IMUL, uop_iconst(3), uop_int_binary(UOP_IADD, mr, uop_iconst(5)));
    uop_cert_end();
    CHECK(cert_has("th.distribute.r"));
    CHECK_EQ(term_ext(t), UOP_IADD);
    CHECK(uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 15);
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_distribute, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);
    // (x*2 + 1)*2 -> x*4 + 2, the canonical-forms example.
    t = uop_int_binary(UOP_IMUL, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, mr, two), one), two);
    CHECK_EQ(term_ext(t), UOP_IADD);
    lhs = heap_read(term_val(t) + 0);
    CHECK(term_ext(lhs) == UOP_IMUL && uop_iconst_value(heap_read(term_val(lhs) + 1), &cv) && cv == 4);
    CHECK(uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 2);

    // c*y = -2147483640 fits, but x*2 leaves int32 for x near 2^31 while
    // (x - 1073741820)*2 does not.
    TEST_BEGIN("missing/distribute-int32");
    t = uop_int_binary(UOP_IMUL, uop_int_binary(UOP_IADD, mbig, uop_iconst(-1073741820)), two);
    CHECK_EQ(term_ext(t), UOP_IMUL);
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_distribute_int32, 2147483000, 2147483006), 0);
    CHECK_EQ(ieval_bad, 0);

    TEST_BEGIN("missing/splitconst-mod");
    uop_cert_begin();
    t = uop_int_binary(UOP_IMOD, uop_int_binary(UOP_IADD, mr, uop_iconst(13)), uop_iconst(4));
    uop_cert_end();
    CHECK(cert_has("th.splitconst.mod"));
    CHECK_EQ(term_ext(t), UOP_IMOD);
    lhs = heap_read(term_val(t) + 0);
    CHECK(term_ext(lhs) == UOP_IADD && uop_iconst_value(heap_read(term_val(lhs) + 1), &cv) && cv == 1);
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_splitmod, 0, 64), 0);
    // C truncates: (-10 + 13) % 4 is 3, (-10 + 1) % 4 is -1.
    CHECK_EQ(ieval_mismatches(uop_int_binary(UOP_IMOD, uop_int_binary(UOP_IADD, mneg, uop_iconst(13)), uop_iconst(4)),
                              ref_splitmod_negative, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);

    TEST_BEGIN("missing/gcd-div");
    uop_cert_begin();
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, mr, uop_iconst(6)), uop_iconst(4)),
                       uop_iconst(10));
    uop_cert_end();
    CHECK(cert_has("th.gcddiv"));
    CHECK(term_ext(t) == UOP_IDIV && uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 5);
    // An exact division commutes with truncation, so the sign of x is free.
    ieval_bad = 0;
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, mneg, uop_iconst(6)), uop_iconst(4)),
                       uop_iconst(10));
    CHECK(term_ext(t) == UOP_IDIV && uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 5);
    CHECK_EQ(ieval_mismatches(t, ref_gcddiv_negative, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);
    // One multiple: (x*4)/6 -> (x*2)/3.
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IMUL, mr, uop_iconst(4)), uop_iconst(6));
    CHECK(term_ext(t) == UOP_IDIV && uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 3);
    lhs = heap_read(term_val(t) + 0);
    CHECK(term_ext(lhs) == UOP_IMUL && uop_iconst_value(heap_read(term_val(lhs) + 1), &cv) && cv == 2);

    TEST_BEGIN("missing/gcd-div-remainder");
    uop_cert_begin();
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, mr, uop_iconst(6)), uop_iconst(25)),
                       uop_iconst(10));
    uop_cert_end();
    CHECK(cert_has("th.gcddiv.rem"));
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_gcddiv_rem, 0, 64), 0);
    // Floor's identity: for x < 0 truncation differs, so the rule stays off.
    uop_cert_begin();
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, mneg, uop_iconst(6)), uop_iconst(25)),
                       uop_iconst(10));
    uop_cert_end();
    CHECK(!cert_has("th.gcddiv.rem"));
    CHECK_EQ(ieval_mismatches(t, ref_gcddiv_rem_negative, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);

    // x + (y + x*2) -> y + x*3 and x + (x + 1) -> x*2 + 1.
    TEST_BEGIN("missing/like-terms-any-order");
    uop_cert_begin();
    t = uop_int_binary(UOP_IADD, mr, uop_int_binary(UOP_IADD, my, uop_int_binary(UOP_IMUL, mr, two)));
    uop_cert_end();
    CHECK(cert_has("th.comb3.r.2"));
    CHECK_EQ(term_ext(t), UOP_IADD);
    rhs = heap_read(term_val(t) + 1);
    CHECK(heap_read(term_val(t) + 0) == my && term_ext(rhs) == UOP_IMUL);
    CHECK(uop_iconst_value(heap_read(term_val(rhs) + 1), &cv) && cv == 3);
    t = uop_int_binary(UOP_IADD, mr, uop_int_binary(UOP_IADD, mr, uop_int_binary(UOP_IMUL, mr, two)));
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_comb3_any, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);
    t = uop_int_binary(UOP_IADD, my, uop_int_binary(UOP_IADD, my, one));
    CHECK_EQ(term_ext(t), UOP_IADD);
    lhs = heap_read(term_val(t) + 0);
    CHECK(term_ext(lhs) == UOP_IMUL && uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 1);

    // (x + (y + 1)) + 1 -> (x + y) + 2.
    TEST_BEGIN("missing/constant-out-of-nested-sum");
    uop_cert_begin();
    t = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IADD, mr, uop_int_binary(UOP_IADD, my, one)), one);
    uop_cert_end();
    CHECK(cert_has("th.constend.r"));
    CHECK_EQ(term_ext(t), UOP_IADD);
    lhs = heap_read(term_val(t) + 0);
    CHECK(term_ext(lhs) == UOP_IADD && heap_read(term_val(lhs) + 0) == mr && heap_read(term_val(lhs) + 1) == my);
    CHECK(uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 2);
    t = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IADD, mr, uop_int_binary(UOP_IADD, mr, one)), one);
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_constend_any, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);

    // (x*3)/2 -> x/2 + x, and every coefficient and constant of a sum at once.
    TEST_BEGIN("missing/factor-remainder");
    uop_cert_begin();
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IMUL, mr, uop_iconst(3)), two);
    uop_cert_end();
    CHECK(cert_has("th.factorrem"));
    CHECK_EQ(term_ext(t), UOP_IADD);
    lhs = heap_read(term_val(t) + 0);
    CHECK(term_ext(lhs) == UOP_IDIV && heap_read(term_val(lhs) + 0) == mr && heap_read(term_val(t) + 1) == mr);
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_factorrem, 0, 64), 0);
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, mr, uop_iconst(5)),
                       uop_int_binary(UOP_IMUL, uop_int_binary(UOP_IMOD, mr, uop_iconst(3)), two)), uop_iconst(7)), uop_iconst(3));
    CHECK_EQ(ieval_mismatches(t, ref_factorrem_sum, 0, 64), 0);
    // C truncates: at x = 7, ((x%5)*4 - x)/3 is 1/3 = 0, but the split
    // ((x%5) - x)/3 + x%5 is -5/3 + 2 = 1, so a negative term keeps the rule off.
    uop_cert_begin();
    t = uop_int_binary(UOP_IDIV, uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, uop_int_binary(UOP_IMOD, mr, uop_iconst(5)),
                       uop_iconst(4)), mneg), uop_iconst(3));
    uop_cert_end();
    CHECK(!cert_has("th.factorrem"));
    CHECK_EQ(ieval_mismatches(t, ref_factorrem_negative, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);

    // 2 + (x + 1) -> x + 3 and 2 + (1 + x) -> x + 3, a constant left of a sum.
    TEST_BEGIN("missing/constant-left-of-sum");
    uop_cert_begin();
    t = uop_int_binary(UOP_IADD, two, uop_int_binary(UOP_IADD, mr, one));
    uop_cert_end();
    CHECK(cert_has("th.addcc.r"));
    CHECK(term_ext(t) == UOP_IADD && heap_read(term_val(t) + 0) == mr);
    CHECK(uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 3);
    ieval_bad = 0;
    CHECK_EQ(ieval_mismatches(t, ref_addcc_left, 0, 64), 0);
    CHECK_EQ(ieval_bad, 0);
    t = uop_int_binary(UOP_IADD, two, uop_int_node(UOP_IADD, one, mr));
    CHECK(term_ext(t) == UOP_IADD && heap_read(term_val(t) + 0) == mr);
    CHECK(uop_iconst_value(heap_read(term_val(t) + 1), &cv) && cv == 3);
  }

  // A split axis is outer*k + OPT(inner) (src/uop/apply_opt_dag.c); the OPT is
  // its target's value, as tinygrad's UPCAST range is a plain range, so its
  // bounds are the target's and outer*4 + OPT(inner) < 32 folds to 1.
  {
    Term so  = uop_range(820, KAX_LOOP, 8);
    Term si  = uop_range(821, KAX_UPCAST, 4);
    Term sop = uop_opt(si, UOP_OPT_UPCAST, 4);
    Term lin = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, so, uop_iconst(4)), sop);
    TEST_BEGIN("bounds/opt-is-its-target");
    i64 blo, bhi;
    CHECK(uop_int_bounds(sop, &blo, &bhi) && blo == 0 && bhi == 3);
    CHECK(uop_int_bounds(lin, &blo, &bhi) && blo == 0 && bhi == 31);
    i64 lt;
    CHECK(uop_iconst_value(uop_int_binary(UOP_ILT, lin, uop_iconst(32)), &lt) && lt == 1);
  }

  // === The certificate (src/uop/cert.c): each rewrite is a step naming its rule ===
  {
    Term cr = uop_range(800, KAX_LOOP, 8);
    TEST_BEGIN("cert/step-names-its-rule");
    uop_cert_begin();
    Term cm = uop_int_binary(UOP_IMUL, cr, one);
    Term cw = uop_iwhere(zero, cr, ten);
    Term cn = uop_int_binary(UOP_IADD, cr, two);
    uop_cert_end();
    CHECK_EQ(cm, cr);
    CHECK_EQ(cw, ten);
    CHECK_EQ(term_ext(cn), UOP_IADD);
    CHECK_EQ(uop_cert_len, 2);
    CHECK(uop_cert_steps[0].opcode == UOP_IMUL && uop_cert_steps[0].a == cr && uop_cert_steps[0].b == one);
    CHECK(uop_cert_steps[0].result == cr && strcmp(uop_cert_steps[0].rule, "th.mul1") == 0);
    CHECK(uop_cert_steps[1].opcode == UOP_IWHERE && uop_cert_steps[1].c == ten);
    CHECK(uop_cert_steps[1].result == ten && strcmp(uop_cert_steps[1].rule, "th.wherec.f") == 0);

    TEST_BEGIN("cert/off-records-nothing");
    uop_int_binary(UOP_IMUL, cr, one);
    CHECK_EQ(uop_cert_len, 2);
  }

  thvm_free();
  TEST_REPORT();
}
