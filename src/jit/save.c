// jit/save.c - a capture as a file, and back (tinygrad engine/jit.py:183-218 at
// 3f62a5df, jit_save and jit_load).
//
// The file is a .safetensors file.  Its tensors are the bytes the capture reads
// and no kernel makes (weights, state); its metadata holds the capture as text
// (`jit`, with its `checksum`), one record after another, each ended by ';', then
// the caller's own entries:
//
//   B kind nbytes at          a buffer: i(nput, at = its number), w(eight, at =
//                             its data offset), r(ef, at = its number among the
//                             refs) or t(emporary)
//   T buf dtype nviews view.. a tensor: a view is ndim dims.. strides.. offset
//                             contiguous, the innermost first
//   N op n cell..             a node of a kernel's graph: a cell is @i, node i, or
//                             the hexadecimal bits of a number
//   K ..                      a kernel (jit_save_kernel)
//   D kernel zero out n in..  a dispatch, by buffer
//   A dst src                 an assign, by tensor
//   G src dst tensor          a gather of the tensor's view
//   R tensor                  a result
//
// A kernel is saved as its optimized graph, so a loaded one takes the same route
// as before (BLAS, compiled, walked); jit_load compiles them all at once or finds
// that build in the disk cache.  A load skips building the graph, scheduling it and
// optimizing its kernels.

#define JIT_SAVE_FORMAT "thvm-jit-1"
#define JIT_SAVE_ALIGN  256
#define JIT_REF_WHY     "a ref is no whole buffer on the capture's device; use its contiguous copy"
#define JIT_DAMAGED     "the file is damaged"

typedef struct {
  JitCapture *c;
  FILE       *fp;
  u32 const  *refs;
  u32         n_refs;
  UOpMap      nodes;       // heap location + 1 -> node number + 1
  u32         n_nodes;
  u32        *bufs;        // the buffer ids, in the order of their B records
  char       *kinds;
  u64        *ats;
  u32         n_bufs, cap_bufs;
  u32        *tens;        // the tensor ids, in the order of their T records
  u32         n_tens, cap_tens;
  u32        *kids;        // the kernel ids, in the order of their K records
  u32         n_kids;
  Backend    *backend;
  u64         data;        // bytes of weights so far
  char const *why;
} JitSave;

// FNV-1a (Fowler, Noll, Vo): any one changed character changes it.
static u64 jit_save_checksum(char const *text, u32 device) {
  u64 h = 0xcbf29ce484222325ull ^ device;
  for (; *text != '\0'; text++) h = (h ^ (u8)*text) * 0x100000001b3ull;
  return h;
}

static u32 jit_save_find(u32 const *ids, u32 n, u32 id) {
  for (u32 i = 0; i < n; i++) {
    if (ids[i] == id) return i;
  }
  return n;
}

static void *jit_save_grow(void *p, u32 n, u32 *cap, size_t size) {
  if (n < *cap) return p;
  *cap = *cap ? 2 * *cap : 64;
  p = realloc(p, *cap * size);
  if (p == NULL) thvm_fatal("jit_save: out of memory");
  return p;
}

// The number of buffer `id`, writing its record the first time; `makes` says
// that the op which touches it writes it anew.
static u32 jit_save_buf(JitSave *s, u32 id, int makes) {
  u32 at = jit_save_find(s->bufs, s->n_bufs, id);
  if (at < s->n_bufs) return at;
  u32 cap = s->cap_bufs;
  s->bufs  = jit_save_grow(s->bufs, s->n_bufs, &s->cap_bufs, sizeof *s->bufs);
  if (cap != s->cap_bufs) {
    s->kinds = realloc(s->kinds, s->cap_bufs);
    s->ats   = realloc(s->ats, s->cap_bufs * sizeof *s->ats);
    if (s->kinds == NULL || s->ats == NULL) thvm_fatal("jit_save: out of memory");
  }
  u64  nbytes = s->backend->buf_nbytes(id);
  u32  input  = jit_save_find(s->c->input_buf_ids, s->c->n_inputs_decl, id);
  u32  ref    = jit_save_find(s->refs, s->n_refs, id);
  char kind   = 't';
  u64  where  = 0;
  if (input < s->c->n_inputs_decl) {
    kind  = 'i';
    where = input;
  } else if (ref < s->n_refs) {
    kind  = 'r';
    where = ref;
  } else if (!makes) {
    kind    = 'w';
    where   = s->data;
    s->data = (s->data + nbytes + JIT_SAVE_ALIGN - 1) / JIT_SAVE_ALIGN * JIT_SAVE_ALIGN;
  }
  s->bufs [at] = id;
  s->kinds[at] = kind;
  s->ats  [at] = where;
  s->n_bufs++;
  fprintf(s->fp, "B %c %llu %llu;", kind, (unsigned long long)nbytes, (unsigned long long)where);
  return at;
}

static void jit_save_view(FILE *fp, View const *v) {
  fprintf(fp, " %u", v->shape.ndim);
  for (u32 d = 0; d < v->shape.ndim; d++) fprintf(fp, " %u", v->shape.dims[d]);
  for (u32 d = 0; d < v->shape.ndim; d++) fprintf(fp, " %lld", (long long)v->strides[d]);
  fprintf(fp, " %lld %u", (long long)v->offset, v->contiguous);
}

static void jit_save_views(FILE *fp, u32 buf, u32 dtype, u32 nviews, View const *prior, View const *view) {
  fprintf(fp, "T %u %u %u", buf, dtype, nviews);
  for (u32 i = 0; i < nviews; i++) jit_save_view(fp, &prior[i]);
  jit_save_view(fp, view);
  fputc(';', fp);
}

// The number of tensor `tid`, writing its record the first time.  A tensor whose
// buffer no op touches (an intermediate the packing moved) stands on buffer
// `buf`, the one its op uses.
static u32 jit_save_tensor(JitSave *s, u32 tid, u32 buf) {
  for (u32 i = 0; i < s->n_tens; i++) {
    if (s->tens[2 * i] == tid && s->tens[2 * i + 1] == buf) return i;
  }
  TenDesc const *t = &TENS[tid];
  if (t->backend != s->backend) s->why = "it runs on more than one device";
  if (t->assign_kvar_id != 0)   s->why = "it writes at an offset that a Variable gives";
  s->tens = jit_save_grow(s->tens, s->n_tens, &s->cap_tens, 2 * sizeof *s->tens);
  s->tens[2 * s->n_tens]     = tid;
  s->tens[2 * s->n_tens + 1] = buf;
  jit_save_views(s->fp, buf, t->dtype, t->nviews, t->prior_views, &t->view);
  return s->n_tens++;
}

// The number of node `root`, writing the records of the nodes below it first.
static u32 jit_save_node(JitSave *s, Term root) {
  Term *open = NULL;
  u32   n = 0, cap = 0;
  open = jit_save_grow(open, n, &cap, sizeof *open);
  open[n++] = root;
  while (n > 0) {
    Term t     = open[n - 1];
    u64  loc   = term_val(t);
    u32  cells = term_cells(t, HEAP);
    Term got   = 0;
    if (uop_map_get(&s->nodes, loc + 1, &got)) {
      n--;
      continue;
    }
    u32 below = n;
    for (u32 i = 0; i < cells; i++) {
      Term c = heap_read(loc + i);
      if (term_tag(c) == TAG_UOP && !uop_map_get(&s->nodes, term_val(c) + 1, &got)) {
        open = jit_save_grow(open, n, &cap, sizeof *open);
        open[n++] = c;
      } else if (term_tag(c) != TAG_UOP && term_tag(c) != TAG_NUM) {
        s->why = "a kernel's graph holds a term that is no number";
      }
    }
    if (n > below) continue;
    fprintf(s->fp, "N %u %u", term_ext(t), cells);
    for (u32 i = 0; i < cells; i++) {
      Term c = heap_read(loc + i);
      if (term_tag(c) == TAG_UOP && uop_map_get(&s->nodes, term_val(c) + 1, &got)) {
        fprintf(s->fp, " @%u", (u32)got - 1);
      } else {
        fprintf(s->fp, " %llx", (unsigned long long)c);
      }
    }
    fputc(';', s->fp);
    uop_map_put(&s->nodes, loc + 1, (Term)(++s->n_nodes));
    n--;
  }
  free(open);
  Term got = 0;
  uop_map_get(&s->nodes, term_val(root) + 1, &got);
  return (u32)got - 1;
}

// K out-tensor dtype numel ndim dims.. no_opts stores_target n_opts (op axis arg)..
//   store-node out-node n (tensor|- dtype numel composed node|-)..
static u32 jit_save_kernel(JitSave *s, JitCaptureOp const *op) {
  u32 at = jit_save_find(s->kids, s->n_kids, op->kid);
  if (at < s->n_kids) return at;
  KernelEntry const *ke  = &KERNELS[op->kid];
  u32 const         *ids = jit_op_inputs(op);
  KernelUopLift const *lift = &ke->cached_lift;
  u32 vars[KVAR_USED_CAP];
  if (kernel_is_custom(ke)) {
    s->why = "it runs a custom kernel";
    return 0;
  }
  if (ke->stripped || lift->store_root == 0) {
    s->why = "a kernel has no graph";
    return 0;
  }
  if (kvar_collect_from_dag(lift->store_root, vars, KVAR_USED_CAP) != 0) {
    s->why = "a kernel has a symbolic size";
    return 0;
  }
  // The records a K record points to go before it.
  u32 out   = jit_save_tensor(s, ke->output_tid, jit_save_buf(s, op->out_buf_id, 1));
  u32 store = jit_save_node(s, lift->store_root);
  u32 obuf  = jit_save_node(s, lift->out_buf);
  u32 *in   = malloc((2 * (size_t)ke->n_inputs + 1) * sizeof *in);
  if (in == NULL) thvm_fatal("jit_save: out of memory");
  for (u32 i = 0; i < ke->n_inputs; i++) {
    u32 tid = ke->input_tids[i];
    in[2 * i]     = tid != 0 && tid < TENS_NEXT ? jit_save_tensor(s, tid, jit_save_buf(s, ids[i], 0)) + 1 : 0;
    in[2 * i + 1] = i < lift->n_inputs && lift->in_bufs[i] != 0 ? jit_save_node(s, lift->in_bufs[i]) + 1 : 0;
  }
  KpSchedule const *plan = ke->schedule;
  fprintf(s->fp, "K %u %u %u %u", out, ke->output_dtype, ke->output_numel, ke->output_shape.ndim);
  for (u32 d = 0; d < ke->output_shape.ndim; d++) fprintf(s->fp, " %u", ke->output_shape.dims[d]);
  u32 n_opts = plan != NULL ? plan->n_applied : 0;
  fprintf(s->fp, " %u %u %u", ke->no_opts, ke->stores_target, n_opts);
  for (u32 i = 0; i < n_opts; i++) {
    fprintf(s->fp, " %u %u %u", plan->applied_opts[i].op, plan->applied_opts[i].axis, plan->applied_opts[i].arg);
  }
  fprintf(s->fp, " %u %u %u %u", store, obuf, ke->n_inputs, lift->n_inputs);
  for (u32 i = 0; i < ke->n_inputs; i++) {
    fprintf(s->fp, " %u %u %u %u %u", in[2 * i], ke->input_dtypes[i], ke->input_numels[i],
            ke->input_chain_composed[i], in[2 * i + 1]);
  }
  fputc(';', s->fp);
  free(in);
  s->kids[s->n_kids] = op->kid;
  return s->n_kids++;
}

static void jit_save_op(JitSave *s, JitCaptureOp *op) {
  switch (op->kind) {
    case JIT_OP_DISPATCH: {
      u32 const *ids = jit_op_inputs(op);
      if (jit_dispatch_output_backend(op) != s->backend) {
        s->why = "it runs on more than one device";
        return;
      }
      // Inputs first: a buffer the kernel reads and writes brings its bytes.
      for (u32 j = 0; j < op->n_inputs; j++) jit_save_buf(s, ids[j], 0);
      jit_save_buf(s, op->out_buf_id, !KERNELS[op->kid].stores_target);
      u32 k = jit_save_kernel(s, op);
      if (s->why != NULL) return;
      fprintf(s->fp, "D %u %d %u %u", k, op->replay_packed || op->replay_zero,
              jit_save_find(s->bufs, s->n_bufs, op->out_buf_id), op->n_inputs);
      for (u32 j = 0; j < op->n_inputs; j++) fprintf(s->fp, " %u", jit_save_find(s->bufs, s->n_bufs, ids[j]));
      fputc(';', s->fp);
      return;
    }
    case JIT_OP_ASSIGN: {
      u32 dst = op->assign_dst_tid, src = op->assign_src_tid;
      if (dst == 0 || dst >= TENS_NEXT || src == 0 || src >= TENS_NEXT) {
        s->why = "an assign has no tensor";
        return;
      }
      u32 sbuf = jit_save_buf(s, op->assign_src_buf != 0 ? op->assign_src_buf : TENS[src].buf_id, 0);
      u32 dbuf = jit_save_buf(s, op->assign_dst_buf != 0 ? op->assign_dst_buf : TENS[dst].buf_id, 0);
      u32 to = jit_save_tensor(s, dst, dbuf), from = jit_save_tensor(s, src, sbuf);
      fprintf(s->fp, "A %u %u;", to, from);
      return;
    }
    case JIT_OP_GATHER: {
      u32 from = jit_save_buf(s, op->gather_src_buf, 0);
      u32 to   = jit_save_buf(s, op->gather_dst_buf, 1);
      if ((Backend *)op->gather_backend != s->backend) {
        s->why = "it runs on more than one device";
        return;
      }
      // The view is the op's own, in no TenDesc.
      s->tens = jit_save_grow(s->tens, s->n_tens, &s->cap_tens, 2 * sizeof *s->tens);
      s->tens[2 * s->n_tens] = s->tens[2 * s->n_tens + 1] = 0xFFFFFFFFu;
      jit_save_views(s->fp, from, op->gather_dtype, op->gather_nviews, op->gather_prior, &op->gather_view);
      fprintf(s->fp, "G %u %u %u;", from, to, s->n_tens++);
      return;
    }
  }
}

static int jit_save_pad(FILE *fp, u64 at, char with) {
  for (; at % JIT_SAVE_ALIGN != 0; at++) {
    if (fputc(with, fp) == EOF) return 0;
  }
  return 1;
}

static int jit_save_data(JitSave const *s, FILE *fp) {
  u64 at = 0;
  for (u32 i = 0; i < s->n_bufs; i++) {
    if (s->kinds[i] != 'w') continue;
    u64 nbytes = s->backend->buf_nbytes(s->bufs[i]);
    void *bytes = malloc(nbytes ? nbytes : 1);
    int ok = bytes != NULL && s->backend->buf_read(s->bufs[i], bytes, nbytes) == 0
             && fwrite(bytes, 1, nbytes, fp) == nbytes && jit_save_pad(fp, at + nbytes, 0);
    free(bytes);
    if (!ok) return 0;
    at = (at + nbytes + JIT_SAVE_ALIGN - 1) / JIT_SAVE_ALIGN * JIT_SAVE_ALIGN;
  }
  return 1;
}

// The buffers of refs[], the tensors that a file leaves to its reader; NULL if one
// is no whole buffer on the device.
static u32 *jit_ref_bufs(Term const *refs, u32 n, Backend const *backend) {
  u32 *ids = malloc((n + 1) * sizeof *ids);
  if (ids == NULL) thvm_fatal("jit_save: out of memory");
  for (u32 i = 0; i < n; i++) {
    u32 tid = term_tag(refs[i]) == TAG_TEN ? (u32)term_val(refs[i]) : 0;
    if (!tensor_is_base(tid) || TENS[tid].buf_id == 0 || TENS[tid].backend != backend) {
      free(ids);
      return NULL;
    }
    ids[i] = TENS[tid].buf_id;
  }
  return ids;
}

// Writes capture `slot` to `path`.  rets[] are the terms it returns, each a view of
// a buffer; refs[] the tensors that the load gets from its caller; `more` the
// caller's own metadata, as the JSON text `,"key":"value"..`.  NULL, or why it
// cannot be saved.
fn char const *jit_save(u32 slot, Term const *rets, u32 n_rets, Term const *refs, u32 n_refs,
                        char const *more, char const *path) {
  if (slot == 0 || slot >= JIT_CAPTURE_NSLOTS || !JIT_CAPTURES[slot].in_use) return "there is no such capture";
  JitCapture *c = &JIT_CAPTURES[slot];
  JitSave s = { .c = c, .n_refs = n_refs };
  for (u32 i = 0; i < c->n_ops && s.backend == NULL; i++) {
    if (c->ops[i].replay_skip || c->ops[i].kind != JIT_OP_DISPATCH) continue;
    s.backend = jit_dispatch_output_backend(&c->ops[i]);
  }
  if (s.backend == NULL || s.backend->buf_nbytes == NULL) return "it runs no kernel";
  u32 *ref_ids = jit_ref_bufs(refs, n_refs, s.backend);
  if (ref_ids == NULL) return JIT_REF_WHY;
  s.refs = ref_ids;
  // The last replay left its own inputs in the ops.
  jit_capture_bind_inputs(c, c->input_buf_ids, c->n_inputs_decl);
  char  *text = NULL;
  size_t len  = 0;
  s.fp   = open_memstream(&text, &len);
  s.kids = malloc((c->n_ops + 1) * sizeof *s.kids);
  if (s.fp == NULL || s.kids == NULL) thvm_fatal("jit_save: out of memory");
  for (u32 i = 0; i < c->n_ops && s.why == NULL; i++) {
    if (!c->ops[i].replay_skip) jit_save_op(&s, &c->ops[i]);
  }
  for (u32 i = 0; i < n_rets && s.why == NULL; i++) {
    Term t   = term_resolve(rets[i]);
    u32  tid = term_tag(t) == TAG_TEN ? (u32)term_val(t) : view_resolve(t);
    if (tid == 0 || tid >= TENS_NEXT || TENS[tid].buf_id == 0 || TENS[tid].backend != s.backend) {
      s.why = "a result is no view of a buffer on its device; return x.contiguous()";
      break;
    }
    u32 at = jit_save_tensor(&s, tid, jit_save_buf(&s, TENS[tid].buf_id, 0));
    fprintf(s.fp, "R %u;", at);
  }
  fclose(s.fp);

  FILE *fp = s.why == NULL ? fopen(path, "wb") : NULL;
  if (s.why == NULL && fp == NULL) s.why = "the file cannot be written";
  if (fp != NULL) {
    char  *head = NULL;
    size_t hlen = 0;
    FILE  *hp   = open_memstream(&head, &hlen);
    if (hp == NULL) thvm_fatal("jit_save: out of memory");
    fprintf(hp, "{\"__metadata__\":{\"format\":\"%s\",\"device\":\"%u\",\"checksum\":\"%016llx\",\"jit\":\"%s\"%s}",
            JIT_SAVE_FORMAT, s.backend->id, (unsigned long long)jit_save_checksum(text, s.backend->id), text, more);
    for (u32 i = 0; i < s.n_bufs; i++) {
      if (s.kinds[i] != 'w') continue;
      unsigned long long n = s.backend->buf_nbytes(s.bufs[i]), at = s.ats[i];
      fprintf(hp, ",\"%u\":{\"dtype\":\"U8\",\"shape\":[%llu],\"data_offsets\":[%llu,%llu]}", i, n, at, at + n);
    }
    fputc('}', hp);
    fclose(hp);
    u64 size = (8 + hlen + JIT_SAVE_ALIGN - 1) / JIT_SAVE_ALIGN * JIT_SAVE_ALIGN - 8;
    int ok = fwrite(&size, 8, 1, fp) == 1 && fwrite(head, 1, hlen, fp) == hlen
             && jit_save_pad(fp, 8 + hlen, ' ') && jit_save_data(&s, fp);
    ok = fclose(fp) == 0 && ok;
    if (!ok) {
      s.why = "the file cannot be written";
      unlink(path);
    }
    free(head);
  }
  uop_map_free(&s.nodes);
  free(text); free(s.kids); free(s.bufs); free(s.kinds); free(s.ats); free(s.tens); free(ref_ids);
  return s.why;
}

// === Load ===

typedef struct {
  char const *p;           // the next record
  int         bad;
  Backend    *backend;
  char const *path;
  u64         start;       // the file offset of the data
  u32 const  *refs;
  u32         n_refs;
  u32 *bufs;  u32 n_bufs, cap_bufs;
  char *kinds;
  u64 *ats;
  u64 *sizes;
  u32 *tens;  u32 n_tens, cap_tens;
  Term *nodes; u32 n_nodes, cap_nodes;
  u32 *kids;  u32 n_kids, cap_kids;
  u32 *rets;  u32 n_rets, cap_rets;
} JitLoad;

static i64 jit_load_int(JitLoad *l) {
  char *end;
  long long v = strtoll(l->p, &end, 10);
  l->bad |= end == l->p;
  l->p = end;
  return v;
}

static u32 jit_load_u32(JitLoad *l, u32 below) {
  i64 v = jit_load_int(l);
  if (v < 0 || v >= (i64)below) {
    l->bad = 1;
    return 0;
  }
  return (u32)v;
}

// The entry of ids[n] that the text numbers next; 0 for a number out of range.
static u32 jit_load_id(JitLoad *l, u32 const *ids, u32 n) {
  u32 at = jit_load_u32(l, n);
  return l->bad ? 0 : ids[at];
}

static Term jit_load_graph(JitLoad *l) {
  u32 at = jit_load_u32(l, l->n_nodes);
  return l->bad ? 0 : l->nodes[at];
}

static void jit_load_view(JitLoad *l, View *v) {
  memset(v, 0, sizeof *v);
  v->shape.ndim = jit_load_u32(l, MAX_DIM + 1);
  u64 numel = 1;
  for (u32 d = 0; d < v->shape.ndim; d++) {
    v->shape.dims[d] = jit_load_u32(l, 0xFFFFFFFFu);
    numel *= v->shape.dims[d];
  }
  l->bad |= numel > 0xFFFFFFFFull;
  for (u32 d = 0; d < v->shape.ndim; d++) v->strides[d] = jit_load_int(l);
  v->offset     = jit_load_int(l);
  v->contiguous = (u8)jit_load_u32(l, 2);
  v->numel      = (u32)numel;
}

// A weight reads the mapped file on the CPU, unless some op writes it.
static u32 jit_load_weight(JitLoad *l, u32 i, int written) {
  u64 nbytes = l->sizes[i];
  if (nbytes == 0) return l->backend->buf_alloc(0);
  if (nbytes > 0xFFFFFFFFull) return 0;
  u32  dims[1] = { (u32)nbytes };
  Term map     = thvm_tensor_mmap(l->path, l->start + l->ats[i], nbytes, DT_UINT8, 1, dims);
  if (map == 0) return 0;
  u32 cpu = TENS[term_val(map)].buf_id;
  if (l->backend == &CPU_BACKEND && !written) return cpu;
  u32 id = l->backend->buf_alloc(nbytes);
  if (id != 0 && l->backend->buf_write(id, CPU_BUFS[cpu].data, nbytes) != 0) id = 0;
  CPU_BACKEND.buf_decref(cpu);
  return id;
}

static u32 jit_load_tensor(JitLoad *l) {
  u32 buf    = jit_load_id(l, l->bufs, l->n_bufs);
  u32 dtype  = jit_load_u32(l, 0xFFFFu);
  u32 nviews = jit_load_u32(l, 256);
  View *prior = nviews ? malloc(nviews * sizeof *prior) : NULL;
  if (nviews && prior == NULL) thvm_fatal("jit_load: out of memory");
  for (u32 i = 0; i < nviews; i++) jit_load_view(l, &prior[i]);
  View v;
  jit_load_view(l, &v);
  u32 id = tensor_alloc_adopt(l->backend, v.shape, dtype, buf);
  if (id == 0) {
    free(prior);
    l->bad = 1;
    return 0;
  }
  TENS[id].view        = v;
  TENS[id].prior_views = prior;
  TENS[id].nviews      = (u8)nviews;
  return id;
}

static Term jit_load_node(JitLoad *l) {
  u32 op    = jit_load_u32(l, UOP_COUNT);
  u32 cells = jit_load_u32(l, 1u << 20);
  u64 loc   = heap_alloc(cells);
  for (u32 i = 0; i < cells; i++) {
    while (*l->p == ' ') l->p++;
    Term c = 0;
    if (*l->p == '@') {
      l->p++;
      c = l->n_nodes > 0 ? jit_load_graph(l) : 0;
      l->bad |= c == 0;
    } else {
      char *end;
      c = strtoull(l->p, &end, 16);
      l->bad |= end == l->p || term_tag(c) != TAG_NUM;
      l->p = end;
    }
    heap_set(loc + i, c);
  }
  return term_new(0, TAG_UOP, op, loc);
}

static u32 jit_load_kernel(JitLoad *l) {
  u32 kid = kernel_alloc();
  KernelEntry *ke = &KERNELS[kid];
  ke->output_tid   = jit_load_id(l, l->tens, l->n_tens);
  ke->output_dtype = jit_load_u32(l, 0xFFFFu);
  ke->output_numel = jit_load_u32(l, 0xFFFFFFFFu);
  ke->output_shape.ndim = jit_load_u32(l, MAX_DIM + 1);
  for (u32 d = 0; d < ke->output_shape.ndim; d++) ke->output_shape.dims[d] = jit_load_u32(l, 0xFFFFFFFFu);
  ke->no_opts       = (u8)jit_load_u32(l, 2);
  ke->stores_target = (u8)jit_load_u32(l, 2);
  KpSchedule *plan = ke->schedule = &ke->_local_schedule;
  plan->autotuned = plan->hand_coded_done = 1;
  plan->n_applied = (u8)jit_load_u32(l, MAX_OPTS + 1);
  for (u32 i = 0; i < plan->n_applied; i++) {
    plan->applied_opts[i].op   = (u8)jit_load_u32(l, 256);
    plan->applied_opts[i].axis = jit_load_u32(l, 0xFFFFFFFFu);
    plan->applied_opts[i].arg  = jit_load_u32(l, 0xFFFFFFFFu);
  }
  KernelUopLift *lift = &ke->cached_lift;
  lift->store_root = ke->cached_lift_init_root = jit_load_graph(l);
  lift->out_buf    = jit_load_graph(l);
  u32 n = jit_load_u32(l, 1u << 16), lifted = jit_load_u32(l, n + 1);
  if (l->bad) return kid;
  kernel_inputs_reserve(ke, n);
  ke->n_inputs = n;
  kernel_lift_reserve(lift, n);
  lift->n_inputs = lifted;
  for (u32 i = 0; i < n; i++) {
    u32 t = jit_load_u32(l, l->n_tens + 1);
    ke->input_tids  [i] = t ? l->tens[t - 1] : 0;
    ke->input_dtypes[i] = jit_load_u32(l, 0xFFFFu);
    ke->input_numels[i] = jit_load_u32(l, 0xFFFFFFFFu);
    ke->input_chain_composed[i] = (u8)jit_load_u32(l, 2);
    if (t) ke->input_views[i] = TENS[ke->input_tids[i]].view;
    u32 node = jit_load_u32(l, l->n_nodes + 1);
    if (i < lifted) lift->in_bufs[i] = node ? l->nodes[node - 1] : 0;
  }
  return kid;
}

static void jit_load_op(JitLoad *l, JitCapture *c, char kind) {
  if (!jit_capture_ops_reserve(c, c->n_ops + 1)) {
    l->bad = 1;
    return;
  }
  JitCaptureOp *op = &c->ops[c->n_ops];
  memset(op, 0, sizeof *op);
  if (kind == 'D') {
    op->kind        = JIT_OP_DISPATCH;
    op->kid         = jit_load_id(l, l->kids, l->n_kids);
    op->replay_zero = (u8)jit_load_u32(l, 2);
    op->out_buf_id  = jit_load_id(l, l->bufs, l->n_bufs);
    op->n_inputs    = jit_load_u32(l, 1u << 16);
    u32 *ids = op->in_buf_ids;
    if (op->n_inputs > JIT_OP_INLINE_INPUTS) {
      ids = op->heap_in_buf_ids = malloc(op->n_inputs * sizeof *ids);
      if (ids == NULL) thvm_fatal("jit_load: out of memory");
    }
    for (u32 j = 0; j < op->n_inputs; j++) ids[j] = jit_load_id(l, l->bufs, l->n_bufs);
    c->n_ops++;
    KERNELS[op->kid].captures++;
    if (!l->bad) jit_capture_retain_dispatch_bufs(c, op);
  } else if (kind == 'A') {
    op->kind           = JIT_OP_ASSIGN;
    op->assign_dst_tid = jit_load_id(l, l->tens, l->n_tens);
    op->assign_src_tid = jit_load_id(l, l->tens, l->n_tens);
    c->n_ops++;
    if (!l->bad) {
      jit_capture_retain_tensor_buf(c, op->assign_dst_tid);
      jit_capture_retain_tensor_buf(c, op->assign_src_tid);
    }
  } else {
    op->kind           = JIT_OP_GATHER;
    op->gather_backend = l->backend;
    op->gather_src_buf = jit_load_id(l, l->bufs, l->n_bufs);
    op->gather_dst_buf = jit_load_id(l, l->bufs, l->n_bufs);
    TenDesc const *t   = &TENS[jit_load_id(l, l->tens, l->n_tens)];
    op->gather_dtype   = t->dtype;
    op->gather_view    = t->view;
    op->gather_nviews  = t->nviews;
    if (t->nviews) {
      op->gather_prior = malloc(t->nviews * sizeof(View));
      if (op->gather_prior == NULL) thvm_fatal("jit_load: out of memory");
      memcpy(op->gather_prior, t->prior_views, t->nviews * sizeof(View));
    }
    c->n_ops++;
    if (!l->bad) {
      jit_capture_retain_buf(c, l->backend, op->gather_src_buf);
      jit_capture_retain_buf(c, l->backend, op->gather_dst_buf);
    }
  }
}

// Whether an assign or an in-place kernel of the text writes buffer i: `state`
// has a byte per buffer.
static void jit_load_buffers(JitLoad *l, u8 const *state) {
  for (u32 i = 0; i < l->n_bufs && !l->bad; i++) {
    switch (l->kinds[i]) {
      case 'r':
        l->bad |= l->ats[i] >= l->n_refs;
        if (!l->bad) {
          l->bufs[i] = l->refs[l->ats[i]];
          l->bad |= l->backend->buf_nbytes(l->bufs[i]) < l->sizes[i];
          l->backend->buf_incref(l->bufs[i]);
        }
        break;
      case 'w': l->bufs[i] = jit_load_weight(l, i, state[i]); break;
      // Every call brings its own input: this one only holds the number.
      case 'i':
        l->bad |= l->ats[i] >= 1u << 16;
        l->bufs[i] = l->backend->buf_alloc(JIT_SAVE_ALIGN);
        break;
      default:  l->bufs[i] = l->backend->buf_alloc(l->sizes[i]); break;
    }
    l->bad |= l->bufs[i] == 0;
  }
}

static char const *jit_load_next(char const *p) {
  char const *end = strchr(p, ';');
  return end != NULL ? end + 1 : p + strlen(p);
}

// The B records of the whole text, and which buffers an op writes in place.
static void jit_load_scan(JitLoad *l, char const *text) {
  u32 cap = 0;
  for (char const *p = text; *p != '\0'; p = jit_load_next(p)) {
    if (*p != 'B') continue;
    if (l->n_bufs == cap) {
      l->bufs  = jit_save_grow(l->bufs, l->n_bufs, &l->cap_bufs, sizeof *l->bufs);
      cap      = l->cap_bufs;
      l->kinds = realloc(l->kinds, cap);
      l->ats   = realloc(l->ats, cap * sizeof *l->ats);
      l->sizes = realloc(l->sizes, cap * sizeof *l->sizes);
      if (l->kinds == NULL || l->ats == NULL || l->sizes == NULL) thvm_fatal("jit_load: out of memory");
    }
    u32 i = l->n_bufs++;
    l->kinds[i] = p[2];
    l->p        = p + 3;
    l->sizes[i] = (u64)jit_load_int(l);
    l->ats  [i] = (u64)jit_load_int(l);
    l->bufs [i] = 0;
  }
  u8 *state = calloc(l->n_bufs + 1, 1);
  if (state == NULL) thvm_fatal("jit_load: out of memory");
  // T records number the tensors, D and A records name what they write.
  u32 *of = NULL, n = 0, tcap = 0;
  for (char const *p = text; *p != '\0' && !l->bad; p = jit_load_next(p)) {
    l->p = p + 1;
    if (*p == 'T') {
      of = jit_save_grow(of, n, &tcap, sizeof *of);
      of[n++] = jit_load_u32(l, l->n_bufs);
    } else if (*p == 'A') {
      u32 t = jit_load_u32(l, n);
      if (!l->bad) state[of[t]] = 1;
    } else if (*p == 'D') {
      (void)jit_load_int(l);
      (void)jit_load_int(l);
      u32 b = jit_load_u32(l, l->n_bufs);
      if (!l->bad) state[b] = 1;
    }
  }
  free(of);
  if (!l->bad) jit_load_buffers(l, state);
  free(state);
}

static char *jit_load_header(char const *path, u64 *start) {
  FILE *fp = fopen(path, "rb");
  u64 size = 0;
  if (fp == NULL) return NULL;
  char *head = NULL;
  if (fread(&size, 8, 1, fp) == 1 && size < (1ull << 32) && (head = malloc(size + 1)) != NULL) {
    if (fread(head, 1, size, fp) != size) {
      free(head);
      head = NULL;
    } else {
      head[size] = '\0';
    }
  }
  fclose(fp);
  *start = 8 + size;
  return head;
}

static char *jit_load_past(char *p, char const *want) {
  size_t n = strlen(want);
  return p != NULL && strncmp(p, want, n) == 0 ? p + n : NULL;
}

// The text of a capture that jit_save wrote, cut out of `head` in place; `whole` is
// whether it has its checksum.
static char *jit_load_text(char *head, u32 *device, int *whole) {
  char *p = jit_load_past(head, "{\"__metadata__\":{\"format\":\"" JIT_SAVE_FORMAT "\",\"device\":\"");
  if (p == NULL) return NULL;
  *device = (u32)strtoul(p, &p, 10);
  p = jit_load_past(p, "\",\"checksum\":\"");
  if (p == NULL) return NULL;
  u64 sum = strtoull(p, &p, 16);
  p = jit_load_past(p, "\",\"jit\":\"");
  char *end = p != NULL ? strchr(p, '"') : NULL;
  if (end == NULL) return NULL;
  *end = '\0';
  *whole = sum == jit_save_checksum(p, *device);
  return p;
}

// Loads what jit_save wrote into a free slot, on the device it was saved from.
// refs[] are the tensors left out of the file; rets[] gets the results' tensors.
// NULL, or why it cannot be loaded.  The checksum finds damage, not intent: a
// kernel's indexes are taken as they are, so load only files you would run.
fn char const *jit_load(char const *path, Term const *refs, u32 n_refs, u32 *slot, Term *rets, u32 n_rets) {
  JitLoad l    = { .path = path, .n_refs = n_refs };
  char   *head = jit_load_header(path, &l.start);
  u32     dev  = 0;
  *slot = 0;
  if (head == NULL) return "the file cannot be read";
  int whole = 0;
  char const *text = jit_load_text(head, &dev, &whole);
  char const *why  = NULL;
  u32 *ref_ids = NULL;
  for (u32 i = 0; i < THVM_MAX_BACKENDS && text != NULL; i++) {
    Backend *b = CURRENT_CTX->backends[i];
    if (b != NULL && b->id == dev) l.backend = b;
  }
  if (text == NULL) {
    why = "it holds no saved capture of this version";
  } else if (!whole) {
    why = JIT_DAMAGED;
  } else if (l.backend == NULL) {
    why = "its device is not available";
  } else if (JIT_ACTIVE_SLOT != 0) {
    why = "a capture is being recorded";
  } else if ((ref_ids = jit_ref_bufs(refs, n_refs, l.backend)) == NULL) {
    why = JIT_REF_WHY;
  } else if ((*slot = jit_capture_begin()) == 0) {
    why = "no capture slot is free";
  }
  if (why != NULL) {
    free(head); free(ref_ids);
    return why;
  }
  l.refs = ref_ids;
  materialized_loc_jit_span_end();
  JIT_ACTIVE_SLOT = 0;
  jit_caprecycle_reset();
  JitCapture *c = &JIT_CAPTURES[*slot];
  c->trace_capture_pending = 0;

  u32 kid0 = KERNELS_NEXT;
  jit_load_scan(&l, text);
  for (char const *p = text; *p != '\0' && !l.bad; p = jit_load_next(p)) {
    l.p = p + 1;
    switch (*p) {
      case 'B': break;
      case 'T':
        l.tens = jit_save_grow(l.tens, l.n_tens, &l.cap_tens, sizeof *l.tens);
        l.tens[l.n_tens] = jit_load_tensor(&l);
        l.n_tens++;
        break;
      case 'N':
        l.nodes = jit_save_grow(l.nodes, l.n_nodes, &l.cap_nodes, sizeof *l.nodes);
        l.nodes[l.n_nodes] = jit_load_node(&l);
        l.n_nodes++;
        break;
      case 'K':
        l.kids = jit_save_grow(l.kids, l.n_kids, &l.cap_kids, sizeof *l.kids);
        l.kids[l.n_kids] = jit_load_kernel(&l);
        l.n_kids++;
        break;
      case 'D': case 'A': case 'G': jit_load_op(&l, c, *p); break;
      case 'R':
        l.rets = jit_save_grow(l.rets, l.n_rets, &l.cap_rets, sizeof *l.rets);
        l.rets[l.n_rets++] = jit_load_id(&l, l.tens, l.n_tens);
        break;
      default: l.bad = 1; break;
    }
    l.bad |= *p != 'B' && !l.bad && *l.p != ';';
  }
  u32  n_in = 0;
  for (u32 i = 0; i < l.n_bufs && !l.bad; i++) {
    if (l.kinds[i] == 'i' && l.ats[i] >= n_in) n_in = (u32)l.ats[i] + 1;
  }
  u32 *in = calloc(n_in + 1, sizeof *in);
  if (in == NULL) thvm_fatal("jit_load: out of memory");
  for (u32 i = 0; i < l.n_bufs && !l.bad; i++) {
    if (l.kinds[i] == 'i') in[l.ats[i]] = l.bufs[i];
  }
  if (!l.bad && l.n_rets == n_rets) {
    jit_capture_set_inputs(*slot, in, n_in);
    for (u32 i = 0; i < n_rets; i++) rets[i] = term_new(0, TAG_TEN, TENS[l.rets[i]].dtype, l.rets[i]);
    // One build for all its kernels, as a realize does; the same build is on disk
    // when this machine ran the function before.
    cpu_jit_precompile_range(kid0, KERNELS_NEXT);
    thvm_metal_precompile_range(kid0, KERNELS_NEXT);
  } else {
    why = l.bad ? JIT_DAMAGED : "it has another number of results";
    jit_capture_drop(*slot);
    *slot = 0;
  }
  // The capture and its tensors hold the buffers now.
  for (u32 i = 0; i < l.n_bufs; i++) {
    if (l.bufs[i] != 0) (l.backend)->buf_decref(l.bufs[i]);
  }
  free(in); free(head); free(ref_ids);
  free(l.bufs); free(l.kinds); free(l.ats); free(l.sizes);
  free(l.tens); free(l.nodes); free(l.kids); free(l.rets);
  return why;
}
