// The checker of higher-order proofs (tools/atp_cli/pc_hol.c) against the
// standard model over a domain of two: random closed formulas have the truth
// value of their normal form, a formula read as a definition gives its constant
// the value of the term, and random facts that the checker calls contradictory
// hold together under no interpretation of the constants.
//
// It links the whole FindProof translation unit; FINDPROOF_LIB renames
// its main.
#define FINDPROOF_LIB 1
#include "../../tools/thvm_atp_cli.c"

#include <sys/wait.h>
#include <unistd.h>

static int g_checks = 0;
static int g_fails  = 0;

static void check(int ok, const char *what) {
  g_checks++;
  if (!ok) {
    g_fails++;
    if (g_fails < 10) {
      printf("  FAIL %s\n", what);
    }
  }
}

static u64 g_seed = 88172645463325252ull;

static u32 rnd(u32 n) {
  g_seed ^= g_seed << 13;
  g_seed ^= g_seed >> 7;
  g_seed ^= g_seed << 17;
  return (u32)((g_seed >> 11) % n);
}

// The number of values of a type; a function is the number whose digit x is
// its value at x.
static u64 size_of(const ThTy *t) {
  if (!t->fun) {
    return 2;
  }
  u64 c = size_of(t->cod), r = 1;
  for (u64 n = size_of(t->dom); n > 0; n--) {
    r *= c;
  }
  return r;
}

static u64 digit(u64 f, u64 x, u64 c) {
  while (x-- > 0) {
    f /= c;
  }
  return f % c;
}

// ---- constants ------------------------------------------------------

enum { NCONST = 9 };

static const char *const k_types =
  "thf(p,type,p:$o). thf(q,type,q:$o). thf(a,type,a:$i). thf(b,type,b:$i)."
  "thf(r,type,r:$i>$o). thf(s,type,s:$i>$i). thf(g,type,g:$o>$o)."
  "thf(h,type,h:($i>$o)>$o). thf(k,type,k:($o>$o)>$o).";

static ThConst *g_const[NCONST];
static u64      g_value[NCONST];
static u64      g_choice[2];  // of the individuals, and of the truth values

static void interpret(void) {
  for (int i = 0; i < NCONST; i++) {
    g_value[i] = rnd((u32)size_of(g_const[i]->ty));
  }
  // At the predicate m a member of m, any value at the empty one.
  for (int d = 0; d < 2; d++) {
    u64 v[4] = {rnd(2), 0, 1, rnd(2)};
    g_choice[d] = v[0] + 2 * v[1] + 4 * v[2] + 8 * v[3];
  }
}

// ---- values of the reader's terms -----------------------------------

typedef struct {
  const ThVar *v;
  u64          x;
} Bound;

static Bound g_env[64];
static int   g_nenv;

static u64 value(const ThTm *t) {
  switch (t->k) {
    case THK_VAR: {
      for (int i = g_nenv; i-- > 0;) {
        if (g_env[i].v == t->v) {
          return g_env[i].x;
        }
      }
      abort();
    }
    case THK_CONST: {
      if (t->c->description_domain != NULL) {
        return g_choice[t->c->description_domain == g_th_o];
      }
      for (int i = 0; i < NCONST; i++) {
        if (g_const[i] == t->c) {
          return g_value[i];
        }
      }
      abort();
    }
    case THK_APP: {
      return digit(value(t->a), value(t->b), size_of(t->ty));
    }
    case THK_LAM:
    case THK_ALL:
    case THK_EX: {
      u64 n = size_of(t->v->ty), c = size_of(t->a->ty), r = 0, w = 1, all = 1, some = 0;
      g_env[g_nenv++].v = t->v;
      for (u64 x = 0; x < n; x++) {
        g_env[g_nenv - 1].x = x;
        u64 y = value(t->a);
        r += w * y;
        w *= c;
        all  &= y;
        some |= y;
      }
      g_nenv--;
      return t->k == THK_LAM ? r : t->k == THK_ALL ? all : some;
    }
    case THK_NOT: {
      return !value(t->a);
    }
    case THK_TRUE: {
      return 1;
    }
    case THK_FALSE: {
      return 0;
    }
    case THK_EQ: {
      return value(t->a) == value(t->b);
    }
    default: {
      u64 a = value(t->a), b = value(t->b);
      switch (t->op) {
        case THC_AND: {
          return a & b;
        }
        case THC_NAND: {
          return !(a & b);
        }
        case THC_OR: {
          return a | b;
        }
        case THC_NOR: {
          return !(a | b);
        }
        case THC_IMP: {
          return (u64)(a <= b);
        }
        case THC_IFF: {
          return a == b;
        }
        default: {
          return a != b;
        }
      }
    }
  }
}

// ---- values of the checker's terms ----------------------------------

static u64 g_index[64];
static int g_nindex;

static u64 node_value(Ph *g, u32 t) {
  const PhNode n = PN(t);
  switch (n.k) {
    case PH_BV: {
      return g_index[g_nindex - 1 - (int)n.a];
    }
    case PH_CONST: {
      u8 kind = ph_kind(g, t);
      if (kind == PHC_CHOICE) {
        return g_choice[n.ty->cod == g_th_o];
      }
      if (kind == PHC_TRUE || kind == PHC_FALSE) {
        return kind == PHC_TRUE;
      }
      if (kind == PHC_NOT) {
        return 1;
      }
      if (kind == PHC_PI) {
        return 1ull << (size_of(n.ty->dom) - 1);
      }
      for (int i = 0; i < NCONST; i++) {
        if (ph_sym(g_const[i])->tm == t) {
          return g_value[i];
        }
      }
      return 0;  // it stands for any value
    }
    case PH_LAM: {
      u64 c = size_of(n.ty->cod), r = 0, w = 1;
      g_nindex++;
      for (u64 x = 0; x < size_of(n.ty->dom); x++) {
        g_index[g_nindex - 1] = x;
        r += w * node_value(g, n.a);
        w *= c;
      }
      g_nindex--;
      return r;
    }
    default: {
      u32 x, y;
      u8  op = ph_operands(g, t, &x, &y);
      if (op != 0) {
        u64 a = node_value(g, x), b = node_value(g, y);
        return op == PHC_AND ? a & b : a == b;
      }
      if (ph_kind(g, n.a) == PHC_PI) {
        return node_value(g, n.b) == (1ull << size_of(PN(n.b).ty->dom)) - 1;
      }
      return digit(node_value(g, n.a), node_value(g, n.b), size_of(n.ty));
    }
  }
}

// ---- random terms ---------------------------------------------------

static ThTy  *g_type[4];  // of bound variables: $o, $i, $i > $o, $o > $o
static ThVar *g_var[64];
static int    g_nvar;

static ThTm *term(ThTy *ty, int depth);

static ThTm *binder(int k, ThTy *ty, ThTy *cod, int depth) {
  ThVar *v = th_var_new("X", ty);
  g_var[g_nvar++] = v;
  ThTm *b = term(cod, depth - 1);
  g_nvar--;
  return th_bind(k, v, b);
}

static ThTm *atom(ThTy *ty) {
  ThTm *v[64];
  int   n = 0;
  for (int i = 0; i < g_nvar; i++) {
    if (g_var[i]->ty == ty) {
      v[n++] = th_var_tm(g_var[i]);
    }
  }
  if (n > 0 && rnd(3) > 0) {
    return v[rnd((u32)n)];
  }
  n = 0;
  for (int i = 0; i < NCONST; i++) {
    if (g_const[i]->ty == ty) {
      v[n++] = th_const_tm(g_const[i]);
    }
  }
  if (ty == g_th_o && (n == 0 || rnd(4) == 0)) {
    return th_tm(rnd(2) ? THK_TRUE : THK_FALSE, g_th_o);
  }
  return v[rnd((u32)n)];
}

static ThTm *term(ThTy *ty, int depth) {
  if (depth <= 0) {
    return atom(ty);
  }
  if (ty->fun && rnd(3) > 0) {
    return binder(THK_LAM, ty->dom, ty->cod, depth);
  }
  if (ty == g_th_o && rnd(4) > 0) {
    static const int op[] = {THC_AND, THC_NAND, THC_OR, THC_NOR, THC_IMP, THC_IFF, THC_XOR};
    switch (rnd(5)) {
      case 0: {
        return th_not(term(ty, depth - 1));
      }
      case 1: {
        return binder(rnd(2) ? THK_ALL : THK_EX, g_type[rnd(4)], ty, depth);
      }
      case 2: {
        ThTy *side = g_type[rnd(4)];
        ThTm *l    = term(side, depth - 1);
        return th_eq(l, term(side, depth - 1));
      }
      default: {
        ThTm *l = term(ty, depth - 1);
        return th_bool(THK_BIN, l, term(ty, depth - 1), op[rnd(7)]);
      }
    }
  }
  // An application of a constant, a variable, a choice or a lambda term.
  for (int tries = 0; tries < 8; tries++) {
    ThTm *f = NULL;
    u32   i = rnd((u32)(NCONST + g_nvar + 2));
    if (i < NCONST) {
      f = th_const_tm(g_const[i]);
    } else if (i < (u32)(NCONST + g_nvar)) {
      f = th_var_tm(g_var[i - NCONST]);
    } else if (rnd(2) == 0 && (ty == g_th_i || ty == g_th_o)) {
      f = th_const_tm(th_description_const(ty, 0));
    } else {
      f = binder(THK_LAM, g_type[rnd(4)], ty, depth);
    }
    if (f->ty->fun && f->ty->cod == ty) {
      return th_app_raw(f, term(f->ty->dom, depth - 1));
    }
  }
  return atom(ty);
}

// ---------------------------------------------------------------------

static void normal_forms(Ph *g, int n) {
  for (int k = 0; k < n; k++) {
    ThTm *t  = term(g_th_o, 1 + (int)rnd(6));
    u32   f  = ph_of(g, t);
    int   ok = 1;
    for (int m = 0; m < 6 && ok; m++) {
      interpret();
      ok = value(t) == node_value(g, f);
    }
    check(ok, "a formula and its normal form differ");
  }
}

// ! [Xs] : ((c @ Xs) = t) for a constant c, or its negation.
static int definitions(Ph *g, int n) {
  int found = 0;
  for (int k = 0; k < n; k++) {
    ThConst *c = g_const[rnd(NCONST)];
    ThVar   *x = NULL;
    ThTm    *l = th_const_tm(c);
    if (c->ty->fun && rnd(4) > 0) {
      x = g_var[g_nvar++] = th_var_new("X", c->ty->dom);
      l = th_app_raw(l, th_var_tm(x));
    }
    ThTm *r = term(l->ty, 1 + (int)rnd(3));
    ThTm *t = rnd(2) ? th_eq(l, r) : th_eq(r, l);
    t = rnd(3) == 0 ? th_not(t) : t;
    if (x != NULL) {
      g_nvar--;
      t = th_bind(THK_ALL, x, t);
    }
    u32 f = ph_of(g, t), s, d;
    if (!ph_definition(g, f, f, g->tru, &s, &d)) {
      continue;
    }
    found++;
    int ok = 1;
    for (int m = 0; m < 200 && ok; m++) {
      interpret();
      ok = !value(t) || node_value(g, s) == node_value(g, d);
    }
    check(ok, "a definition with another value");
  }
  return found;
}

static int contradictions(Ph *g, int n) {
  int found = 0;
  for (int k = 0; k < n; k++) {
    ThTm *fact[6];
    int   m = 2 + (int)rnd(5);
    g->nfact = 0;
    for (int i = 0; i < m; i++) {
      fact[i] = term(g_th_o, 1 + (int)rnd(4));
      ph_fact(g, ph_of(g, fact[i]));
    }
    if (!ph_entails(g)) {
      continue;
    }
    found++;
    int model = 0;
    for (int j = 0; j < 400 && !model; j++) {
      interpret();
      model = 1;
      for (int i = 0; i < m && model; i++) {
        model = (int)value(fact[i]);
      }
    }
    check(!model, "facts with a model called contradictory");
  }
  return found;
}

// One block of cases with its own terms: 0, 1 on a failure, 2 when too few
// definitions or contradictions were there to test.
static int block(int number) {
  g_seed += (u64)number * 0x9e3779b97f4a7c15ull;
  g_fails = 0;
  th_reset();
  if (setjmp(g_i10_jb) != 0) {
    // Out of terms: what was found so far stands.
    int full = strcmp(g_i10_msg, "too many terms") == 0;
    check(full, g_i10_msg);
    return g_fails != 0;
  }
  thf_read(k_types);
  Ph *g = g_ph = ph_new();
  g->max_splits = 40;
  g->max_nodes  = 8000000;
  g_ph_new  = -1;
  g_ph_nsym = (u32)g_th_consts.n;
  g_ph_sym  = (PhSym *)calloc(g_ph_nsym, sizeof(PhSym));
  for (int i = 0; i < NCONST; i++) {
    g_const[i] = (ThConst *)g_th_consts.v[i];
    g_ph_sym[g_const[i]->id].defined = 1;
  }
  g_type[0] = g_th_o;
  g_type[1] = g_th_i;
  g_type[2] = g_const[4]->ty;
  g_type[3] = g_const[6]->ty;
  normal_forms(g, 20000);
  int found = definitions(g, 4000) >= 400;
  found    &= contradictions(g, 150) >= 20;
  return g_fails != 0 ? 1 : found ? 0 : 2;
}

// test_atp_hol [BLOCKS [FIRST]]
int main(int argc, char **argv) {
  int blocks = argc > 1 ? atoi(argv[1]) : 8;
  int first  = argc > 2 ? atoi(argv[2]) : 0;
  for (int i = first; i < first + blocks; i++) {
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
      int r = block(i);
      fflush(stdout);
      _exit(r);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    check(!WIFSIGNALED(st), "a block of cases was killed");
    check(WEXITSTATUS(st) != 1, "a block of cases");
    check(WEXITSTATUS(st) != 2, "too few cases to test");
  }
  printf("test_atp_hol: %d checks, %d failures\n", g_checks, g_fails);
  return g_fails != 0;
}
