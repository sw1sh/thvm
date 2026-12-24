// In C, a reduce of exponentials read along its axis computes a run of values
// into an array and folds the array after it (render_uop.c, RmuHeld).  The fold
// keeps the order of the elements, so such a kernel equals the plain ordered
// loop bit for bit, whichever opts split it.  A sum of 16 or more that no opt
// splits adds in 16 parts instead (test_sum_parts.c).
#include "../src/thvm.c"
#include "tu_probes.h"
#include "test.h"
#include <dlfcn.h>

#define ROWS 8u
#define COLS 64u

typedef void (*KernelFn)(void *, const void *const *, unsigned, const unsigned *, const unsigned *);

static f32 IN[ROWS * COLS];

static f32 value_at(int body, f32 x) {
  f32 e = thvm_xexp2f(x);
  return body == 0 ? e : body == 1 ? x : body == 2 ? x * e : x * thvm_xexp2f(1.5f);
}

static Term value_of(int body, Term ld) {
  Term e = uop_unary(UOP_EXP2, body == 3 ? uop_const(DT_FP32, ru_f32_bits(1.5f)) : ld);
  return body == 0 ? e : body == 1 ? ld : uop_binary(UOP_MUL, ld, e);
}

// out[i] = scale * reduce_j body(in[i,j]), or over in[j,i] when `down`.
static Term store_of(int body, u32 kind, int down, int scaled, Term out, Term in0) {
  u32  n = down ? COLS : ROWS, m = down ? ROWS : COLS;
  Term i = uop_range(0, KAX_LOOP, n), j = uop_range(1, KAX_REDUCE, m);
  Term row  = down ? j : i, col = down ? i : j;
  Term addr = uop_int_binary(UOP_IADD, uop_int_binary(UOP_IMUL, row, uop_const(DT_INT32, COLS)), col);
  Term red  = kernel_reduce(kind, 1, value_of(body, uop_index_e(in0, addr)));
  if (scaled) {
    red = uop_binary(UOP_MUL, red, uop_const(DT_FP32, ru_f32_bits(0.5f)));
  }
  return uop_store(out, i, red);
}

// Renders `root`, compiles it with the C kernels' float rules and runs it.
static int run(Term root, Term out, Term in0, f32 *res, char *src, u32 cap) {
  Term  ins[1] = { in0 };
  FILE *fp = fmemopen(src, cap, "w");
  cg_render_uop_kernel_c(root, "k_held", out, ins, 1, fp);
  fclose(fp);
  char path[] = "/tmp/thvm_held_XXXXXX.c";
  FILE *cf = fdopen(mkstemps(path, 2), "w");
  fputs(src, cf);
  fclose(cf);
  char so[64], cmd[256];
  snprintf(so, sizeof so, "%s.so", path);
  snprintf(cmd, sizeof cmd, "%s -O2 -ffp-contract=off -shared -fPIC -o %s %s 2>/dev/null", cpu_cc(), so, path);
  int   rc = system(cmd);
  void *h  = rc == 0 ? dlopen(so, RTLD_NOW) : NULL;
  KernelFn k = h != NULL ? (KernelFn)dlsym(h, "k_held") : NULL;
  if (k != NULL) {
    const void *insp[1] = { IN };
    unsigned numels[1] = { ROWS * COLS };
    k(res, insp, 1, numels, NULL);
  }
  if (h != NULL) {
    dlclose(h);
  }
  unlink(path);
  unlink(so);
  return k != NULL;
}

// The sum of v[0..n) in 16 parts.
static f32 parts_sum(f32 const *v, u32 n) {
  f32 part[16] = {0};
  for (u32 j = 0; j < n; j++) {
    part[j % 16] += v[j];
  }
  for (u32 half = 8; half > 0; half /= 2) {
    for (u32 j = 0; j < half; j++) {
      part[j] += part[j + half];
    }
  }
  return part[0];
}

typedef struct {
  char const *name;
  int  body, down, scaled;
  u32  kind;
  u32  rows, run;       // UPCAST of the output axis, UNROLL of the reduce; 0 for none
  int  held;            // whether the kernel folds from arrays, one per row
} Case;

int main(void) {
  thvm_init();
  for (u32 i = 0; i < ROWS * COLS; i++) {
    IN[i] = (f32)((i * 2654435761u) % 6000u) * 0.001f - 3.0f;
  }
  Case cases[] = {
    { "sum/split",            0, 0, 0, REDUCE_SUM,  0, 16, 1 },
    { "sum/four-rows",        0, 0, 0, REDUCE_SUM,  4, 8,  1 },
    { "sum/scaled-split",     0, 0, 1, REDUCE_SUM,  0, 16, 1 },
    { "sum/scaled-four-rows", 0, 0, 1, REDUCE_SUM,  4, 16, 1 },
    { "sum/product",          2, 0, 0, REDUCE_SUM,  4, 16, 1 },
    { "max/split",            0, 0, 0, REDUCE_MAX,  0, 16, 1 },
    { "prod/four-rows",       0, 0, 0, REDUCE_PROD, 4, 4,  1 },
    // 64 values add in 16 parts, and 2 are under the shortest run.
    { "sum/whole-axis",       0, 0, 0, REDUCE_SUM,  0, 0,  0 },
    { "sum/pairs",            0, 0, 0, REDUCE_SUM,  0, 2,  0 },
    // Down the columns a run gathers, and a load alone costs less than an array.
    { "sum/down-the-columns", 0, 1, 0, REDUCE_SUM,  0, 4,  0 },
    { "sum/plain-load",       1, 0, 0, REDUCE_SUM,  4, 16, 0 },
    { "sum/fixed-exp2",       3, 0, 0, REDUCE_SUM,  4, 16, 0 },
  };
  for (u32 c = 0; c < sizeof cases / sizeof cases[0]; c++) {
    Case const *k = &cases[c];
    TEST_BEGIN(k->name);
    u32  n = k->down ? COLS : ROWS, m = k->down ? ROWS : COLS;
    u32  odims[1] = { n }, idims[1] = { ROWS * COLS };
    Term out  = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 1, odims);
    Term in0  = uop_buffer(UOP_SCOPE_GLOBAL, DT_FP32, 1, idims);
    Term root = store_of(k->body, k->kind, k->down, k->scaled, out, in0);
    // The reduce first: a split renumbers the axes after it.
    KOpt opts[2] = { { KOP_UNROLL, 1, k->run }, { KOP_UPCAST, 0, k->rows } };
    for (u32 o = 0; o < 2; o++) {
      if (opts[o].arg != 0) {
        Term next = uop_dag_apply_kopt(root, opts[o]);
        CHECK(next != 0 && next != root);
        root = next;
      }
    }
    f32 res[COLS] = {0};
    static char src[16384];
    CHECK(run(root, out, in0, res, src, sizeof src));
    char last[32];
    snprintf(last, sizeof last, "_%u[%u];", k->rows > 0 ? k->rows - 1 : 0, k->run);
    char const *arrays = strstr(src, "float _vals");
    CHECK(k->held ? arrays != NULL && strstr(arrays, last) != NULL : arrays == NULL);
    u32 wrong = 0;
    for (u32 i = 0; i < n; i++) {
      f32 acc = k->kind == REDUCE_SUM ? 0.0f : k->kind == REDUCE_PROD ? 1.0f : -INFINITY;
      f32 vals[COLS];
      for (u32 j = 0; j < m; j++) {
        f32 v = vals[j] = value_at(k->body, IN[k->down ? j * COLS + i : i * COLS + j]);
        acc = k->kind == REDUCE_SUM ? acc + v : k->kind == REDUCE_PROD ? acc * v : acc < v ? v : acc;
      }
      acc = k->kind == REDUCE_SUM && k->run == 0 && !k->down ? parts_sum(vals, m) : acc;
      acc = k->scaled ? acc * 0.5f : acc;
      wrong += memcmp(&acc, &res[i], sizeof acc) != 0;
    }
    CHECK_EQ(wrong, 0);
  }
  // The heuristic unrolls such a reduce past one vector, others by 4, and no sum in
  // parts.
  setenv("NOOPT", "0", 1);
  struct { char const *name; u32 kind; int exp2; u32 cols, run; } picks[] = {
    { "heuristic/exp2-by-16",   REDUCE_PROD, 1, 128, 16 }, { "heuristic/exp2-by-8", REDUCE_PROD, 1, 40, 8 },
    { "heuristic/exp2-by-4",    REDUCE_PROD, 1, 36, 4 },   { "heuristic/exp2-in-full", REDUCE_PROD, 1, 24, 24 },
    { "heuristic/plain-load",   REDUCE_PROD, 0, 128, 4 },  { "heuristic/short-sum", REDUCE_SUM, 1, 15, 15 },
    { "heuristic/sum-in-parts", REDUCE_SUM, 1, 128, 0 },
  };
  for (u32 p = 0; p < sizeof picks / sizeof picks[0]; p++) {
    TEST_BEGIN(picks[p].name);
    Shape sh = { 0 };
    sh.ndim = 2;
    sh.dims[0] = ROWS;
    sh.dims[1] = picks[p].cols;
    u32  tid = tensor_alloc(&CPU_BACKEND, sh, DT_FP32);
    CPU_BACKEND.buf_write(TENS[tid].buf_id, (f32[ROWS * 128]){ 0 }, ROWS * picks[p].cols * sizeof(f32));
    Term x   = term_new(0, TAG_TEN, DT_FP32, tid);
    u32  ax[1] = { 1 }, first = KERNELS_NEXT, run = 0;
    thvm_realize(uop_reduce_multi(picks[p].kind, 1, ax, picks[p].exp2 ? uop_unary(UOP_EXP2, x) : x));
    CHECK_EQ(KERNELS_NEXT, first + 1);
    KernelEntry const *ke = &KERNELS[first];
    for (u32 o = 0; o < ke->schedule->n_applied; o++) {
      run = ke->schedule->applied_opts[o].op == KOP_UNROLL ? ke->schedule->applied_opts[o].arg : run;
    }
    CHECK_EQ(run, picks[p].run);
  }
  TEST_REPORT();
}
