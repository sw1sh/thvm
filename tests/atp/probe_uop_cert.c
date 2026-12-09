// probe_uop_cert.c -- the index simplifier's certificate on real kernels.
//
//   bin/probe_uop_cert OUT.wl
//
// Realizes a set of tensor programs on the CPU (convolutions with stride,
// padding, dilation and groups, a transposed convolution, pooling, a matmul
// with a transposed operand, softmax, layernorm, tri and a chain of movement
// ops) with uop_cert_begin() on, and writes every rewrite the index simplifier
// made as a Wolfram Language expression (uop_cert_write, src/uop/cert.c).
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

  FILE *out = fopen(argv[1], "w");
  if (out == NULL) {
    perror(argv[1]);
    return 2;
  }
  u32 nodes, untagged;
  u32 kept = uop_cert_write(out, &nodes, &untagged);
  fclose(out);
  fprintf(stderr, "%u steps, %u distinct, %u nodes, %u with no rule\n", uop_cert_len, kept, nodes, untagged);
  return ok ? 0 : 1;
}
