// Polynomial evaluation (Vampire's ev=force and ev=cautious).
//
// Vampire's PolynomialEvaluationRule (Inferences/PolynomialEvaluation.cpp:
// 52-80) puts each argument of a literal in a normal form in two passes. The
// first reads the term bottom-up as a polynomial (Kernel/
// PolynomialNormalizer.cpp:83-383): a sum spreads, two monomials multiply to
// one, and a sum inside a product stays one factor. The second evaluates the
// result bottom-up (PolynomialEvaluation.cpp:235-440): like monomials are
// collected, numerals folded, and a numeral times a sum distributed. A term
// whose head is not arithmetic keeps its head, its arguments in normal form,
// and an operation on numerals is evaluated.
//
// Both passes work on shared objects: equal applications, products and sums
// are one object. The summands and factors are written in one of two orders.
// A lane that follows Vampire writes them by the age of the objects, as
// Vampire does (Lib/Perfect.hpp): the monomial built first stands first, and
// so does the factor built first, applications before variables before sums.
// The objects then live as long as the lane. It also writes a monomial with
// the coefficient c as the one-place symbol "c times" on the monomial
// (NumTraits::linMul), which no axiom about products can turn round. Every
// other lane writes the constant first, then by degree and atoms
// (fol_ar_tcmp), a coefficient as c * m, and -m when c is -1.

typedef u64 PnRef;   // the kind in the two high bits, the object or variable below

#define PN_VAR   (1ull << 62)
#define PN_SUM   (2ull << 62)
#define PN_KIND  (3ull << 62)
#define PN_DEPTH 1024u
#define PN_WORDS (1u << 24)   // the objects start afresh past this size

// The words of an object: a numeral's sort and value; an application's label
// and arguments; a product's factors, each with its power; a sum's sort and
// summands, the product above and the numeral below. A product's kind also
// tells its sort: Vampire keeps x of $int and x of $real apart, each with an
// age of its own.
enum { PN_O_NUM, PN_O_FUN, PN_O_SUM, PN_O_PROD };

typedef struct {
  u64 hash;
  u64 value;   // 1 + the evaluated object, or the label of "c times"
  u32 at, n;
  u8  kind;
} PnObj;

static struct {
  u64   *w;
  PnObj *o;
  u32   *tab;   // slot = object + 1
  u64   *s;     // the operands of the terms being read
  u32    nw, cw, no, co, ntab, ns, cs;
} g_pn;

// The sort a term stands at: one of $int, $rat and $real, a number of a sort
// not known, no number, or nothing known.
enum { PN_AT_NUMBER = FOL_AR_NSORTS, PN_AT_OTHER, PN_AT_UNKNOWN };

// 1 + the sort a variable of the clause stands at, 0 for no number.
typedef struct { u8 at[FOL_MAX_VAR]; } PnVars;

// A term read: one object, a product num * f1 * ... * fn, or a sum of n
// summands, its operands at g_pn.s[at..].
enum { PN_R_REF, PN_R_PROD, PN_R_SUM };
typedef struct { u8 kind, s; u32 num, at, n; } PnRes;

static Term pn_term(PnRef r, u32 depth);
static PnRef pn_eval(PnRef r, u32 depth);

static void pn_reset(u8 aged) {
  g_pn.nw = g_pn.no = g_pn.ns = 0u;
  g_pn_aged = aged;
  if (g_pn.tab != NULL) {
    memset(g_pn.tab, 0, (size_t)g_pn.ntab * sizeof *g_pn.tab);
  }
}

// --- the objects -------------------------------------------------------------

static u64 pn_mix(u64 x) {
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return x ^ (x >> 31);
}

// v with room for need > 0 elements, NULL on failure.
static void *pn_grow(void *v, u32 *cap, u64 need, size_t size) {
  if (need <= *cap) {
    return v;
  }
  u64 n = *cap == 0u ? 1024u : *cap;
  while (n < need) {
    n *= 2u;
  }
  void *p = n > UINT32_MAX ? NULL : fol_scratch_realloc(v, (size_t)n * size);
  if (p == NULL) {
    g_fol_ar_fail = 1u;
  } else {
    *cap = (u32)n;
  }
  return p;
}

static void pn_push(u64 x) {
  u64 *s = (u64 *)pn_grow(g_pn.s, &g_pn.cs, (u64)g_pn.ns + 1u, sizeof *s);
  if (s != NULL) {
    g_pn.s = s;
    s[g_pn.ns++] = x;
  }
}

static u8 pn_rehash(void) {
  u32  n = g_pn.ntab == 0u ? 4096u : 2u * g_pn.ntab;
  u32 *t = (u32 *)fol_scratch_realloc(g_pn.tab, (size_t)n * sizeof *t);
  if (t == NULL) {
    g_fol_ar_fail = 1u;
    return 0u;
  }
  memset(t, 0, (size_t)n * sizeof *t);
  g_pn.tab = t;
  g_pn.ntab = n;
  for (u32 i = 0u; i < g_pn.no; i++) {
    u32 h = (u32)g_pn.o[i].hash & (n - 1u);
    while (t[h] != 0u) {
      h = (h + 1u) & (n - 1u);
    }
    t[h] = i + 1u;
  }
  return 1u;
}

// The object of these words, which lie outside g_pn.w.
static u32 pn_intern(u8 kind, const u64 *w, u32 n) {
  if (g_fol_ar_fail || (2u * (g_pn.no + 1u) > g_pn.ntab && !pn_rehash())) {
    return 0u;
  }
  u64 hash = kind + 1u;
  for (u32 i = 0u; i < n; i++) {
    hash = pn_mix(hash ^ w[i]);
  }
  u32 h = (u32)hash & (g_pn.ntab - 1u);
  for (; g_pn.tab[h] != 0u; h = (h + 1u) & (g_pn.ntab - 1u)) {
    const PnObj *o = &g_pn.o[g_pn.tab[h] - 1u];
    if (o->hash == hash && o->kind == kind && o->n == n &&
        memcmp(g_pn.w + o->at, w, (size_t)n * sizeof *w) == 0) {
      return g_pn.tab[h] - 1u;
    }
  }
  u64 *words = (u64 *)pn_grow(g_pn.w, &g_pn.cw, (u64)g_pn.nw + n + 1u, sizeof *words);
  if (words == NULL) {
    return 0u;
  }
  g_pn.w = words;
  PnObj *objs = (PnObj *)pn_grow(g_pn.o, &g_pn.co, (u64)g_pn.no + 1u, sizeof *objs);
  if (objs == NULL) {
    return 0u;
  }
  g_pn.o = objs;
  if (n > 0u) {
    memcpy(g_pn.w + g_pn.nw, w, (size_t)n * sizeof *w);
  }
  g_pn.o[g_pn.no] = (PnObj){hash, 0u, g_pn.nw, n, kind};
  g_pn.nw += n;
  g_pn.tab[h] = g_pn.no + 1u;
  return g_pn.no++;
}

static u64 pn_word(u32 obj, u32 i) {
  return g_pn.w[g_pn.o[obj].at + i];
}

static u32 pn_num(const FolArNum *x) {
  u64 w[5] = {(u64)x->s, (u64)x->n, (u64)(x->n >> 64), (u64)x->d, (u64)(x->d >> 64)};
  return pn_intern(PN_O_NUM, w, 5u);
}

static FolArNum pn_value(u32 num) {
  if (g_fol_ar_fail) {
    return (FolArNum){0, 1, 1};
  }
  const u64  *w = g_pn.w + g_pn.o[num].at;
  fol_ar_i128 high = (fol_ar_i128)1 << 64;
  return (FolArNum){(int)w[0], (i64)w[2] * high + (fol_ar_i128)w[1], (i64)w[4] * high + (fol_ar_i128)w[3]};
}

static u8 pn_is_one(u32 num) {
  FolArNum x = pn_value(num);
  return x.n == 1 && x.d == 1;
}

static u32 pn_mul_num(u32 a, u32 b) {
  FolArNum x = pn_value(a), y = pn_value(b), r;
  return fol_ar_mul(&x, &y, &r) ? pn_num(&r) : 0u;
}

// --- the order ---------------------------------------------------------------

static int pn_cmp(PnRef a, PnRef b, u32 depth) {
  if (a == b) {
    return 0;
  }
  if (g_pn_aged || depth > PN_DEPTH) {
    return a < b ? -1 : 1;
  }
  u8 va = (a & PN_KIND) == PN_VAR, vb = (b & PN_KIND) == PN_VAR;
  if (va != vb) {
    return (TAG_FVR < TAG_CTR) == va ? -1 : 1;
  }
  if (va) {
    return a < b ? -1 : 1;
  }
  if ((a & PN_KIND) != 0u || (b & PN_KIND) != 0u) {
    Term x = pn_term(a, 0u), y = pn_term(b, 0u);
    return x == 0 || y == 0 ? 0 : fol_ar_tcmp(x, y, 0u);
  }
  u32 oa = (u32)a, ob = (u32)b, na = g_pn.o[oa].n, nb = g_pn.o[ob].n;
  if (pn_word(oa, 0u) != pn_word(ob, 0u) || na != nb) {
    u64 la = pn_word(oa, 0u), lb = pn_word(ob, 0u);
    return la != lb ? (la < lb ? -1 : 1) : na < nb ? -1 : 1;
  }
  for (u32 i = 1u; i < na; i++) {
    int c = pn_cmp(pn_word(oa, i), pn_word(ob, i), depth + 1u);
    if (c != 0) {
      return c;
    }
  }
  return 0;
}

static u64 pn_degree(u32 prod) {
  u64 d = 0u;
  for (u32 i = 1u; i < g_pn.o[prod].n; i += 2u) {
    d += pn_word(prod, i);
  }
  return d;
}

static int pn_cmp_prod(u32 a, u32 b) {
  if (a == b || g_pn_aged) {
    return a == b ? 0 : a < b ? -1 : 1;
  }
  u64 da = pn_degree(a), db = pn_degree(b);
  if (da != db) {
    return da < db ? -1 : 1;
  }
  u32 i = 0u, j = 0u;
  u64 pi = 0u, pj = 0u;
  for (u64 k = 0u; k < da; k++) {
    int c = pn_cmp(pn_word(a, i), pn_word(b, j), 0u);
    if (c != 0) {
      return c;
    }
    if (++pi == pn_word(a, i + 1u)) {
      i += 2u;
      pi = 0u;
    }
    if (++pj == pn_word(b, j + 1u)) {
      j += 2u;
      pj = 0u;
    }
  }
  return 0;
}

// Sorts the n entries of width words at g_pn.s[at..]: summands by their
// product, factors (with their power, when width is 2) by themselves.
static void pn_sort(u32 at, u32 n, u32 width, u8 summands) {
  for (u32 i = 1u; i < n; i++) {
    u64 x[2] = {g_pn.s[at + width * i], width == 2u ? g_pn.s[at + 2u * i + 1u] : 0u};
    u32 j = i;
    for (; j > 0u; j--) {
      u64 y = g_pn.s[at + width * (j - 1u)];
      if ((summands ? pn_cmp_prod((u32)(y >> 32), (u32)(x[0] >> 32)) : pn_cmp(y, x[0], 0u)) <= 0) {
        break;
      }
      memcpy(g_pn.s + at + width * j, g_pn.s + at + width * (j - 1u), width * sizeof(u64));
    }
    memcpy(g_pn.s + at + width * j, x, width * sizeof(u64));
  }
}

// --- reading a term ----------------------------------------------------------

// The product of the n factors of sort s at g_pn.s[at..].
static u32 pn_prod(u32 at, u32 n, u8 s) {
  pn_sort(at, n, 1u, 0u);
  u32 base = g_pn.ns;
  for (u32 i = 0u; i < n && !g_fol_ar_fail;) {
    u64 f = g_pn.s[at + i];
    u32 k = i;
    while (i < n && g_pn.s[at + i] == f) {
      i++;
    }
    pn_push(f);
    pn_push(i - k);
  }
  u32 prod = pn_intern((u8)(PN_O_PROD + s), g_pn.s + base, g_pn.ns - base);
  g_pn.ns = base;
  return prod;
}

// The sum of the n summands at g_pn.s[at..].
static PnRef pn_sum(u32 at, u32 n, u8 s) {
  pn_sort(at, n, 1u, 1u);
  u32 base = g_pn.ns;
  pn_push(s);
  for (u32 i = 0u; i < n; i++) {
    pn_push(g_pn.s[at + i]);
  }
  u32 sum = pn_intern(PN_O_SUM, g_pn.s + base, g_pn.ns - base);
  g_pn.ns = base;
  return PN_SUM | sum;
}

static u64 pn_summand(const PnRes *x) {
  u64 prod = pn_prod(x->at, x->n, x->s);
  return (prod << 32) | x->num;
}

// A read term as one object. Vampire keeps a lone x as the sum 1 * x until
// it evaluates, which counts as a change (evaluate returns another object).
static PnRef pn_seal(const PnRes *x) {
  if (g_fol_ar_fail) {
    return 0u;
  }
  if (x->kind == PN_R_REF || (!g_pn_aged && x->kind == PN_R_PROD && x->n == 1u && pn_is_one(x->num))) {
    return g_pn.s[x->at];
  }
  if (x->kind == PN_R_SUM) {
    return pn_sum(x->at, x->n, x->s);
  }
  u64 m = pn_summand(x);
  u32 base = g_pn.ns;
  pn_push(m);
  PnRef r = g_fol_ar_fail ? 0u : pn_sum(base, 1u, x->s);
  g_pn.ns = base;
  return r;
}

// a + b (normalizeAdd): a product added to a sum goes last on either side.
static void pn_plus(PnRes *a, const PnRes *b) {
  if (a->kind == PN_R_SUM && b->kind == PN_R_SUM) {
    a->n += b->n;
    return;
  }
  u64 l = a->kind == PN_R_PROD ? pn_summand(a) : 0u;
  u64 r = b->kind == PN_R_PROD ? pn_summand(b) : 0u;
  if (g_fol_ar_fail) {
    return;
  }
  if (a->kind == PN_R_SUM) {
    g_pn.ns = a->at + a->n;
    pn_push(r);
    a->n++;
  } else if (b->kind == PN_R_SUM) {
    memmove(g_pn.s + a->at, g_pn.s + b->at, (size_t)b->n * sizeof(u64));
    g_pn.ns = a->at + b->n;
    pn_push(l);
    a->n = b->n + 1u;
  } else {
    g_pn.ns = a->at;
    pn_push(l);
    pn_push(r);
    a->n = 2u;
  }
  a->kind = PN_R_SUM;
}

// Two numerals multiplied count as a simplification (normalizeMul); without
// the sums 1 * x to tell, so does a factor 1.
static u8 pn_folds(u32 a, u8 a_alone, u32 b, u8 b_alone) {
  u8 one_a = pn_is_one(a), one_b = pn_is_one(b);
  return (!one_a && !one_b) || (!g_pn_aged && ((a_alone && one_a) || (b_alone && one_b)));
}

// c * a.
static void pn_times(const FolArNum *c, PnRes *a, u8 *folded) {
  u32 num = pn_num(c);
  if (a->kind == PN_R_PROD) {
    *folded |= pn_folds(num, 1u, a->num, a->n == 0u);
    a->num = pn_mul_num(num, a->num);
    return;
  }
  PnRef r = pn_seal(a);
  g_pn.ns = a->at;
  pn_push(r);
  *a = (PnRes){PN_R_PROD, a->s, num, a->at, 1u};
}

// a * b (normalizeMul), the operands of b right behind those of a.
static void pn_product(PnRes *a, const PnRes *b, u8 *folded) {
  if (a->kind == PN_R_PROD && b->kind == PN_R_PROD) {
    *folded |= pn_folds(a->num, a->n == 0u, b->num, b->n == 0u);
    a->num = pn_mul_num(a->num, b->num);
    a->n += b->n;
    return;
  }
  PnRef l = a->kind == PN_R_SUM ? pn_seal(a) : 0u;
  PnRef r = b->kind == PN_R_SUM ? pn_seal(b) : 0u;
  if (g_fol_ar_fail) {
    return;
  }
  if (a->kind == PN_R_PROD) {
    g_pn.ns = a->at + a->n;
    pn_push(r);
    a->n++;
  } else if (b->kind == PN_R_PROD) {
    memmove(g_pn.s + a->at, g_pn.s + b->at, (size_t)b->n * sizeof(u64));
    g_pn.ns = a->at + b->n;
    pn_push(l);
    a->n = b->n + 1u;
    a->num = b->num;
  } else {
    g_pn.ns = a->at;
    pn_push(l);
    pn_push(r);
    a->n = 2u;
    a->num = pn_num(&(FolArNum){a->s, 1, 1});
  }
  a->kind = PN_R_PROD;
}

// The sort of the values of an operation.
static u8 pn_result(const FolArSym *y) {
  switch ((FolArOp)y->op) {
    case FOL_AR_TOINT:  return FOL_AR_INT;
    case FOL_AR_TORAT:  return FOL_AR_RAT;
    case FOL_AR_TOREAL: return FOL_AR_REAL;
    default:            return y->s;
  }
}

// The sort t stands at, looked up where its place does not tell.
static u8 pn_at(Term t, u8 at, const PnVars *vars) {
  if (at != PN_AT_UNKNOWN && at != PN_AT_NUMBER) {
    return at;
  }
  u32 lab = term_ext(t), sort = 0u;
  if (term_tag(t) == TAG_FVR) {
    sort = lab < FOL_MAX_VAR ? vars->at[lab] : 0u;
  } else {
    const FolArSym *y = fol_ar_sym_of(t);
    sort = y == NULL                     ? (u32)(fol_number_sorts(lab) >> FOL_NUM_VALUE) & 3u
           : y->kind == FOL_AR_K_OP ? pn_result(y) + 1u
                                    : y->s + 1u;
    if (sort == 0u && at == PN_AT_UNKNOWN && fol_head_sort(lab) == FOL_LAB_EQ) {
      return PN_AT_NUMBER;
    }
  }
  return sort != 0u ? (u8)(sort - 1u) : at == PN_AT_NUMBER ? PN_AT_NUMBER : PN_AT_OTHER;
}

static u8 pn_arg_at(Term t, u32 i, const PnVars *vars) {
  const FolArSym *y = fol_ar_sym_of(t);
  if (y != NULL && y->kind == FOL_AR_K_OP) {
    return y->s;
  }
  u32 lab = term_ext(t);
  if (fol_label_is_eq(lab)) {
    u8 at = lab != FOL_LAB_EQ ? PN_AT_OTHER : pn_at(term_ctr_at(t, 0u), PN_AT_NUMBER, vars);
    return at == PN_AT_NUMBER ? pn_at(term_ctr_at(t, 1u), PN_AT_NUMBER, vars) : at;
  }
  u64 sorts = fol_number_sorts(lab);
  if ((sorts & FOL_NUM_DECLARED) == 0u || i >= FOL_NUM_ARGS) {
    return fol_sorted() ? PN_AT_UNKNOWN : PN_AT_NUMBER;
  }
  u32 sort = (u32)(sorts >> (2u * i)) & 3u;
  return sort != 0u ? (u8)(sort - 1u) : PN_AT_OTHER;
}

// Marks the variables that stand where a number does.
static void pn_see_vars(Term t, u8 at, PnVars *vars, u32 depth) {
  u32 v = term_ext(t);
  if (term_tag(t) == TAG_FVR && at <= PN_AT_NUMBER && v < FOL_MAX_VAR &&
      (vars->at[v] == 0u || vars->at[v] == PN_AT_NUMBER + 1u)) {
    vars->at[v] = (u8)(at + 1u);
  }
  for (u32 i = 0u; term_tag(t) == TAG_CTR && depth < PN_DEPTH && i < term_ctr_n(t); i++) {
    pn_see_vars(term_ctr_at(t, i), pn_arg_at(t, i, vars), vars, depth + 1u);
  }
}

static u8 pn_poly_op(const FolArSym *y, u32 n) {
  if (y == NULL || y->kind != FOL_AR_K_OP) {
    return 0u;
  }
  if (n == 1u) {
    return y->op == FOL_AR_NEG || y->op == FOL_AR_SCALE;
  }
  return n == 2u && (y->op == FOL_AR_SUM || y->op == FOL_AR_PROD ||
                     (y->op == FOL_AR_QUOT && y->s != FOL_AR_INT));
}

// t, standing at sort at, as a polynomial (normalizeNumSort).
static PnRes pn_read(Term t, u8 at, const PnVars *vars, u8 *folded, u32 depth) {
  PnRes out = {PN_R_REF, 0u, 0u, g_pn.ns, 1u};
  if (g_fol_ar_fail || depth > PN_DEPTH || (term_tag(t) != TAG_CTR && term_tag(t) != TAG_FVR)) {
    g_fol_ar_fail = 1u;
    return out;
  }
  at = pn_at(t, at, vars);
  if (term_tag(t) == TAG_FVR) {
    pn_push(PN_VAR | term_ext(t));
  } else {
    const FolArSym *y = fol_ar_sym_of(t);
    u8              own = y != NULL && (at > FOL_AR_REAL || at == y->s);
    u32             n = term_ctr_n(t);
    if (own && y->kind == FOL_AR_K_NUM) {
      return (PnRes){PN_R_PROD, y->s, pn_num(&g_fol_ar_num[y->num]), out.at, 0u};
    }
    PnRes  in[4];
    PnRes *a = n <= 4u ? in : (PnRes *)malloc((size_t)n * sizeof *a);
    g_fol_ar_fail |= a == NULL;
    for (u32 i = 0u; i < n && !g_fol_ar_fail; i++) {
      a[i] = pn_read(term_ctr_at(t, i), pn_arg_at(t, i, vars), vars, folded, depth + 1u);
    }
    u8 done = 0u;
    if (own && !g_fol_ar_fail && pn_poly_op(y, n)) {
      a[0].s = y->s;
      done = 1u;
      switch ((FolArOp)y->op) {
        case FOL_AR_SUM:
          pn_plus(&a[0], &a[1]);
          break;
        case FOL_AR_PROD:
          pn_product(&a[0], &a[1], folded);
          break;
        case FOL_AR_NEG:
          pn_times(&(FolArNum){y->s, -1, 1}, &a[0], folded);
          break;
        case FOL_AR_SCALE:
          pn_times(&g_fol_ar_scale[y->num], &a[0], folded);
          break;
        default: {
          FolArNum d = {y->s, 0, 1}, inv;
          if (a[1].kind == PN_R_PROD && a[1].n == 0u) {
            d = pn_value(a[1].num);
          }
          done = d.n != 0 && fol_ar_make(d.s, d.d, d.n, &inv);
          if (done) {
            pn_times(&inv, &a[0], folded);
          }
          break;
        }
      }
    }
    if (done) {
      out = a[0];
    } else if (!g_fol_ar_fail) {
      u32 base = g_pn.ns;
      pn_push(term_ext(t));
      for (u32 i = 0u; i < n; i++) {
        pn_push(pn_seal(&a[i]));
      }
      u32 app = pn_intern(PN_O_FUN, g_pn.s + base, n + 1u);
      g_pn.ns = out.at;
      pn_push(app);
    }
    if (a != in) {
      free(a);
    }
    if (done) {
      return out;
    }
  }
  if (at != PN_AT_OTHER) {
    out.kind = PN_R_PROD;
    out.s = at;
    out.num = pn_num(&(FolArNum){at, 1, 1});
  }
  return out;
}

// --- evaluating --------------------------------------------------------------

// Whether r is a numeral of sort s.
static u8 pn_numeral(PnRef r, u8 s, FolArNum *x) {
  u32 o = (u32)r;
  if ((r & PN_KIND) != PN_SUM || g_pn.o[o].n != 2u || pn_word(o, 0u) != s ||
      g_pn.o[pn_word(o, 1u) >> 32].n != 0u) {
    return 0u;
  }
  *x = pn_value((u32)pn_word(o, 1u));
  return 1u;
}

static PnRef pn_constant(const FolArNum *x) {
  PnRes r = {PN_R_PROD, (u8)x->s, pn_num(x), g_pn.ns, 0u};
  return pn_seal(&r);
}

// The value of the operation lab on the n evaluated arguments at
// g_pn.s[at..] (Inferences/FunctionEvaluation.hpp).
static u8 pn_apply(u32 lab, u32 at, u32 n, PnRef *out) {
  const FolArSym *y = fol_arith_symbol(lab) ? &g_fol_ar_sym[lab] : NULL;
  if (y == NULL || y->kind != FOL_AR_K_OP || !fol_ar_is_fun((FolArOp)y->op) || n == 0u || n > 2u) {
    return 0u;
  }
  FolArNum a[2], v;
  u8       known[2] = {pn_numeral(g_pn.s[at], y->s, &a[0]), n < 2u || pn_numeral(g_pn.s[at + 1u], y->s, &a[1])};
  if (n == 2u && y->s == FOL_AR_INT && y->op >= FOL_AR_QE && y->op <= FOL_AR_RF && known[1] &&
      a[1].n == 1 && a[1].d == 1) {
    *out = y->op <= FOL_AR_QF ? g_pn.s[at] : pn_constant(&(FolArNum){y->s, 0, 1});
    return 1u;
  }
  if (!known[0] || !known[1] || !g_fol_ar_hooks.value((FolArOp)y->op, y->s, a, &v)) {
    return 0u;
  }
  *out = pn_constant(&v);
  return 1u;
}

// Appends the summand m with its factors evaluated (simplifyMonom), a
// numeral times a sum distributed.
static void pn_eval_summand(u64 m, u8 s, u32 depth) {
  u32      prod = (u32)(m >> 32), base = g_pn.ns;
  FolArNum c = pn_value((u32)m);
  for (u32 i = 0u; i < g_pn.o[prod].n && !g_fol_ar_fail; i += 2u) {
    u64   power = pn_word(prod, i + 1u);
    PnRef e = pn_eval(pn_word(prod, i), depth);
    u32   o = (u32)e;
    if ((e & PN_KIND) != PN_SUM || g_pn.o[o].n != 2u) {
      pn_push(e);
      pn_push(power);
      continue;
    }
    u64      in = pn_word(o, 1u);
    FolArNum k = pn_value((u32)in);
    for (u64 j = 0u; j < power && !g_fol_ar_fail && !(k.n == 1 && k.d == 1); j++) {
      FolArNum p;
      if (fol_ar_mul(&c, &k, &p)) {
        c = p;
      }
    }
    u32 q = (u32)(in >> 32);
    for (u32 j = 0u; j < g_pn.o[q].n; j += 2u) {
      pn_push(pn_word(q, j));
      pn_push(pn_word(q, j + 1u) * power);
    }
  }
  if (g_fol_ar_fail) {
    return;
  }
  u32 n = (g_pn.ns - base) / 2u, k = 0u;
  pn_sort(base, n, 2u, 0u);
  for (u32 i = 0u; i < n; i++) {
    if (k > 0u && g_pn.s[base + 2u * (k - 1u)] == g_pn.s[base + 2u * i]) {
      g_pn.s[base + 2u * k - 1u] += g_pn.s[base + 2u * i + 1u];
    } else {
      g_pn.s[base + 2u * k] = g_pn.s[base + 2u * i];
      g_pn.s[base + 2u * k + 1u] = g_pn.s[base + 2u * i + 1u];
      k++;
    }
  }
  if (c.n == 0) {
    g_pn.ns = base;
    return;
  }
  u64 f = k == 1u && g_pn.s[base + 1u] == 1u ? g_pn.s[base] : 0u;
  if ((f & PN_KIND) == PN_SUM) {
    g_pn.ns = base;
    for (u32 i = 1u; i < g_pn.o[(u32)f].n && !g_fol_ar_fail; i++) {
      u64      in = pn_word((u32)f, i);
      FolArNum x = pn_value((u32)in), p;
      if (fol_ar_mul(&x, &c, &p)) {
        pn_push((in & ~0xFFFFFFFFull) | pn_num(&p));
      }
    }
    return;
  }
  u64 q = pn_intern((u8)(PN_O_PROD + s), g_pn.s + base, 2u * k);
  g_pn.ns = base;
  pn_push((q << 32) | pn_num(&c));
}

static PnRef pn_eval_sum(u32 sum, u32 depth) {
  for (u32 i = 1u; i < g_pn.o[sum].n; i++) {
    u32 prod = (u32)(pn_word(sum, i) >> 32);
    for (u32 j = 0u; j < g_pn.o[prod].n && !g_fol_ar_fail; j += 2u) {
      pn_eval(pn_word(prod, j), depth);
    }
  }
  u8  s = (u8)pn_word(sum, 0u);
  u32 base = g_pn.ns;
  for (u32 i = 1u; i < g_pn.o[sum].n && !g_fol_ar_fail; i++) {
    pn_eval_summand(pn_word(sum, i), s, depth);
  }
  if (g_fol_ar_fail) {
    return 0u;
  }
  u32 n = g_pn.ns - base, k = 0u;
  pn_sort(base, n, 1u, 1u);
  for (u32 i = 0u; i < n && !g_fol_ar_fail;) {
    u64      m = g_pn.s[base + i++];
    FolArNum c = pn_value((u32)m), r;
    while (i < n && g_pn.s[base + i] >> 32 == m >> 32) {
      FolArNum x = pn_value((u32)g_pn.s[base + i++]);
      if (fol_ar_add(&c, &x, &r)) {
        c = r;
      }
    }
    if (c.n != 0) {
      g_pn.s[base + k++] = (m & ~0xFFFFFFFFull) | pn_num(&c);
    }
  }
  if (k == 0u) {
    return pn_constant(&(FolArNum){s, 0, 1});
  }
  u32 q = (u32)(g_pn.s[base] >> 32);
  if (k == 1u && !g_fol_ar_fail && pn_is_one((u32)g_pn.s[base]) && g_pn.o[q].n == 2u &&
      pn_word(q, 1u) == 1u) {
    return pn_word(q, 0u);
  }
  return pn_sum(base, k, s);
}

static PnRef pn_eval(PnRef r, u32 depth) {
  if (g_fol_ar_fail || (r & PN_KIND) == PN_VAR) {
    return r;
  }
  if (depth > PN_DEPTH) {
    g_fol_ar_fail = 1u;
    return r;
  }
  u32 o = (u32)r, base = g_pn.ns;
  if (g_pn.o[o].value != 0u) {
    return g_pn.o[o].value - 1u;
  }
  PnRef out = 0u;
  if ((r & PN_KIND) == PN_SUM) {
    out = pn_eval_sum(o, depth + 1u);
  } else {
    u32 n = g_pn.o[o].n;
    pn_push(pn_word(o, 0u));
    for (u32 i = 1u; i < n; i++) {
      pn_push(pn_eval(pn_word(o, i), depth + 1u));
    }
    if (!g_fol_ar_fail && !pn_apply((u32)g_pn.s[base], base + 1u, n - 1u, &out)) {
      out = pn_intern(PN_O_FUN, g_pn.s + base, n);
    }
  }
  g_pn.ns = base;
  if (g_fol_ar_fail) {
    return r;
  }
  g_pn.o[o].value = out + 1u;
  return out;
}

// --- writing the term --------------------------------------------------------

static Term pn_scaled(u32 num, Term t) {
  FolArNum c = pn_value(num);
  if (t == 0 || (c.n == 1 && c.d == 1)) {
    return t;
  }
  if (g_pn_aged && g_fol_ar_hooks.scale != NULL) {
    if (g_pn.o[num].value == 0u) {
      g_pn.o[num].value = g_fol_ar_hooks.scale(&c);
    }
    return g_pn.o[num].value == 0u ? 0 : term_new_ctr((u32)g_pn.o[num].value, &t, 1u);
  }
  return c.n == -1 && c.d == 1 ? fol_ar_app(FOL_AR_NEG, c.s, t, 0)
                               : fol_ar_app(FOL_AR_PROD, c.s, fol_ar_num_term(&c), t);
}

static Term pn_summand_term(u64 m, u32 depth) {
  u32 prod = (u32)(m >> 32);
  if (g_pn.o[prod].n == 0u) {
    FolArNum c = pn_value((u32)m);
    return fol_ar_num_term(&c);
  }
  int  s = pn_value((u32)m).s;
  Term t = 0;
  for (u32 i = g_pn.o[prod].n; i > 0u; i -= 2u) {
    Term f = pn_term(pn_word(prod, i - 2u), depth);
    for (u64 k = pn_word(prod, i - 1u); k > 0u && f != 0; k--) {
      t = t == 0 ? f : fol_ar_app(FOL_AR_PROD, s, f, t);
      f = t == 0 ? 0 : f;
    }
    if (f == 0) {
      return 0;
    }
  }
  return pn_scaled((u32)m, t);
}

// 0 when a label is missing.
static Term pn_term(PnRef r, u32 depth) {
  if (depth > PN_DEPTH) {
    return 0;
  }
  u32 o = (u32)r, n = (r & PN_KIND) == PN_VAR ? 0u : g_pn.o[o].n - 1u;
  if ((r & PN_KIND) == PN_VAR) {
    return term_new_fvr(o);
  }
  if ((r & PN_KIND) == PN_SUM) {
    int  s = (int)pn_word(o, 0u);
    Term t = 0;
    for (u32 i = n; i > 0u; i--) {
      Term m = pn_summand_term(pn_word(o, i), depth + 1u);
      t = m == 0 ? 0 : t == 0 ? m : fol_ar_app(FOL_AR_SUM, s, m, t);
      if (t == 0) {
        return 0;
      }
    }
    return t;
  }
  Term  in[8];
  Term *kid = n <= 8u ? in : (Term *)malloc((size_t)n * sizeof *kid);
  u8    ok = kid != NULL;
  for (u32 i = 0u; ok && i < n; i++) {
    kid[i] = pn_term(pn_word(o, i + 1u), depth + 1u);
    ok = kid[i] != 0;
  }
  Term t = ok ? term_new_ctr((u32)pn_word(o, 0u), kid, n) : 0;
  if (kid != in) {
    free(kid);
  }
  return t;
}

static u8 pn_is(PnRef r, Term t, u32 depth);

static u8 pn_is_op(Term t, FolArOp op, int s) {
  const FolArSym *y = fol_ar_sym_of(t);
  return y != NULL && y->kind == FOL_AR_K_OP && y->op == op && y->s == s;
}

// Whether t is the summand m written out.
static u8 pn_is_summand(u64 m, Term t, u32 depth) {
  u32             prod = (u32)(m >> 32), n = g_pn.o[prod].n;
  FolArNum        c = pn_value((u32)m);
  const FolArNum *k = fol_ar_num_of(t);
  if (n == 0u) {
    return k != NULL && fol_ar_num_same(k, &c);
  }
  if (c.n != 1 || c.d != 1) {
    if (g_pn_aged && g_fol_ar_hooks.scale != NULL) {
      if (!pn_is_op(t, FOL_AR_SCALE, c.s) || !fol_ar_num_same(&g_fol_ar_scale[fol_ar_sym_of(t)->num], &c)) {
        return 0u;
      }
      t = term_ctr_at(t, 0u);
    } else if (c.n == -1 && c.d == 1) {
      if (!pn_is_op(t, FOL_AR_NEG, c.s)) {
        return 0u;
      }
      t = term_ctr_at(t, 0u);
    } else {
      k = pn_is_op(t, FOL_AR_PROD, c.s) ? fol_ar_num_of(term_ctr_at(t, 0u)) : NULL;
      if (k == NULL || !fol_ar_num_same(k, &c)) {
        return 0u;
      }
      t = term_ctr_at(t, 1u);
    }
  }
  for (u32 i = 0u; i < n; i += 2u) {
    for (u64 p = pn_word(prod, i + 1u); p > 0u; p--) {
      u8 last = i + 2u == n && p == 1u;
      if ((!last && !pn_is_op(t, FOL_AR_PROD, c.s)) ||
          !pn_is(pn_word(prod, i), last ? t : term_ctr_at(t, 0u), depth)) {
        return 0u;
      }
      t = last ? t : term_ctr_at(t, 1u);
    }
  }
  return 1u;
}

// Whether t is the object r written out.
static u8 pn_is(PnRef r, Term t, u32 depth) {
  u32 o = (u32)r;
  if (depth > PN_DEPTH) {
    return 0u;
  }
  if ((r & PN_KIND) == PN_VAR) {
    return term_tag(t) == TAG_FVR && term_ext(t) == o;
  }
  u32 n = g_pn.o[o].n - 1u;
  if ((r & PN_KIND) == PN_SUM) {
    int s = (int)pn_word(o, 0u);
    for (u32 i = 1u; i < n; i++) {
      if (!pn_is_op(t, FOL_AR_SUM, s) || !pn_is_summand(pn_word(o, i), term_ctr_at(t, 0u), depth + 1u)) {
        return 0u;
      }
      t = term_ctr_at(t, 1u);
    }
    return pn_is_summand(pn_word(o, n), t, depth + 1u);
  }
  if (term_tag(t) != TAG_CTR || term_ext(t) != (u32)pn_word(o, 0u) || term_ctr_n(t) != n) {
    return 0u;
  }
  for (u32 i = 0u; i < n; i++) {
    if (!pn_is(pn_word(o, i + 1u), term_ctr_at(t, i), depth + 1u)) {
      return 0u;
    }
  }
  return 1u;
}

// --- the rule ----------------------------------------------------------------

// t at sort at in normal form, t itself when that is t or on failure.
// *simpler: more happened than writing it in order.
static Term pn_normal(Term t, u8 at, const PnVars *vars, u8 *simpler) {
  g_fol_ar_fail = 0u;
  g_pn.ns = 0u;
  u8    folded = 0u;
  PnRes x = pn_read(t, at, vars, &folded, 0u);
  PnRef read = pn_seal(&x), value = pn_eval(read, 0u);
  Term  r = t;
  if (!g_fol_ar_fail && !pn_is(value, t, 0u)) {
    r = pn_term(value, 0u);
  }
  if (g_fol_ar_fail || r == 0) {
    g_fol_ar_fail = 0u;
    return t;
  }
  *simpler |= (folded || value != read) && (g_pn_aged || r != t);
  return r;
}

static u8 pn_has_op(Term t, u32 depth) {
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) == 0u || depth > PN_DEPTH) {
    return 0u;
  }
  const FolArSym *y = fol_ar_sym_of(t);
  if (y != NULL && y->kind == FOL_AR_K_OP && fol_ar_is_fun((FolArOp)y->op)) {
    return 1u;
  }
  for (u32 i = 0u; i < term_ctr_n(t); i++) {
    if (pn_has_op(term_ctr_at(t, i), depth + 1u)) {
      return 1u;
    }
  }
  return 0u;
}

// c with the arguments of its literals in normal form, NULL when that is c.
// Under require_reduction a literal changes only when some argument became
// simpler (PolynomialEvaluation.cpp:57-78).
static FolClause *fol_ar_polyeval(const FolClause *c, u8 require_reduction) {
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  if (g_pn.nw > PN_WORDS) {
    pn_reset(g_pn_aged);
  }
  PnVars vars = {{0}};
  for (u32 i = 0u; g_pn_aged && i < c->n_lits; i++) {
    pn_see_vars(c->lits[i].atom, PN_AT_UNKNOWN, &vars, 0u);
  }
  FolClause *r = NULL;
  for (u32 i = 0u; i < c->n_lits; i++) {
    Term atom = c->lits[i].atom;
    if (term_tag(atom) != TAG_CTR || term_ctr_n(atom) == 0u || (!g_pn_aged && !pn_has_op(atom, 0u))) {
      continue;
    }
    u32   n = term_ctr_n(atom);
    Term  in[REWRITE_MAX_ARITY];
    Term *kids = n <= REWRITE_MAX_ARITY ? in : (Term *)malloc((size_t)n * sizeof(Term));
    if (kids == NULL) {
      continue;
    }
    u8 changed = 0u, simpler = 0u;
    for (u32 j = 0u; j < n; j++) {
      Term k = term_ctr_at(atom, j);
      kids[j] = pn_normal(k, pn_arg_at(atom, j, &vars), &vars, &simpler);
      changed |= kids[j] != k;
    }
    changed &= !require_reduction || simpler;
    if (changed && r == NULL) {
      r = fol_clause_new(c->n_lits);
      if (r != NULL) {
        memcpy(r->lits, c->lits, (size_t)c->n_lits * sizeof(FolLit));
      }
    }
    if (changed && r != NULL) {
      r->lits[i].atom = term_new_ctr(term_ext(atom), kids, n);
    }
    if (kids != in) {
      free(kids);
    }
  }
  return r;
}

fn FolClause *fol_arith_polyeval(const FolClause *c) {
  return fol_ar_polyeval(c, 0u);
}

// The truth of an atom with its arguments in normal form, -1 where Vampire
// decides nothing (Kernel/PolynomialNormalizer/PredicateEvaluator.hpp).
static int pn_truth(Term atom) {
  const FolArSym *y = fol_ar_sym_of(atom);
  u8 eq = term_tag(atom) == TAG_CTR && fol_atom_is_eq(atom);
  if (eq || (y != NULL && y->kind == FOL_AR_K_OP && y->op == FOL_AR_LESS)) {
    Term a = term_ctr_at(atom, 0u), b = term_ctr_at(atom, 1u);
    if (term_eq_struct(a, b)) {
      return eq;
    }
    return fol_ar_num_of(a) != NULL && fol_ar_num_of(b) != NULL ? fol_ar_truth(atom) : -1;
  }
  return fol_ar_truth(atom);
}

// c without its false literals, once the normal form of their arguments shows
// them so (normal: c is in it); *taut when a literal is true.  NULL when
// nothing is decided.
fn FolClause *fol_arith_decide(const FolClause *c, u8 normal, u8 *taut) {
  *taut = 0u;
  if (c == NULL || !fol_arith_on()) {
    return NULL;
  }
  FolClause *n = normal ? NULL : fol_ar_polyeval(c, 0u);
  FolLit     keep[FOL_MAX_LITS];
  u32        nk = 0u;
  for (u32 i = 0u; i < c->n_lits && !*taut; i++) {
    int truth = pn_truth((n != NULL ? n : c)->lits[i].atom);
    if (truth < 0) {
      keep[nk++] = c->lits[i];
    }
    *taut = truth >= 0 && (truth == 1) != (c->lits[i].sign == 1u);
  }
  fol_clause_free(n);
  if (*taut || nk == c->n_lits) {
    return NULL;
  }
  FolClause *r = fol_clause_new(nk);
  if (r != NULL && nk > 0u) {
    memcpy(r->lits, keep, (size_t)nk * sizeof(FolLit));
  }
  return r;
}

// A polynomial another rule computed, written as Vampire writes it in a lane
// that follows it.
static Term fol_ar_written(Term t) {
  PnVars vars = {{0}};
  u8     simpler = 0u, failed = g_fol_ar_fail;
  if (t != 0 && g_pn_aged) {
    pn_see_vars(t, PN_AT_NUMBER, &vars, 0u);
    t = pn_normal(t, PN_AT_NUMBER, &vars, &simpler);
    g_fol_ar_fail = failed;
  }
  return t;
}
