// A captured net as one C function without state, which needs no thvm, BLAS or
// malloc: tinygrad's export_model for clang (extra/export_model.py).  The
// kernels are the CPU JIT's text and the weights constants.  The buffers in
// between are on the stack, where tinygrad has globals, so several threads may
// call it.

typedef enum { JX_INPUT, JX_OUTPUT, JX_LOCAL, JX_WEIGHT } JitExportKind;

typedef struct {
  JitCapture const *c;
  u32 const        *outs;
  u32               n_outs;
  char const       *name;
  FILE             *fp;
} JitExport;

typedef struct {
  JitExportKind kind;
  u32           id;             // the input's or output's place, or the buf_id
  u32           dtype;
} JitExportArray;

static u32 const *jit_op_inputs(JitCaptureOp const *op) {
  return op->heap_in_buf_ids != NULL ? op->heap_in_buf_ids : op->in_buf_ids;
}

// The array that op `at` reads at `pos`, or writes where pos is JIT_INPUT_OUT_POS.
static JitExportArray jit_export_array(JitExport const *x, u32 at, u32 pos) {
  JitCaptureOp const *op = &x->c->ops[at];
  KernelEntry const  *ke = &KERNELS[op->kid];
  int  out = pos == JIT_INPUT_OUT_POS;
  u32  id  = out ? op->out_buf_id : jit_op_inputs(op)[pos];
  JitExportArray a = { JX_WEIGHT, id, out ? ke->output_dtype : ke->input_dtypes[pos] };
  for (u32 i = 0; i < x->c->n_sites; i++) {
    JitInputSite const *s = &x->c->sites[i];
    if (s->op_index == at && s->pos == pos) return (JitExportArray){ JX_INPUT, s->slot_index, a.dtype };
  }
  for (u32 i = 0; i < x->n_outs; i++) {
    if (x->outs[i] == id) return (JitExportArray){ JX_OUTPUT, i, a.dtype };
  }
  for (u32 i = 0; i < x->c->n_ops; i++) {
    if (!x->c->ops[i].replay_skip && x->c->ops[i].out_buf_id == id) a.kind = JX_LOCAL;
  }
  return a;
}

static void jit_export_name(JitExport const *x, JitExportArray a) {
  switch (a.kind) {
    case JX_INPUT:  fprintf(x->fp, "in%u", a.id); break;
    case JX_OUTPUT: fprintf(x->fp, "out%u", a.id); break;
    case JX_LOCAL:  fprintf(x->fp, "b%u_%u", a.id, a.dtype); break;
    case JX_WEIGHT: fprintf(x->fp, "%s_w%u", x->name, a.id); break;
  }
}

static int jit_export_value(u32 dtype, void const *data, u64 i, FILE *fp) {
  switch (dtype) {
    case DT_FP32: {
      f32 v = ((f32 const *)data)[i];
      if (isfinite(v)) {
        u32 bits;
        memcpy(&bits, &v, sizeof bits);
        rmu_emit_c_f32(bits, fp);
      } else {
        fputs(isnan(v) ? "NAN" : v < 0 ? "-INFINITY" : "INFINITY", fp);
      }
      return 1;
    }
    case DT_INT32:
      // -2^31 has no literal of its own.
      fprintf(fp, "(int)%lld", (long long)((i32 const *)data)[i]);
      return 1;
    case DT_UINT8:
    case DT_BOOL:
      fprintf(fp, "%u", ((u8 const *)data)[i]);
      return 1;
    default:
      return 0;
  }
}

// Why the capture has no such function, or NULL.
static char const *jit_export_refusal(JitExport const *x) {
  JitCapture const *c = x->c;
  for (u32 i = 0; i < c->n_ops; i++) {
    JitCaptureOp const *op = &c->ops[i];
    if (op->replay_skip) continue;
    if (op->kind != JIT_OP_DISPATCH) return "it assigns to a tensor or gathers a view";
    if (jit_dispatch_output_backend(op) != &CPU_BACKEND) return "it does not run on the CPU";
    KernelEntry const *ke = &KERNELS[op->kid];
    u32 var;
    if (!cpu_jit_eligible(ke) || kernel_is_custom(ke)) return "a kernel has no C text";
    if (kvar_collect_from_dag(ke->cached_lift.store_root, &var, 1) != 0) return "a kernel's shape is symbolic";
    for (u32 j = 0; j < op->n_inputs; j++) {
      if (jit_export_array(x, i, j).kind == JX_INPUT) continue;
      // A buffer the net writes only later holds the last call's value.
      int before = 0, later = 0;
      for (u32 k = 0; k < c->n_ops; k++) {
        if (!c->ops[k].replay_skip && c->ops[k].out_buf_id == jit_op_inputs(op)[j]) {
          before |= k < i;
          later  |= k >= i;
        }
      }
      if (later && !before) return "it keeps a value from call to call";
    }
  }
  return NULL;
}

// The weights and, at the head of the function, the arrays on the stack; each
// once, at the first op that names it.
static int jit_export_arrays(JitExport const *x, JitExportKind kind) {
  JitCapture const *c = x->c;
  for (u32 i = 0; i < c->n_ops; i++) {
    JitCaptureOp const *op = &c->ops[i];
    for (u32 j = 0; !op->replay_skip && j <= op->n_inputs; j++) {
      JitExportArray a = jit_export_array(x, i, j < op->n_inputs ? j : JIT_INPUT_OUT_POS);
      int seen = a.kind != kind;
      for (u32 k = 0; !seen && k <= i; k++) {
        JitCaptureOp const *was = &c->ops[k];
        for (u32 l = 0; !seen && !was->replay_skip && l <= was->n_inputs && (k < i || l < j); l++) {
          JitExportArray o = jit_export_array(x, k, l < was->n_inputs ? l : JIT_INPUT_OUT_POS);
          seen = o.kind == a.kind && o.id == a.id && o.dtype == a.dtype;
        }
      }
      if (seen) continue;
      u64 n = cpu_buf_nbytes(a.id) / dtype_itemsize(a.dtype);
      fprintf(x->fp, "%s %s ", kind == JX_WEIGHT ? "static const" : "  _Alignas(64)", rmu_c_type_name(a.dtype));
      jit_export_name(x, a);
      fprintf(x->fp, "[%llu]", (unsigned long long)n);
      for (u64 k = 0; kind == JX_WEIGHT && k < n; k++) {
        fputs(k == 0 ? " = {" : k % 8 == 0 ? ",\n  " : ", ", x->fp);
        if (!jit_export_value(a.dtype, CPU_BUFS[a.id].data, k, x->fp)) return 0;
      }
      fputs(kind == JX_WEIGHT ? "};\n" : ";\n", x->fp);
    }
  }
  return 1;
}

// Prints each distinct kernel once and gives op i's in kernel_of[i].
static char const *jit_export_kernels(JitExport const *x, u32 *kernel_of) {
  static char const SIGNATURE[] = "\nvoid k(";
  JitCapture const *c   = x->c;
  char            **src = calloc(c->n_ops ? c->n_ops : 1, sizeof *src);
  u32               n   = 0;
  int               calls_helper = 0;
  char const       *why = NULL;
  for (u32 i = 0; i < c->n_ops && why == NULL; i++) {
    if (c->ops[i].replay_skip) continue;
    char *text = cpu_jit_render_canon(&KERNELS[c->ops[i].kid]);
    char *fun  = text != NULL ? strstr(text, SIGNATURE) : NULL;
    if (fun == NULL) {
      why = "a kernel has no C text";
      free(text);
      break;
    }
    calls_helper |= strstr(fun, "thvm_") != NULL;
    u32 k = 0;
    while (k < n && strcmp(src[k], text) != 0) k++;
    kernel_of[i] = k;
    if (k < n) {
      free(text);
    } else {
      src[n++] = text;
    }
  }
  for (u32 k = 0; k < n; k++) {
    char const *fun = strstr(src[k], SIGNATURE) + 1;
    if (k == 0 && why == NULL) {
      // The kernels share the head of the first.  Its helpers have the names of
      // thvm's own, so a file that needs none compiles inside thvm too.
      char const *helpers = strstr(src[k], "#ifndef THVM_XEXP2F\n"), *past = helpers;
      if (helpers != NULL && !calls_helper) past = strstr(helpers, "\n#endif\n") + strlen("\n#endif\n");
      if (helpers == NULL) helpers = past = fun;
      fwrite(src[k], 1, (size_t)(helpers - src[k]), x->fp);
      fwrite(past, 1, (size_t)(fun - past), x->fp);
    }
    if (why == NULL) fprintf(x->fp, "static void %s_k%u(%s", x->name, k, fun + strlen(SIGNATURE) - 1);
    free(src[k]);
  }
  free(src);
  return why;
}

static void jit_export_params(JitExport const *x) {
  JitCapture const *c = x->c;
  for (u32 p = 0; p < c->n_inputs_decl + x->n_outs; p++) {
    JitExportArray a = p < c->n_inputs_decl ? (JitExportArray){ JX_INPUT, p, 0 }
                                            : (JitExportArray){ JX_OUTPUT, p - c->n_inputs_decl, 0 };
    char const *type = "void";     // an input the net does not read
    for (u32 i = 0; i < c->n_ops; i++) {
      JitCaptureOp const *op = &c->ops[i];
      for (u32 j = 0; !op->replay_skip && j <= op->n_inputs; j++) {
        JitExportArray o = jit_export_array(x, i, j < op->n_inputs ? j : JIT_INPUT_OUT_POS);
        if (o.kind == a.kind && o.id == a.id) type = rmu_c_type_name(o.dtype);
      }
    }
    fprintf(x->fp, "%s%s%s *", p ? ", " : "", a.kind == JX_INPUT ? "const " : "", type);
    jit_export_name(x, a);
  }
}

// Writes capture `slot` to fp as `void name(const T *in0, .., U *out0, ..)`: the
// declared inputs, then the buffers `outs`.  NULL, or why it cannot be written.
fn char const *jit_export(u32 slot, u32 const *outs, u32 n_outs, char const *name, FILE *fp) {
  if (slot == 0 || slot >= JIT_CAPTURE_NSLOTS || !JIT_CAPTURES[slot].in_use) return "there is no such capture";
  JitCapture *c = &JIT_CAPTURES[slot];
  jit_capture_build_input_sites(c);
  JitExport   x   = { c, outs, n_outs, name, fp };
  char const *why = jit_export_refusal(&x);
  if (why != NULL) return why;
  fputs("// Written by thvm (jit_export) from a captured net; not for editing.\n"
        "#pragma GCC diagnostic push\n"
        "#pragma GCC diagnostic ignored \"-Wunknown-pragmas\"\n"
        "#pragma GCC diagnostic ignored \"-Wunused-function\"\n"
        "#pragma GCC diagnostic ignored \"-Wpedantic\"\n"
        "#pragma GCC diagnostic ignored \"-Wsign-compare\"\n"
        "#pragma GCC diagnostic ignored \"-Wunused-parameter\"\n"
        // gcc vectorizes little at -O2: 3.1 us a call against 1.2 (docs/NN/export.md).
        "#ifndef __clang__\n"
        "#pragma GCC push_options\n"
        "#pragma GCC optimize (\"O3\")\n"
        "#endif\n", fp);
  u32 *kernel_of = calloc(c->n_ops ? c->n_ops : 1, sizeof *kernel_of);
  why = jit_export_kernels(&x, kernel_of);
  if (why == NULL && !jit_export_arrays(&x, JX_WEIGHT)) why = "a weight is no float32, int32 or 8-bit integer";
  if (why != NULL) {
    free(kernel_of);
    return why;
  }
  fprintf(fp, "void %s(", name);
  jit_export_params(&x);
  fputs(") {\n", fp);
  (void)jit_export_arrays(&x, JX_LOCAL);
  for (u32 i = 0; i < c->n_ops; i++) {
    JitCaptureOp *op = &c->ops[i];
    if (op->replay_skip) continue;
    JitExportArray out = jit_export_array(&x, i, JIT_INPUT_OUT_POS);
    // A new buffer of thvm's is zero, which shows where a kernel writes a part.
    u64 bytes = cpu_buf_nbytes(op->out_buf_id);
    int first = 1;
    for (u32 k = 0; k < i; k++) first &= c->ops[k].replay_skip || c->ops[k].out_buf_id != op->out_buf_id;
    if ((first || jit_replay_zero_first(op))
        && uop_dag_store_full_bytes(KERNELS[op->kid].cached_lift.store_root) != bytes) {
      fputs("  memset(", fp);
      jit_export_name(&x, out);
      fprintf(fp, ", 0, %llu);\n", (unsigned long long)bytes);
    }
    fprintf(fp, "  %s_k%u(", name, kernel_of[i]);
    jit_export_name(&x, out);
    fputs(", (const void *const[]){ ", fp);
    for (u32 j = 0; j < op->n_inputs; j++) {
      if (j) fputs(", ", fp);
      jit_export_name(&x, jit_export_array(&x, i, j));
    }
    fputs(op->n_inputs ? " }, 0, 0, 0);\n" : "0 }, 0, 0, 0);\n", fp);
  }
  fputs("}\n"
        "#ifndef __clang__\n"
        "#pragma GCC pop_options\n"
        "#endif\n"
        "#pragma GCC diagnostic pop\n", fp);
  free(kernel_of);
  return NULL;
}
