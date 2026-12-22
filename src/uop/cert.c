// The index simplifier's certificate: while uop_cert_begin() has it on, each
// rewrite that uop_int_binary and uop_iwhere make is kept as a step, the node
// asked for (opcode and operands), the node given and the rule that fired.
// tests/atp/uop_rules/UOpCertificate.wl proves each step in TypeTheory
// (docs/research/certificate_replay.md).  The steps stay until the next
// uop_cert_begin(); a collection evacuates their nodes.  uop_cert_write
// prints them as a Wolfram Language expression:
//
//   <|"Nodes" -> {{id, "IADD", a, b}, {id, "CONST", v}, {id, "RANGE", axis, extent},
//                 {id, "IWHERE", c, t, f}, {id, "INVALID"}, {id, "LEAF", opcode}, ...},
//     "Steps" -> {{rule, "IADD", a, b, result}, {rule, "IWHERE", c, t, f, result}, ...}|>
//
// Ids are node numbers in the text, children before parents; a step's rule is
// its IndexRules.wl ID, or None. Identical steps are written once. An OPT node
// (an upcast or unroll axis after a split) takes its target's id, as the
// renderers print it and as uop_int_bounds bounds it.
//
// The rule is the ID of tests/atp/uop_rules/IndexRules.wl that a return of
// index_simplify.c names through uop_rule(); a rewrite whose return names none
// is kept with a null rule.

typedef struct {
  u32         opcode;  // a UOP_I* opcode, or UOP_IWHERE
  Term        a, b, c; // the operands; c is IWHERE's else value
  Term        result;
  char const *rule;
} UopCertStep;

static char const  *uop_rule_fired;
static UopCertStep *uop_cert_steps;
static u32          uop_cert_len, uop_cert_cap;
static int          uop_cert_on;

// Names the rule of the rewrite a return makes. Its arguments are evaluated
// first, so the rewrites that build t keep their own rules.
fn Term uop_rule(char const *id, Term t) {
  uop_rule_fired = id;
  return t;
}

fn void uop_cert_begin(void) {
  uop_cert_len = 0;
  uop_cert_on  = 1;
}

fn void uop_cert_end(void) {
  uop_cert_on = 0;
}

fn void uop_cert_step(u32 opcode, Term a, Term b, Term c, Term result, char const *rule) {
  if (uop_cert_len == uop_cert_cap) {
    u32 new_cap = uop_cert_cap ? 2u * uop_cert_cap : 1024u;
    UopCertStep *grown = (UopCertStep *)realloc(uop_cert_steps, (size_t)new_cap * sizeof *uop_cert_steps);
    if (grown == NULL) {
      thvm_fatal("uop_cert_step: out of memory");
    }
    uop_cert_steps = grown;
    uop_cert_cap   = new_cap;
  }
  uop_cert_steps[uop_cert_len++] = (UopCertStep){opcode, a, b, c, result, rule};
}

static char const *uop_cert_opname(u32 op) {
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

typedef struct {
  FILE *out;
  Term *seen;
  u32   n, cap;
} UopCertNodes;

static int uop_iconst_value(Term t, i64 *out);

static u32 uop_cert_node(UopCertNodes *w, Term t) {
  while (term_tag(t) == TAG_UOP && term_ext(t) == UOP_OPT) {
    t = heap_read(term_val(t) + 0);
  }
  for (u32 i = 0; i < w->n; i++) {
    if (w->seen[i] == t) {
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
    kids[k] = uop_cert_node(w, heap_read(term_val(t) + k));
  }
  if (w->n == w->cap) {
    u32 new_cap = w->cap ? 2u * w->cap : 1024u;
    Term *grown = (Term *)realloc(w->seen, (size_t)new_cap * sizeof *w->seen);
    if (grown == NULL) {
      thvm_fatal("uop_cert_node: out of memory");
    }
    w->seen = grown;
    w->cap  = new_cap;
  }
  w->seen[w->n++] = t;
  u32 id = w->n;
  fprintf(w->out, "%s{%u, ", id == 1 ? "" : ",\n  ", id);
  i64 v;
  if (uop_iconst_value(t, &v)) {
    fprintf(w->out, "\"CONST\", %lld}", (long long)v);
    return id;
  }
  if (term_tag(t) != TAG_UOP) {
    fprintf(w->out, "\"LEAF\", \"tag%u\"}", term_tag(t));
    return id;
  }
  switch (term_ext(t)) {
    case UOP_IWHERE: fprintf(w->out, "\"IWHERE\", %u, %u, %u}", kids[0], kids[1], kids[2]); break;
    case UOP_INVALID: fprintf(w->out, "\"INVALID\"}"); break;
    case UOP_RANGE: {
      u32 ext = uop_range_extent(t);
      if (kvar_extent_is_var(ext)) {
        fprintf(w->out, "\"RANGE\", %u, \"kvar%u\"}", uop_range_axis_id(t), kvar_extent_var_id(ext));
      } else {
        fprintf(w->out, "\"RANGE\", %u, %u}", uop_range_axis_id(t), ext);
      }
      break;
    }
    default:
      if (nk == 2) {
        fprintf(w->out, "\"%s\", %u, %u}", uop_cert_opname(term_ext(t)), kids[0], kids[1]);
      } else {
        fprintf(w->out, "\"LEAF\", %u}", term_ext(t));
      }
      break;
  }
  return id;
}

static int uop_cert_same(UopCertStep const *x, UopCertStep const *y) {
  return x->opcode == y->opcode && x->a == y->a && x->b == y->b && x->c == y->c;
}

// Writes the steps; gives the number written (identical steps once), the
// nodes they name and the steps with no rule.
fn u32 uop_cert_write(FILE *out, u32 *nodes, u32 *untagged) {
  UopCertNodes w = {out, NULL, 0, 0};
  u32 *ids  = (u32 *)malloc((size_t)(5 * (u64)uop_cert_len + 1) * sizeof *ids);
  if (ids == NULL) {
    thvm_fatal("uop_cert_write: out of memory");
  }
  u32  kept = 0;
  fprintf(out, "<|\"Nodes\" -> {\n  ");
  for (u32 i = 0; i < uop_cert_len; i++) {
    UopCertStep const *s = &uop_cert_steps[i];
    int dup = 0;
    for (u32 j = 0; j < i && !dup; j++) {
      dup = uop_cert_same(s, &uop_cert_steps[j]);
    }
    if (dup) {
      continue;
    }
    u32 *r = &ids[5 * kept++];
    r[0] = i;
    r[1] = uop_cert_node(&w, s->a);
    r[2] = uop_cert_node(&w, s->b);
    r[3] = s->opcode == UOP_IWHERE ? uop_cert_node(&w, s->c) : 0;
    r[4] = uop_cert_node(&w, s->result);
  }
  fprintf(out, "},\n\"Steps\" -> {\n");
  u32 none = 0;
  for (u32 k = 0; k < kept; k++) {
    u32 const *r = &ids[5 * k];
    UopCertStep const *s = &uop_cert_steps[r[0]];
    none += s->rule == NULL;
    fprintf(out, "%s  {%s%s%s, \"%s\", %u, %u, ", k == 0 ? "" : ",\n",
            s->rule ? "\"" : "", s->rule ? s->rule : "None", s->rule ? "\"" : "", uop_cert_opname(s->opcode), r[1], r[2]);
    if (s->opcode == UOP_IWHERE) {
      fprintf(out, "%u, ", r[3]);
    }
    fprintf(out, "%u}", r[4]);
  }
  fprintf(out, "}|>\n");
  free(ids);
  free(w.seen);
  *nodes    = w.n;
  *untagged = none;
  return kept;
}
