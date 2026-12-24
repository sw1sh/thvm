// ===================================================================
// The higher-order search's refutation as a THF proof
// ===================================================================
//
// Prints the steps behind the empty clause (h->empty) for pc_hol.c and any
// other TSTP reader. A step cites its parents with the terms put for their
// variables, parent:[bind(X0,$thf(t))], and the quantifier instances it uses,
// instance($thf(p),$thf(t)) for (! [X] : (p @ X)) => (p @ t); its conclusion
// follows from those instances without any further one. Names of the records:
//
//   a problem formula       n negated conjecture    u definitions unfolded
//   k witness or name       x choice axiom          d component's name
//   c clause                s propositional clause of a split
//
// A clause under the assumption that a component holds carries the negated
// name of the component. docs/ATP/higher_order_search.md.

enum { HOP_WITNESS, HOP_NAME, HOP_SPLIT, HOP_PREFIXES };

typedef struct {
  Hol  *h;
  FILE *f;
  char  prefix[HOP_PREFIXES][24];
  u32  *sk_of;       // by symbol: its Skolem record plus one
  u8   *sk_done;
  u8   *used;        // by symbol: printed
  u8   *comp_done;
  u8   *choice_done; // by type
  u32   env[HOL_BINDERS];
  u32   n;
  u32   fresh;       // names of bound variables
} HolOut;

// An argument: a term, or the bound variable of an eta expansion.
typedef struct {
  HolTm t;
  u32   y;
} HolArg;

static void hop_term(HolOut *o, HolTm t);

static void hop_name(FILE *f, const char *s) {
  int word = islower((unsigned char)*s) || *s == '$';
  for (const char *p = s + (word != 0); *p && word; p++) {
    word = isalnum((unsigned char)*p) || *p == '_';
  }
  if (word) {
    fputs(s, f);
    return;
  }
  fputc('\'', f);
  for (; *s; s++) {
    if (*s == '\'' || *s == '\\') {
      fputc('\\', f);
    }
    fputc(*s, f);
  }
  fputc('\'', f);
}

static void hop_type(HolOut *o, HolTy ty) {
  const HolType *t = &o->h->type[ty];
  if (t->dom == 0) {
    hop_name(o->f, t->name);
    return;
  }
  fputc('(', o->f);
  hop_type(o, t->dom);
  fputs(" > ", o->f);
  hop_type(o, t->cod);
  fputc(')', o->f);
}

static void hop_arg(HolOut *o, HolArg a) {
  if (a.t == 0) {
    fprintf(o->f, "Y%u", a.y);
  } else {
    hop_term(o, a.t);
  }
}

// Q [Y: ty] : (p @ Y), without the redex.
static void hop_bind(HolOut *o, const char *q, HolArg p, HolTy ty) {
  Hol *h = o->h;
  u32  y = o->fresh++;
  fprintf(o->f, "( %s [Y%u: ", q, y);
  hop_type(o, ty);
  fputs("] : ", o->f);
  if (p.t != 0 && HK(p.t) == HOL_LAM && o->n < HOL_BINDERS) {
    o->env[o->n++] = y;
    hop_term(o, HN(p.t).a);
    o->n--;
  } else {
    fputc('(', o->f);
    hop_arg(o, p);
    fprintf(o->f, " @ Y%u)", y);
  }
  fputs(" )", o->f);
}

static void hop_apply(HolOut *o, HolTm hd, const HolTm *args, u32 n) {
  Hol *h = o->h;
  FILE *f = o->f;
  int  kind = HK(hd) == HOL_SYM ? HSYM(hd).kind : HOLS_USER;
  static const u8 need[] = {[HOLS_NOT] = 1, [HOLS_AND] = 2, [HOLS_OR] = 2, [HOLS_IMP] = 2, [HOLS_IFF] = 2,
                            [HOLS_EQ] = 2, [HOLS_PI] = 1, [HOLS_SIGMA] = 1, [HOLS_CHOICE] = 1};
  if (kind == HOLS_TRUE || kind == HOLS_FALSE) {
    fputs(kind == HOLS_TRUE ? "$true" : "$false", f);
    return;
  }
  u32 m = kind == HOLS_USER ? 0 : need[kind];
  fputs(n > m ? "(" : "", f);
  if (kind == HOLS_USER) {
    if (HK(hd) == HOL_VAR) {
      fprintf(f, "X%u", HN(hd).a);
    } else if (HK(hd) == HOL_BV) {
      fprintf(f, "Y%u", o->env[o->n - 1 - HN(hd).a]);
    } else {
      u32 s = HN(hd).a;
      o->used[s] = 1;
      if (o->sk_of[s] != 0) {
        u32 k = o->sk_of[s] - 1;
        fprintf(f, "%s%u", o->prefix[h->skolem[k].named ? HOP_NAME : HOP_WITNESS], k);
      } else {
        hop_name(f, h->sym[s].name);
      }
    }
  } else {
    HolArg a[2] = {{0, 0}, {0, 0}};
    HolTy  ty   = HN(hd).ty;
    HolTy  dom  = h->type[ty].dom;
    int    open = 0;
    for (u32 i = 0; i < m; i++) {
      if (i < n) {
        a[i].t = args[i];
      } else {
        a[i].y = o->fresh++;
        fprintf(f, "%sY%u: ", open ? ", " : "( ^ [", a[i].y);
        hop_type(o, h->type[ty].dom);
        open = 1;
      }
      ty = h->type[ty].cod;
    }
    fputs(open ? "] : " : "", f);
    switch (kind) {
      case HOLS_NOT: {
        fputs("(~ ", f);
        hop_arg(o, a[0]);
        fputc(')', f);
        break;
      }
      case HOLS_PI:
      case HOLS_SIGMA:
      case HOLS_CHOICE: {
        hop_bind(o, kind == HOLS_PI ? "!" : kind == HOLS_SIGMA ? "?" : "@+", a[0], h->type[dom].dom);
        break;
      }
      default: {
        fputc('(', f);
        hop_arg(o, a[0]);
        fputs(kind == HOLS_AND   ? " & "
              : kind == HOLS_OR  ? " | "
              : kind == HOLS_IMP ? " => "
              : kind == HOLS_IFF ? " <=> "
                                 : " = ", f);
        hop_arg(o, a[1]);
        fputc(')', f);
        break;
      }
    }
    fputs(open ? " )" : "", f);
  }
  for (u32 i = m; i < n; i++) {
    fputs(" @ ", f);
    hop_term(o, args[i]);
  }
  fputs(n > m ? ")" : "", f);
}

static void hop_term(HolOut *o, HolTm t) {
  Hol *h = o->h;
  if (HK(t) == HOL_LAM) {
    hop_bind(o, "^", (HolArg){t, 0}, h->type[HN(t).ty].dom);
    return;
  }
  HolTm args[HOL_MAX_ARGS];
  u32   n = hol_args(h, t, args);
  hop_apply(o, HN(t).head, args, n);
}

static void hop_record_term(HolOut *o, HolTm t) {
  o->fresh = 0;
  hop_term(o, t);
}

// ! [X0: ty, ...] : for these variables.
static void hop_prefix(HolOut *o, const HolTm *vars, u32 n) {
  Hol *h = o->h;
  for (u32 i = 0; i < n; i++) {
    fprintf(o->f, "%sX%u: ", i ? ", " : "! [", HN(vars[i]).a);
    hop_type(o, HN(vars[i]).ty);
  }
  fputs(n > 0 ? "] : " : "", o->f);
}

static void hop_lits(HolOut *o, const HolLit *lit, u32 n, const u32 *as, u32 nas) {
  fputs(n + nas > 1 ? "(" : "", o->f);
  for (u32 i = 0; i < n; i++) {
    fputs(i ? " | " : "", o->f);
    fputs(lit[i].pos ? "" : "(~ ", o->f);
    if (lit[i].t != 0) {
      fputc('(', o->f);
      hop_record_term(o, lit[i].s);
      fputs(" = ", o->f);
      hop_term(o, lit[i].t);
      fputc(')', o->f);
    } else {
      hop_record_term(o, lit[i].s);
    }
    fputs(lit[i].pos ? "" : ")", o->f);
  }
  for (u32 i = 0; i < nas; i++) {
    fprintf(o->f, "%s%s%s%u%s", n + i ? " | " : "", as[i] & 1 ? "" : "(~ ", o->prefix[HOP_SPLIT], as[i] >> 1,
            as[i] & 1 ? "" : ")");
  }
  fputs(n + nas == 0 ? "$false" : n + nas > 1 ? ")" : "", o->f);
}

static void hop_lit_vars(Hol *h, const HolLit *lit, u32 n, HolTm *vars, u32 *nv) {
  for (u32 i = 0; i < n; i++) {
    hol_vars(h, lit[i].s, vars, nv, HOL_VARS);
    if (lit[i].t != 0) {
      hol_vars(h, lit[i].t, vars, nv, HOL_VARS);
    }
  }
}

// ---- new symbols ----------------------------------------------------

static void hop_skolem(HolOut *o, u32 k);

// Introduces the constants of t that no record introduced yet.
static void hop_introduce(HolOut *o, HolTm t) {
  Hol *h = o->h;
  if (h->sub_stamp[t] == h->stamp) {
    return;
  }
  h->sub_stamp[t] = h->stamp;
  if (HK(t) == HOL_SYM && o->sk_of[HN(t).a] != 0) {
    hop_skolem(o, o->sk_of[HN(t).a] - 1);
  } else if (HK(t) == HOL_APP || HK(t) == HOL_LAM) {
    hop_introduce(o, HN(t).a);
    if (HK(t) == HOL_APP) {
      hop_introduce(o, HN(t).b);
    }
  }
}

static void hop_introduced(HolOut *o, const char *what, const char *prefix, u32 k) {
  fprintf(o->f, ",introduced(definition,[new_symbols(%s,[%s%u])])).\n", what, prefix, k);
}

// The axiom of a witness, ! [Xs] : ((? [Y] : (p @ Y)) => (p @ (k @ Xs))), or
// of a name, ! [Xs] : ((k @ Xs) = p).
static void hop_skolem(HolOut *o, u32 k) {
  Hol       *h = o->h;
  HolSkolem  s = h->skolem[k];
  if (o->sk_done[k]) {
    return;
  }
  o->sk_done[k] = 1;
  hop_introduce(o, s.key);
  const char *prefix = o->prefix[s.named ? HOP_NAME : HOP_WITNESS];
  fprintf(o->f, "thf(%s%u_type,type,%s%u: ", prefix, k, prefix, k);
  hop_type(o, h->sym[s.sym].ty);
  fprintf(o->f, ").\nthf(k%u,definition,( ", k);
  hop_prefix(o, s.var, s.n);
  HolTm w = h->sym[s.sym].tm;
  for (u32 i = 0; i < s.n; i++) {
    w = hol_app(h, w, s.var[i]);
  }
  o->fresh = 0;
  fputc('(', o->f);
  if (s.named) {
    hop_term(o, w);
    fputs(" = ", o->f);
    hop_term(o, s.key);
  } else {
    hop_bind(o, "?", (HolArg){s.key, 0}, h->type[HN(s.key).ty].dom);
    fputs(" => ", o->f);
    hop_term(o, hol_app(h, s.key, w));
  }
  fputs(") )", o->f);
  hop_introduced(o, s.named ? "definition" : "skolem", prefix, k);
}

static void hop_component(HolOut *o, u32 v) {
  Hol *h = o->h;
  if (o->comp_done[v]) {
    return;
  }
  o->comp_done[v] = 1;
  const HolComp *q = &h->split->comp[v];
  u32            n = q->n & 255;
  HolTm          vars[HOL_VARS];
  u32            nv = 0;
  const char    *prefix = o->prefix[HOP_SPLIT];
  hop_lit_vars(h, q->lit, n, vars, &nv);
  hol_restamp(h);
  for (u32 i = 0; i < n; i++) {
    hop_introduce(o, q->lit[i].s);
    if (q->lit[i].t != 0) {
      hop_introduce(o, q->lit[i].t);
    }
  }
  fprintf(o->f, "thf(%s%u_type,type,%s%u: $o).\n", prefix, v, prefix, v);
  fprintf(o->f, "thf(d%u,definition,( %s%u = ( ", v, prefix, v);
  hop_prefix(o, vars, nv);
  hop_lits(o, q->lit, n, NULL, 0);
  fputs(" ) )", o->f);
  hop_introduced(o, "naming", prefix, v);
}

static void hop_choice(HolOut *o, HolTy ty) {
  if (o->choice_done[ty]) {
    return;
  }
  o->choice_done[ty] = 1;
  fprintf(o->f, "thf(x%u,axiom,( ! [X0: (", ty);
  hop_type(o, ty);
  fputs(" > $o), X1: ", o->f);
  hop_type(o, ty);
  fputs("] : ((X0 @ X1) => (X0 @ ( @+ [Y0: ", o->f);
  hop_type(o, ty);
  fputs("] : (X0 @ Y0) ))) ),introduced(axiom_of_choice,[])).\n", o->f);
}

// ---- steps ----------------------------------------------------------

static void hop_input(HolOut *o, u32 i) {
  Hol       *h = o->h;
  HolInput  *p = &h->input[i];
  if (p->used & 2) {
    return;
  }
  p->used |= 2;
  fprintf(o->f, "thf(a%u,%s,( ", i, p->role);
  hop_record_term(o, p->conjecture ? hol_not(h, p->f) : p->f);
  fputs(" ),file('", o->f);
  for (const char *s = g_cli_probpath; *s; s++) {
    if (*s == '\'' || *s == '\\') {
      fputc('\\', o->f);
    }
    fputc(*s, o->f);
  }
  fputs("',", o->f);
  if (p->name[strspn(p->name, "0123456789")] == 0) {
    fputs(p->name, o->f);
  } else {
    hop_name(o->f, p->name);
  }
  fputs(p->instance ? "),[type_instantiation]).\n" : ")).\n", o->f);
  if (p->conjecture) {
    fprintf(o->f, "thf(n%u,negated_conjecture,( ", i);
    hop_record_term(o, p->f);
    fprintf(o->f, " ),inference(negated_conjecture,[status(cth)],[a%u])).\n", i);
  }
  if (p->ndef > 0) {
    for (u32 k = 0; k < p->ndef; k++) {
      hop_input(o, p->def[k]);
    }
    fprintf(o->f, "thf(u%u,plain,( ", i);
    hop_record_term(o, p->g);
    fprintf(o->f, " ),inference(ho_unfold,[status(thm)],[%c%u", p->conjecture ? 'n' : 'a', i);
    for (u32 k = 0; k < p->ndef; k++) {
      fprintf(o->f, ",a%u", p->def[k]);
    }
    fputs("])).\n", o->f);
  }
}

static void hop_binds(HolOut *o, const HolTm *vars, u32 n, const HolTm *to) {
  Hol *h = o->h;
  for (u32 i = 0; i < n; i++) {
    fprintf(o->f, "%sbind(X%u,$thf(", i ? "," : ":[", HN(vars[i]).a);
    hop_record_term(o, to[HN(vars[i]).a]);
    fputs("))", o->f);
  }
  fputs(n > 0 ? "]" : "", o->f);
}

static void hop_clause(HolOut *o, const HolClause *c) {
  Hol  *h = o->h;
  HolTm vars[2 * HOL_VARS];
  u32   nv = 0;
  hop_lit_vars(h, c->lit, c->n, vars, &nv);
  hol_restamp(h);
  for (u32 i = 0; i < c->n; i++) {
    hop_introduce(o, c->lit[i].s);
    if (c->lit[i].t != 0) {
      hop_introduce(o, c->lit[i].t);
    }
  }
  for (u32 i = 0; i < c->nas; i++) {
    hop_component(o, c->as[i] >> 1);
  }
  if (c->rule == HOLR_COMPONENT) {
    HolTm self[HOL_VARS];
    for (u32 i = 0; i < nv; i++) {
      self[HN(vars[i]).a] = vars[i];
    }
    fprintf(o->f, "thf(c%u,plain,( ", c->id);
    hop_prefix(o, vars, nv);
    hop_lits(o, c->lit, c->n, c->as, c->nas);
    fprintf(o->f, " ),inference(ho_component,[status(thm)],[d%u", c->as[0] >> 1);
    hop_binds(o, vars, nv, self);
    fputs("])).\n", o->f);
    return;
  }
  int given = 0;
  for (u32 i = 0; i < c->nprem; i++) {
    const HolPrem *p = &c->prem[i];
    const HolTm   *t = &c->term[p->at];
    if (p->kind == HOLP_CLAUSE) {
      // Only the terms of variables that the parent has.
      const HolClause *q = h->clause[p->id];
      HolTm            own[HOL_VARS];
      u32              n = 0;
      hop_lit_vars(h, q->lit, q->n, own, &n);
      for (u32 k = 0; k < n; k++) {
        hol_vars(h, t[HN(own[k]).a], vars, &nv, 2 * HOL_VARS);
        hol_restamp(h);
        hop_introduce(o, t[HN(own[k]).a]);
      }
      continue;
    }
    if (p->kind == HOLP_SKOLEM) {
      hop_skolem(o, p->id);
    } else if (p->kind == HOLP_CHOICE) {
      hop_choice(o, h->type[HN(t[0]).ty].dom);
    } else if (p->kind == HOLP_INPUT && !given++) {
      hop_input(o, p->id);
    }
    for (u32 k = 0; k < p->n; k++) {
      hol_vars(h, t[k], vars, &nv, 2 * HOL_VARS);
      hol_restamp(h);
      hop_introduce(o, t[k]);
    }
  }
  fprintf(o->f, "thf(c%u,plain,( ", c->id);
  hop_prefix(o, vars, nv);
  hop_lits(o, c->lit, c->n, c->as, c->nas);
  fprintf(o->f, " ),inference(%s,[status(thm)", HOL_RULE_NAME[c->rule]);
  for (u32 i = 0; i < c->nprem; i++) {
    const HolPrem *p = &c->prem[i];
    if (p->kind == HOLP_HINT) {
      fputs(",instance($thf(", o->f);
      hop_record_term(o, c->term[p->at]);
      fputs("),$thf(", o->f);
      hop_record_term(o, c->term[p->at + 1]);
      fputs("))", o->f);
    }
  }
  fputs("],[", o->f);
  given = 0;
  const char *comma = "";
  for (u32 i = 0; i < c->nprem; i++) {
    const HolPrem *p = &c->prem[i];
    const HolTm   *t = &c->term[p->at];
    if (p->kind == HOLP_HINT || (p->kind == HOLP_INPUT && given++)) {
      continue;
    }
    fputs(comma, o->f);
    comma = ",";
    switch (p->kind) {
      case HOLP_CLAUSE: {
        const HolClause *q = h->clause[p->id];
        HolTm            own[HOL_VARS];
        u32              n = 0;
        hop_lit_vars(h, q->lit, q->n, own, &n);
        fprintf(o->f, "c%u", p->id);
        hop_binds(o, own, n, t);
        break;
      }
      case HOLP_INPUT: {
        const HolInput *q = &h->input[p->id];
        fprintf(o->f, "%c%u", q->ndef > 0 ? 'u' : q->conjecture ? 'n' : 'a', p->id);
        break;
      }
      case HOLP_SKOLEM: {
        fprintf(o->f, "k%u", p->id);
        hop_binds(o, h->skolem[p->id].var, p->n, t);
        break;
      }
      default: {
        fprintf(o->f, "x%u:[bind(X0,$thf(", h->type[HN(t[0]).ty].dom);
        hop_record_term(o, t[0]);
        fputs(")),bind(X1,$thf(", o->f);
        hop_record_term(o, t[1]);
        fputs("))]", o->f);
        break;
      }
    }
  }
  fputs("])).\n", o->f);
}

// The propositional clause of the split clause c: Wk_i is the variable Xi of
// the k-th component's name, a witness against it when it does not hold.
static void hop_split(HolOut *o, const HolClause *c) {
  Hol  *h = o->h;
  u32   name[HOL_MAX_LITS + HOL_MAX_AS];
  u32   own[HOL_VARS];
  HolTm var[HOL_VARS];
  HolTm vars[HOL_VARS];
  u32   nv = 0;
  u32   n  = hol_parts(h, c, name, own, var);
  hop_lit_vars(h, c->lit, c->n, vars, &nv);
  for (u32 i = 0; i < n; i++) {
    hop_component(o, name[i] >> 1);
  }
  for (u32 i = 0; i < c->nas; i++) {
    name[n + i] = c->as[i];
  }
  for (u32 i = 0; i < n; i++) {
    name[i] ^= 1;
  }
  fprintf(o->f, "thf(s%u,plain,( ", c->id);
  hop_lits(o, NULL, 0, name, n + c->nas);
  fprintf(o->f, " ),inference(ho_split,[status(thm)],[c%u", c->id);
  for (u32 i = 0; i < nv; i++) {
    u32 v = HN(vars[i]).a;
    fprintf(o->f, "%sbind(X%u,$thf(W%u_%u))", i ? "," : ":[", v, own[v], HN(var[v]).a);
  }
  fputs(nv > 0 ? "]" : "", o->f);
  for (u32 i = 0; i < n; i++) {
    fprintf(o->f, ",d%u", name[i] >> 1);
  }
  fputs("])).\n", o->f);
}

// Marks the propositional clauses of an unsatisfiable part.
static int hop_core(const struct HolSplit *x, u8 *in) {
  int ok = 0;
  memset(in, 1, x->nclause);
  for (int round = 0; round < 4; round++) {
    Cdcl *s = cdcl_new();
    u32  *a = (u32 *)malloc((x->nclause + 1) * sizeof(u32));
    u32   n = 0, was = 0;
    u32   lits[HOL_MAX_LITS + HOL_MAX_AS + 1];
    for (u32 v = 0; v < x->ncomp + x->nclause; v++) {
      cdcl_new_var(s);
    }
    for (u32 i = 0, p = 0; i < x->nclause; i++) {
      u32 k = x->clause.v[p];
      if (in[i]) {
        memcpy(lits, &x->clause.v[p + 2], k * sizeof(u32));
        lits[k] = cdcl_lit(x->ncomp + i, 1);
        cdcl_add_clause(s, lits, k + 1);
        a[n++] = cdcl_lit(x->ncomp + i, 0);
      }
      p += 2 + k;
    }
    was = n;
    int r = cdcl_solve(s, a, n, 0);
    if (r == 0) {
      ok = 1;
      memset(in, 0, x->nclause);
      n = s->final_n;
      for (u32 i = 0; i < n; i++) {
        in[(s->final[i] >> 1) - x->ncomp] = 1;
      }
    }
    cdcl_free(s);
    free(a);
    if (r != 0 || n == was) {
      break;
    }
  }
  return ok;
}

static void hop_prefixes(HolOut *o) {
  static const char *const base[HOP_PREFIXES] = {"sk", "nm", "sp"};
  Hol *h = o->h;
  for (u32 k = 0; k < HOP_PREFIXES; k++) {
    snprintf(o->prefix[k], sizeof o->prefix[k], "%s", base[k]);
    for (u32 i = 1; i < h->nsym; i++) {
      size_t n = strlen(o->prefix[k]);
      if (h->sym[i].name != NULL && strncmp(h->sym[i].name, o->prefix[k], n) == 0 &&
          n + 2 < sizeof o->prefix[k]) {
        o->prefix[k][n]     = '_';
        o->prefix[k][n + 1] = 0;
        i = 0;
      }
    }
  }
}

// The proof as text, or NULL.
static char *hol_proof(Hol *h) {
  char  *body = NULL, *text = NULL;
  size_t nbody = 0, ntext = 0;
  h->over = h->full = h->timed = 0;
  h->work_max = ~0ull;
  HolOut *o = (HolOut *)calloc(1, sizeof *o);
  o->h           = h;
  o->sk_of       = (u32 *)calloc(h->nsym, sizeof(u32));
  o->used        = (u8 *)calloc(h->nsym, 1);
  o->sk_done     = (u8 *)calloc(h->nskolem + 1, 1);
  o->comp_done   = (u8 *)calloc(h->split ? h->split->ncomp + 1 : 1, 1);
  o->choice_done = (u8 *)calloc(h->ntype, 1);
  for (u32 k = 1; k < h->nskolem; k++) {
    o->sk_of[h->skolem[k].sym] = k + 1;
  }
  hop_prefixes(o);
  for (u32 i = 0; i < h->ninput; i++) {
    h->input[i].used &= 1;
  }
  u8 *need = (u8 *)calloc(h->nclause + 1, 1);
  u8 *core = (u8 *)calloc(h->split ? h->split->nclause + 1 : 1, 1);
  int ok   = 1;
  const HolClause *last = h->clause[h->empty];
  need[h->empty] = 1;
  if (last->rule == HOLR_NO_MODEL) {
    ok = hop_core(h->split, core);
    for (u32 i = 0, p = 0; i < h->split->nclause; i++) {
      need[h->split->clause.v[p + 1]] |= core[i];
      p += 2 + h->split->clause.v[p];
    }
  }
  for (u32 i = h->nclause; i-- > 0;) {
    for (u32 k = 0; need[i] && k < h->clause[i]->nprem; k++) {
      if (h->clause[i]->prem[k].kind == HOLP_CLAUSE) {
        need[h->clause[i]->prem[k].id] = 1;
      }
    }
  }
  o->f = open_memstream(&body, &nbody);
  for (u32 i = 0; i < h->nclause && ok; i++) {
    if (need[i] && h->clause[i]->rule != HOLR_NO_MODEL) {
      hop_clause(o, h->clause[i]);
    }
  }
  if (last->rule == HOLR_NO_MODEL && ok) {
    for (u32 i = 0, p = 0; i < h->split->nclause; i++) {
      const HolClause *c = h->clause[h->split->clause.v[p + 1]];
      if (core[i] && c->n > 0) {
        hop_split(o, c);
      }
      p += 2 + h->split->clause.v[p];
    }
    fprintf(o->f, "thf(c%u,plain,( $false ),inference(ho_no_model,[status(thm)],[", last->id);
    const char *comma = "";
    for (u32 i = 0, p = 0; i < h->split->nclause; i++) {
      const HolClause *c = h->clause[h->split->clause.v[p + 1]];
      if (core[i]) {
        fprintf(o->f, "%s%c%u", comma, c->n > 0 ? 's' : 'c', c->id);
        comma = ",";
      }
      p += 2 + h->split->clause.v[p];
    }
    fputs("])).\n", o->f);
  }
  fclose(o->f);
  ok = ok && !h->over && !h->full;
  if (ok) {
    o->f = open_memstream(&text, &ntext);
    fprintf(o->f, "%% SZS output start Proof for %s\n", g_cli_probpath);
    for (u32 i = 1; i < h->ntype; i++) {
      if (h->type[i].dom == 0 && h->type[i].name[0] != '$') {
        fprintf(o->f, "thf(ty%u,type,", i);
        hop_name(o->f, h->type[i].name);
        fputs(": $tType).\n", o->f);
      }
    }
    for (u32 i = 1; i < h->nsym; i++) {
      if (o->used[i] && o->sk_of[i] == 0) {
        fprintf(o->f, "thf(t%u,type,", i);
        hop_name(o->f, h->sym[i].name);
        fputs(": ", o->f);
        hop_type(o, h->sym[i].ty);
        fputs(").\n", o->f);
      }
    }
    fwrite(body, 1, nbody, o->f);
    fprintf(o->f, "%% SZS output end Proof for %s\n", g_cli_probpath);
    fclose(o->f);
  }
  free(body);
  free(need);
  free(core);
  free(o->sk_of);
  free(o->used);
  free(o->sk_done);
  free(o->comp_done);
  free(o->choice_done);
  free(o);
  return text;
}
