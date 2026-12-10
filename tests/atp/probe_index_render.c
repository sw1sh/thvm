// probe_index_render.c -- the address expressions of real kernels, as the C,
// CUDA and Metal renderers print them.
//
//   bin/probe_index_render OUT.wl
//
// Realizes tensor programs on the CPU (those of probe_uop_cert.c, and slices
// of a 4096-element tensor expanded to 2**31 + 4096 elements, whose flat
// indices pass int32) and, for every kernel, every address an INDEX_E reads
// or writes.  Each address is written as its node table and its text from
// rmu_emit_term for each target:
//
//   {<|"Program" -> name, "Kernel" -> kid,
//      "Nodes" -> {{id, "IADD", a, b}, {id, "CONST", v}, {id, "RANGE", axis, extent}, ...},
//      "Addresses" -> {{id, c, cuda, metal}, ...}|>, ...}
//
// A kernel's root is the one it fired, rebuilt from its materialize-time root
// and its applied opts, so the intermediates the kernel GC stripped count too.
// An OPT node is its target, as the renderers print it.  Node ids are local to
// a kernel, children first.  tests/atp/machine_code/IndexRender.wl parses each
// text back and checks it against its node and against C's integer rules.
#include "../../src/thvm.c"

static Tensor leaf(u32 ndim, u32 const *dims) {
  Shape s = {0};
  s.ndim = ndim;
  memcpy(s.dims, dims, ndim * sizeof dims[0]);
  u32 tid = tensor_alloc(&CPU_BACKEND, s, DT_FP32);
  u64 n = TENS[tid].view.numel;
  f32 *v = malloc(n * sizeof *v);
  for (u64 i = 0; i < n; i++) {
    v[i] = (f32)((i * 7) % 11) * 0.125f;
  }
  CPU_BACKEND.buf_write(TENS[tid].buf_id, v, n * sizeof(f32));
  free(v);
  Tensor t = {term_new(0, TAG_TEN, DT_FP32, tid), DT_FP32, s};
  return t;
}

static FILE *out;
static u32   nkernels;

// The node table of one kernel: each term met gets the next id, its children
// first; an OPT takes its target's id.
static Term *seen;
static u32   nseen, capseen;
static int   first_node;

static u32 node_kids(Term t) {
  if (term_tag(t) != TAG_UOP) {
    return 0;
  }
  switch (term_ext(t)) {
    case UOP_IADD: case UOP_ISUB: case UOP_IMUL: case UOP_IDIV: case UOP_IMOD:
    case UOP_ILT: case UOP_IAND: case UOP_IOR: case UOP_IXOR: case UOP_ISHR: case UOP_ISHL:
      return 2;
    case UOP_IWHERE:
      return 3;
    default:
      return 0;
  }
}

static char const *opname(u32 op) {
  switch (op) {
    case UOP_IADD: return "IADD";
    case UOP_ISUB: return "ISUB";
    case UOP_IMUL: return "IMUL";
    case UOP_IDIV: return "IDIV";
    case UOP_IMOD: return "IMOD";
    case UOP_ILT:  return "ILT";
    case UOP_IAND: return "IAND";
    case UOP_IOR:  return "IOR";
    case UOP_IXOR: return "IXOR";
    case UOP_ISHR: return "ISHR";
    case UOP_ISHL: return "ISHL";
    case UOP_IWHERE: return "IWHERE";
    default: return "?";
  }
}

static u32 node_id(Term t) {
  while (term_tag(t) == TAG_UOP && term_ext(t) == UOP_OPT) {
    t = heap_read(term_val(t) + 0);
  }
  for (u32 i = 0; i < nseen; i++) {
    if (seen[i] == t) {
      return i + 1;
    }
  }
  u32 kids[3] = {0};
  u32 nk = node_kids(t);
  for (u32 k = 0; k < nk; k++) {
    kids[k] = node_id(heap_read(term_val(t) + k));
  }
  if (nseen == capseen) {
    capseen = capseen ? 2 * capseen : 1024;
    seen    = realloc(seen, capseen * sizeof *seen);
  }
  seen[nseen++] = t;
  u32 id = nseen;
  fprintf(out, "%s{%u, ", first_node ? "" : ", ", id);
  first_node = 0;
  i64 v;
  if (uop_iconst_value(t, &v)) {
    fprintf(out, "\"CONST\", %lld}", (long long)v);
    return id;
  }
  if (term_tag(t) != TAG_UOP) {
    fprintf(out, "\"LEAF\", \"tag%u\"}", term_tag(t));
    return id;
  }
  u32 op = term_ext(t);
  if (nk == 2) {
    fprintf(out, "\"%s\", %u, %u}", opname(op), kids[0], kids[1]);
    return id;
  }
  if (nk == 3) {
    fprintf(out, "\"IWHERE\", %u, %u, %u}", kids[0], kids[1], kids[2]);
    return id;
  }
  switch (op) {
    case UOP_INVALID: fprintf(out, "\"INVALID\"}"); break;
    case UOP_RANGE: {
      u32 ext = uop_range_extent(t);
      if (kvar_extent_is_var(ext)) {
        fprintf(out, "\"RANGE\", %u, \"kvar%u\"}", uop_range_axis_id(t), kvar_extent_var_id(ext));
      } else {
        fprintf(out, "\"RANGE\", %u, %u}", uop_range_axis_id(t), ext);
      }
      break;
    }
    default: fprintf(out, "\"LEAF\", %u}", op); break;
  }
  return id;
}

// Every distinct address under `root`, by a walk with a visited list.
static Term *addrs, *visited;
static u32   naddrs, capaddrs, nvisited, capvisited;

static void push(Term **v, u32 *n, u32 *cap, Term t) {
  if (*n == *cap) {
    *cap = *cap ? 2 * *cap : 256;
    *v   = realloc(*v, *cap * sizeof **v);
  }
  (*v)[(*n)++] = t;
}

static void collect(Term t) {
  if (term_tag(t) != TAG_UOP) {
    return;
  }
  for (u32 i = 0; i < nvisited; i++) {
    if (visited[i] == t) {
      return;
    }
  }
  push(&visited, &nvisited, &capvisited, t);
  u32 op = term_ext(t);
  if (op == UOP_INDEX_E) {
    Term a = heap_read(term_val(t) + 1);
    int dup = 0;
    for (u32 i = 0; i < naddrs && !dup; i++) {
      dup = addrs[i] == a;
    }
    if (!dup) {
      push(&addrs, &naddrs, &capaddrs, a);
    }
  }
  u8 ar = uop_arity((u8)op);
  for (u8 i = 0; i < ar && i < MAX_UOP_SRC; i++) {
    collect(heap_read(term_val(t) + i));
  }
}

static char *probe_render(Term a, cg_target target) {
  char *buf = NULL;
  size_t sz = 0;
  FILE *fp = open_memstream(&buf, &sz);
  cg_target saved = RMU_TARGET;
  RMU_TARGET = target;
  rmu_hoist_clear();
  rmu_emit_term(a, fp);
  RMU_TARGET = saved;
  fclose(fp);
  return buf;
}

static void emit_text(Term a, cg_target target) {
  char *buf = probe_render(a, target);
  fputs(", \"", out);
  for (char const *p = buf; *p; p++) {
    if (*p == '"' || *p == '\\') {
      fputc('\\', out);
    }
    fputc(*p, out);
  }
  fputc('"', out);
  free(buf);
}

// The root the kernel fired: its materialize-time root with the opts its fire
// applied (kernel_apply_opt's log).  The kernel GC releases the lift of a kernel
// whose output died (an intermediate) but keeps the initial root and the log.
static u32 replays_checked, replay_mismatches;

// Every address under `root`, as the C renderer prints it, one per line.
static char *address_texts(Term root) {
  naddrs = nvisited = 0;
  collect(root);
  char  *buf = NULL;
  size_t sz  = 0;
  FILE  *fp  = open_memstream(&buf, &sz);
  for (u32 i = 0; i < naddrs; i++) {
    char *t = probe_render(addrs[i], CG_TARGET_C);
    fprintf(fp, "%s\n", t);
    free(t);
  }
  fclose(fp);
  return buf;
}

static Term fired_root(KernelEntry const *ke) {
  Term root = ke->cached_lift_init_root;
  if (root == 0) {
    return ke->cached_lift.store_root;
  }
  for (u32 i = 0; ke->schedule != NULL && i < ke->schedule->n_applied; i++) {
    Term next = uop_dag_apply_kopt(root, ke->schedule->applied_opts[i]);
    if (next != 0) {
      root = next;
    }
  }
  // UOps compare by location, so a live kernel checks the replay by its texts.
  if (ke->cached_lift.store_root != 0) {
    char *a = address_texts(root), *b = address_texts(ke->cached_lift.store_root);
    replays_checked++;
    if (strcmp(a, b) != 0) {
      replay_mismatches++;
      fprintf(stderr, "replay differs:\n%s  fired:\n%s", a, b);
    }
    free(a);
    free(b);
  }
  return root;
}

static void dump_kernel(char const *program, u32 kid) {
  Term root = fired_root(&KERNELS[kid]);
  if (root == 0) {
    return;
  }
  naddrs = nvisited = 0;
  collect(root);
  if (naddrs == 0) {
    return;
  }
  nseen = 0;
  first_node = 1;
  fprintf(out, "%s<|\"Program\" -> \"%s\", \"Kernel\" -> %u,\n  \"Nodes\" -> {", nkernels ? ",\n" : "", program, kid);
  u32 *ids = malloc(naddrs * sizeof *ids);
  for (u32 i = 0; i < naddrs; i++) {
    ids[i] = node_id(addrs[i]);
  }
  fprintf(out, "},\n  \"Addresses\" -> {");
  for (u32 i = 0; i < naddrs; i++) {
    fprintf(out, "%s{%u", i ? ",\n    " : "", ids[i]);
    emit_text(addrs[i], CG_TARGET_C);
    emit_text(addrs[i], CG_TARGET_CUDA);
    emit_text(addrs[i], CG_TARGET_METAL);
    fputc('}', out);
  }
  fprintf(out, "}|>");
  free(ids);
  nkernels++;
}

static int realized(char const *name, Tensor t) {
  u32  k0   = KERNELS_NEXT;
  Term done = t.t != 0 ? term_resolve(thvm_realize(t.t)) : 0;
  int  ok   = term_tag(done) == TAG_TEN;
  u32  k1   = KERNELS_NEXT;
  for (u32 k = k0; k < k1; k++) {
    dump_kernel(name, k);
  }
  fprintf(stderr, "%-24s %s, %u kernels\n", name, ok ? "realized" : "FAILED", k1 - k0);
  return ok;
}

typedef struct {
  u32 n, c, h, w, cout, kh, kw, groups, stride[2], dilation[2];
  i32 pad[4];
} Conv;

static int conv(char const *name, Conv c) {
  u32 xd[4] = {c.n, c.c, c.h, c.w}, wd[4] = {c.cout, c.c / c.groups, c.kh, c.kw};
  Tensor none = {0};
  return realized(name, nn_conv2d(leaf(4, xd), leaf(4, wd), none, c.groups, c.stride, c.dilation, c.pad));
}

// x[lo:lo+4096] of a 4096-element tensor expanded to rows x 4096 and flattened.
static int wide_slice(char const *name, u32 rows, u32 lo) {
  u32 c = 4096, xd[1] = {c}, one_row[2] = {1, c}, grid[2] = {rows, c}, flat[1] = {rows * c};
  u32 window[2] = {lo, lo + c};
  Tensor x = nn_reshape(nn_move(UOP_EXPAND, nn_reshape(leaf(1, xd), 2, one_row), 2, grid), 1, flat);
  return realized(name, nn_move(UOP_SHRINK, x, 1, window));
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s OUT.wl\n", argv[0]);
    return 2;
  }
  thvm_init();
  out = fopen(argv[1], "w");
  if (out == NULL) {
    perror(argv[1]);
    return 2;
  }
  fprintf(out, "{");
  int ok = 1;
  ok &= conv("conv2d", (Conv){2, 3, 5, 5, 4, 3, 3, 1, {1, 1}, {1, 1}, {0, 0, 0, 0}});
  ok &= conv("conv2d-stride2-pad1", (Conv){1, 2, 6, 7, 3, 3, 3, 1, {2, 2}, {1, 1}, {1, 1, 1, 1}});
  ok &= conv("conv2d-dilation2", (Conv){1, 2, 7, 7, 2, 3, 3, 1, {1, 1}, {2, 2}, {0, 0, 0, 0}});
  ok &= conv("conv2d-groups2", (Conv){1, 4, 5, 5, 6, 3, 3, 2, {1, 1}, {1, 1}, {0, 0, 0, 0}});
  ok &= conv("conv2d-depthwise", (Conv){2, 3, 6, 5, 3, 3, 2, 3, {2, 1}, {1, 1}, {1, 1, 0, 0}});
  {
    u32 xd[4] = {1, 4, 4, 5}, wd[4] = {4, 3, 3, 3}, s[2] = {2, 2}, d[2] = {1, 1}, op[2] = {1, 1};
    i32 p[4] = {1, 1, 1, 1};
    Tensor none = {0};
    ok &= realized("conv_transpose2d", nn_conv_transpose2d(leaf(4, xd), leaf(4, wd), none, 2, s, d, p, op));
  }
  {
    u32 xd[4] = {2, 3, 9, 8}, k[2] = {3, 2}, s[2] = {2, 2}, d[2] = {1, 2};
    ok &= realized("max_pool2d", nn_max_pool2d(leaf(4, xd), 2, k, s, d));
  }
  {
    u32 ad[2] = {6, 5}, bd[2] = {7, 6}, perm[2] = {1, 0};
    ok &= realized("matmul-transposed", nn_dot(nn_permute(leaf(2, ad), 2, perm), nn_permute(leaf(2, bd), 2, perm)));
  }
  {
    u32 ad[2] = {96, 80}, bd[2] = {80, 64};
    ok &= realized("matmul-96x80x64", nn_dot(leaf(2, ad), leaf(2, bd)));
  }
  {
    u32 xd[3] = {3, 4, 10};
    ok &= realized("softmax", nn_softmax(leaf(3, xd), -1, 0));
  }
  {
    u32 xd[3] = {2, 5, 6}, ax[1] = {2};
    ok &= realized("layernorm", nn_layernorm(leaf(3, xd), 1, ax, 1e-5));
  }
  {
    u32 xd[2] = {7, 9};
    ok &= realized("tri", nn_tri(leaf(2, xd), 1, 1));
  }
  {
    u32 xd[3] = {4, 6, 5}, pad[6] = {1, 2, 0, 0, 2, 1}, perm[3] = {2, 0, 1}, sh[6] = {1, 7, 0, 7, 1, 6};
    u32 flip[1] = {1};
    Tensor x = nn_move(UOP_PAD, leaf(3, xd), 3, pad);
    x = nn_permute(x, 3, perm);
    x = nn_move(UOP_SHRINK, x, 3, sh);
    x = nn_move(UOP_FLIP, x, 1, flip);
    u32 rd[2] = {6 * 7, 5};
    ok &= realized("movement-chain", nn_reshape(x, 2, rd));
  }
  u32 rows = (1u << 19) + 1;
  ok &= wide_slice("wide-head", rows, 0);
  ok &= wide_slice("wide-below-2^31", rows, (1u << 31) - 4096);
  ok &= wide_slice("wide-across-2^31", rows, (1u << 31) - 2048);
  fprintf(out, "}\n");
  fclose(out);
  // A live kernel whose replay prints other addresses than it fired would make
  // the stripped kernels' replays untrustworthy.
  fprintf(stderr, "%u kernels written; %u of %u live kernels replay to their fired addresses\n", nkernels,
          replays_checked - replay_mismatches, replays_checked);
  return ok && replay_mismatches == 0 ? 0 : 1;
}
