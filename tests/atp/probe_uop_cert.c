// probe_uop_cert.c -- the index simplifier's certificate on real kernels.
//
//   bin/probe_uop_cert OUT.wl
//
// Realizes a set of tensor programs on the CPU (convolutions with stride,
// padding, dilation and groups, a transposed convolution, pooling, a matmul
// with a transposed operand, softmax, layernorm, tri and a chain of movement
// ops) with uop_cert_begin() on, and writes every rewrite the index simplifier
// made as a Wolfram Language expression:
//
//   <|"Nodes" -> {{id, "IADD", a, b}, {id, "CONST", v}, {id, "RANGE", axis, extent},
//                 {id, "IWHERE", c, t, f}, {id, "INVALID"}, {id, "LEAF", opcode}, ...},
//     "Steps" -> {{rule, "IADD", a, b, result}, {rule, "IWHERE", c, t, f, result}, ...}|>
//
// Ids are node numbers in the file; a step's rule is its IndexRules.wl ID, or
// None for a rewrite whose return names none. Identical steps are written once.
// An OPT node takes its target's id.
// tests/atp/uop_rules/UOpCertificate.wl replays the steps in TypeTheory.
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

static int realized(char const *name, Tensor t) {
  Term done = t.t != 0 ? term_resolve(thvm_realize(t.t)) : 0;
  int ok = term_tag(done) == TAG_TEN;
  fprintf(stderr, "%-24s %s, %u steps so far\n", name, ok ? "realized" : "FAILED", uop_cert_len);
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

// The node table: each term met gets the next id, its children first.
static Term *seen;
static u32   nseen, capseen;
static FILE *out;

static u32 node_id(Term t) {
  // An upcast or unroll axis (OPT over a RANGE) is its target, as the renderers
  // print it and as uop_int_bounds bounds it.
  while (term_tag(t) == TAG_UOP && term_ext(t) == UOP_OPT) {
    t = heap_read(term_val(t) + 0);
  }
  for (u32 i = 0; i < nseen; i++) {
    if (seen[i] == t) {
      return i + 1;
    }
  }
  u32 kids[3] = {0};
  u32 nk = 0;
  if (term_tag(t) == TAG_UOP) {
    switch (term_ext(t)) {
      case UOP_IADD: case UOP_ISUB: case UOP_IMUL: case UOP_IDIV: case UOP_IMOD:
      case UOP_ILT: case UOP_IAND: case UOP_IOR: case UOP_IXOR: case UOP_ISHR: case UOP_ISHL:
        nk = 2;
        break;
      case UOP_IWHERE:
        nk = 3;
        break;
      default:
        break;
    }
  }
  for (u32 k = 0; k < nk; k++) {
    kids[k] = node_id(heap_read(term_val(t) + k));
  }
  if (nseen == capseen) {
    capseen = capseen ? 2 * capseen : 1024;
    seen    = realloc(seen, capseen * sizeof *seen);
  }
  seen[nseen++] = t;
  u32 id = nseen;
  fprintf(out, "%s{%u, ", id == 1 ? "" : ",\n  ", id);
  i64 v;
  if (uop_iconst_value(t, &v)) {
    fprintf(out, "\"CONST\", %lld}", (long long)v);
    return id;
  }
  if (term_tag(t) != TAG_UOP) {
    fprintf(out, "\"LEAF\", \"tag%u\"}", term_tag(t));
    return id;
  }
  switch (term_ext(t)) {
    case UOP_IADD: fprintf(out, "\"IADD\", %u, %u}", kids[0], kids[1]); break;
    case UOP_ISUB: fprintf(out, "\"ISUB\", %u, %u}", kids[0], kids[1]); break;
    case UOP_IMUL: fprintf(out, "\"IMUL\", %u, %u}", kids[0], kids[1]); break;
    case UOP_IDIV: fprintf(out, "\"IDIV\", %u, %u}", kids[0], kids[1]); break;
    case UOP_IMOD: fprintf(out, "\"IMOD\", %u, %u}", kids[0], kids[1]); break;
    case UOP_ILT:  fprintf(out, "\"ILT\", %u, %u}", kids[0], kids[1]); break;
    case UOP_IAND: fprintf(out, "\"IAND\", %u, %u}", kids[0], kids[1]); break;
    case UOP_IOR:  fprintf(out, "\"IOR\", %u, %u}", kids[0], kids[1]); break;
    case UOP_IXOR: fprintf(out, "\"IXOR\", %u, %u}", kids[0], kids[1]); break;
    case UOP_ISHR: fprintf(out, "\"ISHR\", %u, %u}", kids[0], kids[1]); break;
    case UOP_ISHL: fprintf(out, "\"ISHL\", %u, %u}", kids[0], kids[1]); break;
    case UOP_IWHERE: fprintf(out, "\"IWHERE\", %u, %u, %u}", kids[0], kids[1], kids[2]); break;
    case UOP_INVALID: fprintf(out, "\"INVALID\"}"); break;
    case UOP_RANGE: {
      u32 ext = uop_range_extent(t);
      if (ext & KVAR_FLAG) {
        fprintf(out, "\"RANGE\", %u, \"kvar%u\"}", uop_range_axis_id(t), ext & ~KVAR_FLAG);
      } else {
        fprintf(out, "\"RANGE\", %u, %u}", uop_range_axis_id(t), ext);
      }
      break;
    }
    default: fprintf(out, "\"LEAF\", %u}", term_ext(t)); break;
  }
  return id;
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

static int same_step(UopCertStep const *x, UopCertStep const *y) {
  return x->opcode == y->opcode && x->a == y->a && x->b == y->b && x->c == y->c;
}

int main(int argc, char **argv) {
  if (argc != 2) {
    fprintf(stderr, "usage: %s OUT.wl\n", argv[0]);
    return 2;
  }
  thvm_init();
  uop_cert_begin();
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
  uop_cert_end();

  out = fopen(argv[1], "w");
  if (out == NULL) {
    perror(argv[1]);
    return 2;
  }
  fprintf(out, "<|\"Nodes\" -> {\n  ");
  u32 *ids = malloc(5 * (u64)uop_cert_len * sizeof *ids);
  u32  kept = 0;
  for (u32 i = 0; i < uop_cert_len; i++) {
    UopCertStep const *s = &uop_cert_steps[i];
    int dup = 0;
    for (u32 j = 0; j < i && !dup; j++) {
      dup = same_step(s, &uop_cert_steps[j]);
    }
    if (dup) {
      continue;
    }
    u32 *r = &ids[5 * kept++];
    r[0] = i;
    r[1] = node_id(s->a);
    r[2] = node_id(s->b);
    r[3] = s->opcode == UOP_IWHERE ? node_id(s->c) : 0;
    r[4] = node_id(s->result);
  }
  fprintf(out, "},\n\"Steps\" -> {\n");
  u32 untagged = 0;
  for (u32 k = 0; k < kept; k++) {
    u32 const *r = &ids[5 * k];
    UopCertStep const *s = &uop_cert_steps[r[0]];
    untagged += s->rule == NULL;
    fprintf(out, "%s  {%s%s%s, \"%s\", %u, %u, ", k == 0 ? "" : ",\n",
            s->rule ? "\"" : "", s->rule ? s->rule : "None", s->rule ? "\"" : "", opname(s->opcode), r[1], r[2]);
    if (s->opcode == UOP_IWHERE) {
      fprintf(out, "%u, ", r[3]);
    }
    fprintf(out, "%u}", r[4]);
  }
  fprintf(out, "}|>\n");
  fclose(out);
  fprintf(stderr, "%u steps, %u distinct, %u nodes, %u with no rule\n", uop_cert_len, kept, nseen, untagged);
  return ok ? 0 : 1;
}
