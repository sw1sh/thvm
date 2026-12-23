// ===================================================================
// Arithmetic for typed input (TPTP TFA): numerals, evaluation, axioms
// ===================================================================
//
// tff_erase.c reads $int, $rat and $real and translates them like any
// sort, with three additions this file supplies:
//   * numerals are exact rationals in 64 bits (a $real numeral is a
//     decimal, so a rational too); a numeral past that range gives up;
//   * ground arithmetic is evaluated, as Vampire's evaluation does: an
//     operation on numerals becomes the numeral of its value, and a
//     comparison of numerals becomes true or false.  Division by zero and
//     a $round tie stay unevaluated, as uninterpreted terms;
//   * theory axioms, after Vampire's (Shell/TheoryAxioms.cpp): for every
//     arithmetic sort that keeps an operation after evaluation, a strict
//     total order, an ordered abelian group under $sum, the successor
//     dichotomy and, for $int, discreteness; the ring, division and
//     rounding axioms when those operations occur.  Every axiom holds in
//     the standard models, so a proof is sound; they are incomplete, so
//     no arithmetic problem is ever reported satisfiable.

#include <limits.h>

enum { TA_INT, TA_RAT, TA_REAL, TA_NSORTS };

static const char *const k_ta_sort[TA_NSORTS] = {"$int", "$rat", "$real"};
static const char *const k_ta_word[TA_NSORTS] = {"int", "rat", "real"};

static int ta_sort_ix(const char *s) {
  for (int i = 0; i < TA_NSORTS; i++) {
    if (strcmp(s, k_ta_sort[i]) == 0) {
      return i;
    }
  }
  return -1;
}

__extension__ typedef __int128 ta_i128;

#define TA_I128_LIM (((ta_i128)1 << 110))

// A numeral: sort s, value n/d with d > 0 and the fraction reduced.
typedef struct TaNum {
  int s;
  ta_i128 n;
  ta_i128 d;
} TaNum;

static ta_i128 ta_abs(ta_i128 x) {
  return (x < 0) ? -x : x;
}

static const char *ta_i128_abs_str(ta_i128 x, char buf[48]) {
  ta_i128 v = (x < 0) ? -x : x;
  char rev[48];
  int k = 0;
  do {
    rev[k++] = (char)('0' + (int)(v % 10));
    v /= 10;
  } while (v > 0 && k < 46);
  for (int i = 0; i < k; i++) {
    buf[i] = rev[k - 1 - i];
  }
  buf[k] = '\0';
  return buf;
}

static const char *ta_i128_str(ta_i128 x, char buf[48]) {
  if (x < 0) {
    buf[0] = '-';
    ta_i128_abs_str(x, buf + 1);
    return buf;
  }
  return ta_i128_abs_str(x, buf);
}

static int ta_mul_ok(ta_i128 a, ta_i128 b, ta_i128 *out) {
  if (a == 0 || b == 0) {
    *out = 0;
    return 1;
  }
  ta_i128 aa = ta_abs(a), bb = ta_abs(b);
  ta_i128 lim = (((ta_i128)1 << 124));
  if (aa > lim / bb) {
    return 0;
  }
  *out = a * b;
  return 1;
}

static int ta_make(int s, ta_i128 n, ta_i128 d, TaNum *r) {
  if (d == 0) {
    return 0;
  }
  if (d < 0) {
    n = -n;
    d = -d;
  }
  ta_i128 a = ta_abs(n), b = d;
  while (b != 0) {
    ta_i128 t = a % b;
    a = b;
    b = t;
  }
  if (a > 1) {
    n /= a;
    d /= a;
  }
  if (ta_abs(n) > TA_I128_LIM || d > TA_I128_LIM) {
    return 0;
  }
  r->s = s;
  r->n = n;
  r->d = d;
  return 1;
}

// The value of a TPTP numeral's text, or 0 when it exceeds 110 bits.
static int ta_parse(const char *t, TaNum *r) {
  int neg = (*t == '-');
  if (*t == '-' || *t == '+') {
    t++;
  }
  ta_i128 n = 0, d = 1;
  int s = TA_INT, digits = 0;
  for (; isdigit((unsigned char)*t); t++, digits++) {
    if (digits > 33) {
      return 0;
    }
    n = n * 10 + (*t - '0');
  }
  if (*t == '/') {
    s = TA_RAT;
    d = 0;
    digits = 0;
    for (t++; isdigit((unsigned char)*t); t++, digits++) {
      if (digits > 33) {
        return 0;
      }
      d = d * 10 + (*t - '0');
    }
  } else {
    if (*t == '.') {
      // The value may be small enough where a power of ten is not.
      s = TA_REAL;
      int twos = 0, fives = 0;
      for (t++; isdigit((unsigned char)*t); t++, twos++, fives++) {
        if (n > ((ta_i128)1 << 126) / 10) {
          return 0;
        }
        n = n * 10 + (*t - '0');
      }
      if (n == 0) {
        twos = fives = 0;
      }
      for (; twos > 0 && n % 2 == 0; twos--) {
        n /= 2;
      }
      for (; fives > 0 && n % 5 == 0; fives--) {
        n /= 5;
      }
      for (; twos > 0 && d <= TA_I128_LIM; twos--) {
        d *= 2;
      }
      for (; fives > 0 && d <= TA_I128_LIM; fives--) {
        d *= 5;
      }
      if (n > TA_I128_LIM || d > TA_I128_LIM) {
        return 0;
      }
    }
    if (*t == 'e' || *t == 'E') {
      s = TA_REAL;
      t++;
      int eneg = (*t == '-');
      if (*t == '-' || *t == '+') {
        t++;
      }
      int e = 0;
      for (; isdigit((unsigned char)*t); t++) {
        e = e * 10 + (*t - '0');
        if (e > 33) {
          return 0;
        }
      }
      for (; e > 0; e--) {
        if (eneg) {
          d *= 10;
        } else {
          n *= 10;
        }
        if (n > TA_I128_LIM || d > TA_I128_LIM) {
          return 0;
        }
      }
    }
  }
  return *t == '\0' && ta_make(s, neg ? -n : n, d, r);
}

static int ta_cmp(const TaNum *a, const TaNum *b) {
  ta_i128 x, y;
  if (ta_mul_ok(a->n, b->d, &x) && ta_mul_ok(b->n, a->d, &y)) {
    return (x < y) ? -1 : (x > y) ? 1 : 0;
  }
  ta_i128 qa = a->n / a->d, qb = b->n / b->d;
  if (qa != qb) {
    return (qa < qb) ? -1 : 1;
  }
  ta_i128 ra = a->n % a->d, rb = b->n % b->d;
  if (ta_mul_ok(ra, b->d, &x) && ta_mul_ok(rb, a->d, &y)) {
    return (x < y) ? -1 : (x > y) ? 1 : 0;
  }
  double da = (double)a->n / (double)a->d;
  double db = (double)b->n / (double)b->d;
  return (da < db) ? -1 : (da > db) ? 1 : 0;
}

static ta_i128 ta_floor_div(ta_i128 n, ta_i128 d) {
  ta_i128 q = n / d;
  if ((n % d != 0) && ((n < 0) != (d < 0))) {
    q--;
  }
  return q;
}

// --- the arithmetic symbols -------------------------------------------------

enum {
  TA_SUM, TA_DIFF, TA_PROD, TA_QUOT, TA_QE, TA_QT, TA_QF, TA_RE, TA_RT, TA_RF,
  TA_NEG, TA_ABS, TA_FLOOR, TA_CEIL, TA_TRUNC, TA_ROUND, TA_TOINT, TA_TORAT, TA_TOREAL,
  TA_LESS, TA_LESSEQ, TA_GREATER, TA_GREATEREQ, TA_ISINT, TA_ISRAT, TA_DISTINCT,
  TA_NOPS
};

typedef struct TaOp {
  const char *tptp;
  const char *word;   // the translated symbol: <sort>_<word>
  int arity;          // -1: any arity of two or more ($distinct)
  int pred;
} TaOp;

static const TaOp k_ta_op[TA_NOPS] = {
  {"$sum", "sum", 2, 0},
  {"$difference", "difference", 2, 0},
  {"$product", "product", 2, 0},
  {"$quotient", "quotient", 2, 0},
  {"$quotient_e", "quotient_e", 2, 0},
  {"$quotient_t", "quotient_t", 2, 0},
  {"$quotient_f", "quotient_f", 2, 0},
  {"$remainder_e", "remainder_e", 2, 0},
  {"$remainder_t", "remainder_t", 2, 0},
  {"$remainder_f", "remainder_f", 2, 0},
  {"$uminus", "neg", 1, 0},
  {"$abs", "abs", 1, 0},
  {"$floor", "floor", 1, 0},
  {"$ceiling", "ceiling", 1, 0},
  {"$truncate", "truncate", 1, 0},
  {"$round", "round", 1, 0},
  {"$to_int", "to_int", 1, 0},
  {"$to_rat", "to_rat", 1, 0},
  {"$to_real", "to_real", 1, 0},
  {"$less", "less", 2, 1},
  {"$lesseq", "lesseq", 2, 1},
  {"$greater", "greater", 2, 1},
  {"$greatereq", "greatereq", 2, 1},
  {"$is_int", "is_int", 1, 1},
  {"$is_rat", "is_rat", 1, 1},
  {"$distinct", "distinct", -1, 1},
};

// The op of a $-symbol; "$distinct/3" is $distinct with three arguments.
static int ta_op_ix(const char *name) {
  size_t l = strcspn(name, "/");
  for (int i = 0; i < TA_NOPS; i++) {
    if (strncmp(name, k_ta_op[i].tptp, l) == 0 && k_ta_op[i].tptp[l] == '\0') {
      return i;
    }
  }
  return -1;
}

// The sort of op's value on arguments of arithmetic sort s: an index, or
// -1 for $o.
static int ta_op_res(int op, int s) {
  switch (op) {
    case TA_TOINT:
      return TA_INT;
    case TA_TORAT:
      return TA_RAT;
    case TA_TOREAL:
      return TA_REAL;
    default:
      return k_ta_op[op].pred ? -1 : s;
  }
}

static int ta_round(int op, const TaNum *x, ta_i128 *q) {
  switch (op) {
    case TA_FLOOR:
    case TA_TOINT:
      *q = ta_floor_div(x->n, x->d);
      return 1;
    case TA_CEIL:
      *q = -ta_floor_div(-(ta_i128)x->n, x->d);
      return 1;
    case TA_TRUNC:
      *q = (ta_i128)x->n / x->d;
      return 1;
    default: {
      // Nearest integer; a tie is left alone.
      ta_i128 f = ta_floor_div(x->n, x->d);
      ta_i128 twice = 2 * ((ta_i128)x->n - f * x->d);
      if (twice == x->d) {
        return 0;
      }
      *q = (twice < x->d) ? f : f + 1;
      return 1;
    }
  }
}

// The value of op on numerals a (of sort s), or 0 when it has none here.
static int ta_eval(int op, int s, const TaNum *a, TaNum *r) {
  ta_i128 t0, t1, t2;
  switch (op) {
    case TA_SUM:
      return ta_mul_ok(a[0].n, a[1].d, &t0) && ta_mul_ok(a[1].n, a[0].d, &t1) &&
             ta_mul_ok(a[0].d, a[1].d, &t2) && ta_make(s, t0 + t1, t2, r);
    case TA_DIFF:
      return ta_mul_ok(a[0].n, a[1].d, &t0) && ta_mul_ok(a[1].n, a[0].d, &t1) &&
             ta_mul_ok(a[0].d, a[1].d, &t2) && ta_make(s, t0 - t1, t2, r);
    case TA_PROD:
      return ta_mul_ok(a[0].n, a[1].n, &t0) && ta_mul_ok(a[0].d, a[1].d, &t1) &&
             ta_make(s, t0, t1, r);
    case TA_QUOT:
      return a[1].n != 0 && ta_mul_ok(a[0].n, a[1].d, &t0) &&
             ta_mul_ok(a[0].d, a[1].n, &t1) && ta_make(s, t0, t1, r);
    case TA_QE:
    case TA_QT:
    case TA_QF:
    case TA_RE:
    case TA_RT:
    case TA_RF: {
      if (a[1].n == 0) {
        return 0;
      }
      TaNum x;
      if (!ta_mul_ok(a[0].n, a[1].d, &t0) || !ta_mul_ok(a[0].d, a[1].n, &t1) ||
          !ta_make(s, t0, t1, &x)) {
        return 0;
      }
      ta_i128 q;
      int kind = (op == TA_QE || op == TA_RE) ? 0 : (op == TA_QT || op == TA_RT) ? 1 : 2;
      if (kind == 1) {
        ta_round(TA_TRUNC, &x, &q);
      } else if (kind == 2) {
        ta_round(TA_FLOOR, &x, &q);
      } else {
        // Euclidean: the remainder lies in [0, |divisor|).
        ta_round((a[1].n > 0) ? TA_FLOOR : TA_CEIL, &x, &q);
      }
      if (op == TA_QE || op == TA_QT || op == TA_QF) {
        return ta_make(s, q, 1, r);
      }
      // a0 - a1 * q
      ta_i128 n;
      if (!ta_mul_ok(a[1].n, q, &n) || !ta_mul_ok(a[0].n, a[1].d, &t0) ||
          !ta_mul_ok(n, a[0].d, &t1) || !ta_mul_ok(a[0].d, a[1].d, &t2)) {
        return 0;
      }
      return ta_make(s, t0 - t1, t2, r);
    }
    case TA_NEG:
      return ta_make(s, -(ta_i128)a[0].n, a[0].d, r);
    case TA_ABS:
      return ta_make(s, ta_abs(a[0].n), a[0].d, r);
    case TA_FLOOR:
    case TA_CEIL:
    case TA_TRUNC:
    case TA_ROUND:
    case TA_TOINT: {
      ta_i128 q;
      return ta_round(op, &a[0], &q) && ta_make(ta_op_res(op, s), q, 1, r);
    }
    case TA_TORAT:
    case TA_TOREAL:
      return ta_make(ta_op_res(op, s), a[0].n, a[0].d, r);
    default:
      return 0;
  }
}

// The truth of a comparison or test on numerals a, or -1 when it has none.
static int ta_decide(int op, const TaNum *a) {
  switch (op) {
    case TA_LESS:
      return ta_cmp(&a[0], &a[1]) < 0;
    case TA_LESSEQ:
      return ta_cmp(&a[0], &a[1]) <= 0;
    case TA_GREATER:
      return ta_cmp(&a[0], &a[1]) > 0;
    case TA_GREATEREQ:
      return ta_cmp(&a[0], &a[1]) >= 0;
    case TA_ISINT:
      return a[0].d == 1;
    case TA_ISRAT:
      return 1;
    default:
      return -1;
  }
}

// --- theory axioms ------------------------------------------------------------

// What an axiom needs present for its sort: any operation (the core), the
// sort $int, multiplication, $quotient, a division family, or a rounding.
enum {
  TA_NEED_ORDER, TA_NEED_CORE, TA_NEED_INT, TA_NEED_MUL, TA_NEED_QUOT, TA_NEED_QE, TA_NEED_QT,
  TA_NEED_QF, TA_NEED_FLOOR, TA_NEED_CEIL, TA_NEED_TRUNC, TA_NEED_ABS
};

typedef struct TaAxiom {
  const char *name;
  int need;
  const char *text;   // {sum} {neg} {mul} {lt} {quot} {qe} ... {0} {1}: the sort's symbols
} TaAxiom;

// The order, the ordered group and the successor dichotomy are the core,
// whatever operation the sort keeps: the group gives the order no least
// element (? [X] : X < -13/4 needs it), and with irreflexivity the
// dichotomy gives X < X + 1, so every model makes the sort infinite
// (tff_erase.c leaves it untagged on that). The selection follows Vampire's
// TheoryAxioms::apply; the shapes are written here.
static const TaAxiom k_ta_axioms[] = {
  {"less_irreflexive", TA_NEED_ORDER, "! [X] : ~ {lt}(X,X)"},
  {"less_asymmetric", TA_NEED_ORDER, "! [X,Y] : ~ ({lt}(X,Y) & {lt}(Y,X))"},
  {"less_transitive", TA_NEED_ORDER, "! [X,Y,Z] : (({lt}(X,Y) & {lt}(Y,Z)) => {lt}(X,Z))"},
  {"less_total", TA_NEED_ORDER, "! [X,Y] : ({lt}(X,Y) | {lt}(Y,X) | X = Y)"},
  {"sum_commutative", TA_NEED_CORE, "! [X,Y] : {sum}(X,Y) = {sum}(Y,X)"},
  {"sum_associative", TA_NEED_CORE, "! [X,Y,Z] : {sum}({sum}(X,Y),Z) = {sum}(X,{sum}(Y,Z))"},
  {"sum_zero", TA_NEED_CORE, "! [X] : {sum}(X,{0}) = X"},
  {"sum_neg", TA_NEED_CORE, "! [X] : {sum}(X,{neg}(X)) = {0}"},
  {"neg_sum", TA_NEED_CORE, "! [X,Y] : {neg}({sum}(X,Y)) = {sum}({neg}(X),{neg}(Y))"},
  {"neg_neg", TA_NEED_CORE, "! [X] : {neg}({neg}(X)) = X"},
  {"less_sum", TA_NEED_CORE, "! [X,Y,Z] : ({lt}(X,Y) => {lt}({sum}(X,Z),{sum}(Y,Z)))"},
  {"less_successor", TA_NEED_ORDER, "! [X,Y] : ({lt}(X,Y) | {lt}(Y,{sum}(X,{1})))"},
  {"discrete", TA_NEED_INT, "! [X,Y] : ~ ({lt}(X,Y) & {lt}(Y,{sum}(X,{1})))"},
  {"product_commutative", TA_NEED_MUL, "! [X,Y] : {mul}(X,Y) = {mul}(Y,X)"},
  {"product_associative", TA_NEED_MUL, "! [X,Y,Z] : {mul}({mul}(X,Y),Z) = {mul}(X,{mul}(Y,Z))"},
  {"product_one", TA_NEED_MUL, "! [X] : {mul}(X,{1}) = X"},
  {"product_zero", TA_NEED_MUL, "! [X] : {mul}(X,{0}) = {0}"},
  {"distributive", TA_NEED_MUL, "! [X,Y,Z] : {mul}(X,{sum}(Y,Z)) = {sum}({mul}(X,Y),{mul}(X,Z))"},
  {"product_less_pos", TA_NEED_MUL,
   "! [X,Y,Z] : (({lt}({0},X) & {lt}(Y,Z)) => {lt}({mul}(X,Y),{mul}(X,Z)))"},
  {"product_cancel", TA_NEED_MUL,
   "! [X,Y,Z] : ((X != {0} & {mul}(X,Y) = {mul}(X,Z)) => Y = Z)"},
  {"quotient_inverse", TA_NEED_QUOT, "! [X,Y] : (Y != {0} => {mul}({quot}(X,Y),Y) = X)"},
  {"quotient_nonzero", TA_NEED_QUOT, "! [X] : (X != {0} => {quot}({1},X) != {0})"},
  {"division_e", TA_NEED_QE, "! [X,Y] : (Y != {0} => X = {sum}({mul}(Y,{qe}(X,Y)),{re}(X,Y)))"},
  {"remainder_e_low", TA_NEED_QE, "! [X,Y] : (Y != {0} => ~ {lt}({re}(X,Y),{0}))"},
  {"remainder_e_high", TA_NEED_QE,
   "! [X,Y] : (Y != {0} => ({lt}({re}(X,Y),Y) | {lt}({re}(X,Y),{neg}(Y))))"},
  {"division_t", TA_NEED_QT, "! [X,Y] : (Y != {0} => X = {sum}({mul}(Y,{qt}(X,Y)),{rt}(X,Y)))"},
  {"division_f", TA_NEED_QF, "! [X,Y] : (Y != {0} => X = {sum}({mul}(Y,{qf}(X,Y)),{rf}(X,Y)))"},
  {"floor_low", TA_NEED_FLOOR, "! [X] : ~ {lt}(X,{floor}(X))"},
  {"floor_high", TA_NEED_FLOOR, "! [X] : {lt}(X,{sum}({floor}(X),{1}))"},
  {"ceiling_high", TA_NEED_CEIL, "! [X] : ~ {lt}({ceiling}(X),X)"},
  {"ceiling_low", TA_NEED_CEIL, "! [X] : {lt}({ceiling}(X),{sum}(X,{1}))"},
  {"truncate_nonneg", TA_NEED_TRUNC,
   "! [X] : ({lt}(X,{0}) | (~ {lt}(X,{truncate}(X)) & {lt}(X,{sum}({truncate}(X),{1}))))"},
  {"truncate_neg", TA_NEED_TRUNC,
   "! [X] : (~ {lt}(X,{0}) | (~ {lt}({truncate}(X),X) & {lt}({truncate}(X),{sum}(X,{1}))))"},
  {"abs_nonneg", TA_NEED_ABS, "! [X] : ({lt}(X,{0}) | {abs}(X) = X)"},
  {"abs_neg", TA_NEED_ABS, "! [X] : (~ {lt}(X,{0}) | {abs}(X) = {neg}(X))"},
};

// The theory clauses of Vampire's TheoryAxioms::apply (Shell/TheoryAxioms.cpp)
// in the order it adds them, for the lanes that follow its search. A cheap
// clause is in under theory_axioms=some.
enum {
  TA_VNEED_GROUP, TA_VNEED_MUL, TA_VNEED_ABS, TA_VNEED_DIV, TA_VNEED_QUOT, TA_VNEED_INT,
  TA_VNEED_FLOOR, TA_VNEED_CEIL, TA_VNEED_TRUNC, TA_VNEED_COUNT
};

typedef struct TaVampireAxiom {
  TaAxiom axiom;
  u8      cheap;
} TaVampireAxiom;

static const TaVampireAxiom k_ta_vampire_axioms[] = {
  {{"sum_commutative", TA_VNEED_GROUP, "! [X,Y] : {sum}(X,Y) = {sum}(Y,X)"}, 0},
  {{"sum_associative", TA_VNEED_GROUP, "! [X,Y,Z] : {sum}(X,{sum}(Y,Z)) = {sum}({sum}(X,Y),Z)"}, 0},
  {{"sum_zero", TA_VNEED_GROUP, "! [X] : {sum}(X,{0}) = X"}, 0},
  {{"neg_sum", TA_VNEED_GROUP, "! [X,Y] : {neg}({sum}(X,Y)) = {sum}({neg}(Y),{neg}(X))"}, 0},
  {{"sum_neg", TA_VNEED_GROUP, "! [X] : {sum}(X,{neg}(X)) = {0}"}, 0},
  {{"less_irreflexive", TA_VNEED_GROUP, "! [X] : ~ {lt}(X,X)"}, 1},
  {{"less_transitive", TA_VNEED_GROUP, "! [X,Y,Z] : (~ {lt}(X,Y) | ~ {lt}(Y,Z) | {lt}(X,Z))"}, 1},
  {{"less_total", TA_VNEED_GROUP, "! [X,Y] : ({lt}(X,Y) | {lt}(Y,X) | X = Y)"}, 1},
  {{"less_sum", TA_VNEED_GROUP, "! [X,Y,Z] : (~ {lt}(X,Y) | {lt}({sum}(X,Z),{sum}(Y,Z)))"}, 0},
  {{"less_successor", TA_VNEED_GROUP, "! [X,Y] : ({lt}(X,Y) | {lt}(Y,{sum}(X,{1})))"}, 0},
  {{"neg_neg", TA_VNEED_GROUP, "! [X] : {neg}({neg}(X)) = X"}, 0},
  {{"product_commutative", TA_VNEED_MUL, "! [X,Y] : {mul}(X,Y) = {mul}(Y,X)"}, 0},
  {{"product_associative", TA_VNEED_MUL, "! [X,Y,Z] : {mul}(X,{mul}(Y,Z)) = {mul}({mul}(X,Y),Z)"}, 0},
  {{"product_one", TA_VNEED_MUL, "! [X] : {mul}(X,{1}) = X"}, 0},
  {{"product_zero", TA_VNEED_MUL, "! [X] : {mul}(X,{0}) = {0}"}, 0},
  {{"distributive", TA_VNEED_MUL,
    "! [X,Y,Z] : {mul}(X,{sum}(Y,Z)) = {sum}({mul}(X,Y),{mul}(X,Z))"}, 0},
  {{"product_cancel", TA_VNEED_MUL,
    "! [X,Y,Z,W] : (X = {0} | {mul}(X,Z) != Y | {mul}(X,W) != Y | Z = W)"}, 0},
  {{"abs_nonneg", TA_VNEED_ABS, "! [X] : (~ {lt}({0},X) | {abs}(X) = X)"}, 0},
  {{"abs_neg", TA_VNEED_ABS, "! [X] : (~ {lt}(X,{0}) | {abs}(X) = {neg}(X))"}, 0},
  {{"division_e", TA_VNEED_DIV,
    "! [X,Y] : (Y = {0} | X = {sum}({re}(X,Y),{mul}(Y,{qe}(X,Y))))"}, 0},
  {{"remainder_e_low", TA_VNEED_DIV, "! [X,Y] : (Y = {0} | ~ {lt}({re}(X,Y),{0}))"}, 0},
  {{"remainder_e_high", TA_VNEED_DIV,
    "! [X,Y] : (Y = {0} | ~ {lt}({sum}({abs}(Y),{neg}({1})),{re}(X,Y)))"}, 0},
  {{"quotient_nonzero", TA_VNEED_QUOT, "! [X] : (X = {0} | {quot}({1},X) != {0})"}, 0},
  {{"quotient_inverse", TA_VNEED_QUOT, "! [X,Y] : (X = {0} | {quot}({mul}(Y,X),X) = Y)"}, 0},
  {{"discrete", TA_VNEED_INT, "! [X,Y] : (~ {lt}(X,Y) | ~ {lt}(Y,{sum}(X,{1})))"}, 0},
  {{"floor_low", TA_VNEED_FLOOR, "! [X] : ~ {lt}(X,{floor}(X))"}, 0},
  {{"floor_high", TA_VNEED_FLOOR, "! [X] : {lt}({sum}(X,{neg}({1})),{floor}(X))"}, 0},
  {{"ceiling_high", TA_VNEED_CEIL, "! [X] : ~ {lt}({ceiling}(X),X)"}, 0},
  {{"ceiling_low", TA_VNEED_CEIL, "! [X] : {lt}({ceiling}(X),{sum}(X,{1}))"}, 0},
  {{"truncate_1", TA_VNEED_TRUNC, "! [X] : ({lt}(X,{0}) | ~ {lt}(X,{truncate}(X)))"}, 0},
  {{"truncate_2", TA_VNEED_TRUNC,
    "! [X] : ({lt}(X,{0}) | {lt}({sum}(X,{neg}({1})),{truncate}(X)))"}, 0},
  {{"truncate_3", TA_VNEED_TRUNC, "! [X] : (~ {lt}(X,{0}) | ~ {lt}({truncate}(X),X))"}, 0},
  {{"truncate_4", TA_VNEED_TRUNC,
    "! [X] : (~ {lt}(X,{0}) | {lt}({truncate}(X),{sum}(X,{1})))"}, 0},
};

// The placeholder of an axiom template and the operation it names.
static const struct {
  const char *key;
  int op;
} k_ta_keys[] = {
  {"sum", TA_SUM}, {"neg", TA_NEG}, {"abs", TA_ABS}, {"mul", TA_PROD}, {"lt", TA_LESS}, {"quot", TA_QUOT},
  {"qe", TA_QE}, {"re", TA_RE}, {"qt", TA_QT}, {"rt", TA_RT}, {"qf", TA_QF}, {"rf", TA_RF},
  {"floor", TA_FLOOR}, {"ceiling", TA_CEIL}, {"truncate", TA_TRUNC},
};
