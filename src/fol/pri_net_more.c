// The clause's numbers after the first 50 (pri_net.c): the inference and the derivation, what
// its terms, symbol pairs and literals share with the inputs and the goal, its variables, its
// place among the clauses so far, the problem.

static u32 cnf_px_mix(u32 h, u32 x) {
  h ^= x + 0x9e3779b9u + (h << 6) + (h >> 2);
  h *= 0x85ebca6bu;
  return h ^ (h >> 13);
}

static u32 *cnf_px_slot(struct CnfPf *p, u32 h, u8 add) {
  h |= 1u;
  if (add && 2u * (p->hused + 1u) > p->hcap) {
    u32  cap = p->hcap != 0u ? 2u * p->hcap : 4096u;
    u32 *k   = (u32 *)calloc(cap, sizeof(u32));
    u32 *v   = (u32 *)calloc(cap, sizeof(u32));
    if (k == NULL || v == NULL) {
      free(k);
      free(v);
      return NULL;
    }
    for (u32 i = 0u; i < p->hcap; i++) {
      if (p->hkey[i] != 0u) {
        u32 j = (p->hkey[i] * 2654435761u) & (cap - 1u);
        while (k[j] != 0u) {
          j = (j + 1u) & (cap - 1u);
        }
        k[j] = p->hkey[i];
        v[j] = p->hval[i];
      }
    }
    free(p->hkey);
    free(p->hval);
    p->hkey = k;
    p->hval = v;
    p->hcap = cap;
  }
  if (p->hcap == 0u) {
    return NULL;
  }
  u32 j = (h * 2654435761u) & (p->hcap - 1u);
  while (p->hkey[j] != h) {
    if (p->hkey[j] == 0u) {
      if (!add) {
        return NULL;
      }
      p->hkey[j] = h;
      p->hused++;
      return &p->hval[j];
    }
    j = (j + 1u) & (p->hcap - 1u);
  }
  return &p->hval[j];
}

// The walk of tok[i], a term or an atom: its hash with every variable alike, its size.
// Sets `flag` on the hashes of its proper terms and symbol pairs, or counts those known.
typedef struct {
  u32 terms, t_goal, big_goal, t_in, big_in, t_new, pairs, p_goal, p_new, eqvar, open;
} CnfPxSeen;

static u32 cnf_px_term(struct CnfPf *p, u32 *i, u32 n, u32 flag, CnfPxSeen *w, u32 *size, u32 *shape) {
  const struct CnfPfTok *t = &p->tok[*i];
  (*i)++;
  *size = 1u;
  if (t->kind == 0u) {
    *shape = 7u;
    return 7u;
  }
  u32 h = cnf_px_mix(11u, t->sym), sh = cnf_px_mix(13u, t->kind == 1u && t->arity == 0u ? 1u : t->sym);
  u32 vars = 0u;
  for (u32 a = 0u; a < t->arity && *i < n; a++) {
    const struct CnfPfTok *c = &p->tok[*i];
    u32 pair = cnf_px_mix(cnf_px_mix(cnf_px_mix(17u, t->sym), a), c->kind == 0u ? 5u : c->sym + 8u);
    u32 sz = 0u, cs = 0u;
    vars += c->kind == 0u;
    if (flag != 0u) {
      u32 *v = cnf_px_slot(p, pair, 1u);
      if (v != NULL) {
        *v |= flag;
      }
    } else {
      u32 *v = cnf_px_slot(p, pair, 0u);
      w->pairs++;
      w->p_goal += v != NULL && (*v & PX_GOAL) != 0u;
      w->p_new  += v == NULL;
    }
    h   = cnf_px_mix(h, cnf_px_term(p, i, n, flag, w, &sz, &cs));
    sh  = cnf_px_mix(sh, cs);
    *size += sz;
  }
  if (t->kind == 3u) {
    w->eqvar += vars != 0u;
  } else if (t->kind == 2u) {
    w->open += t->arity != 0u && vars == t->arity;
  }
  *shape = sh;
  if (t->kind != 1u) {
    return h;
  }
  if (flag != 0u) {
    u32 *v = cnf_px_slot(p, h, 1u);
    if (v != NULL) {
      *v |= flag;
    }
    return h;
  }
  const u32 *v = cnf_px_slot(p, h, 0u);
  w->terms++;
  if (v == NULL) {
    w->t_new++;
    return h;
  }
  w->t_in++;
  w->big_in = *size > w->big_in ? *size : w->big_in;
  if ((*v & PX_GOAL) != 0u) {
    w->t_goal++;
    w->big_goal = *size > w->big_goal ? *size : w->big_goal;
  }
  return h;
}

static CnfPxId *cnf_px_id(CnfState *s, u32 id) {
  struct CnfPf *p = s->pf;
  if (id >= p->npx) {
    CnfPxId *q = (CnfPxId *)realloc(p->px, (size_t)s->cap * sizeof *q);
    if (q == NULL) {
      return NULL;
    }
    memset(q + p->npx, 0, (size_t)(s->cap - p->npx) * sizeof *q);
    p->px  = q;
    p->npx = s->cap;
  }
  return &p->px[id];
}

// Where clause id stands in the derivation; a clause that never waited gets it from its parents.
static CnfPxId cnf_px_line(CnfState *s, u32 id, u32 deep) {
  struct CnfPf *p = s->pf;
  CnfPxId       none = {.gdist = PNET_FAR + 1u};
  if (id == FOL_NO_PARENT || id >= p->npx) {
    return none;
  }
  CnfPxId *me = &p->px[id];
  if (me->known || deep > 64u) {
    return *me;
  }
  const FolTrace *t = &s->trace[id];
  u8      input = t->rule == FOL_INF_INPUT;
  CnfPxId a = t->parent_a < id ? cnf_px_line(s, t->parent_a, deep + 1u) : none;
  CnfPxId b = t->parent_b < id ? cnf_px_line(s, t->parent_b, deep + 1u) : none;
  u32  near = a.gdist < b.gdist ? a.gdist : b.gdist;
  me->gdist = input ? (s->cgoal[id] != 0u ? 0u : PNET_FAR) : near < PNET_FAR ? near + 1u : PNET_FAR;
  me->depth = input ? 0u : (u16)((a.depth > b.depth ? a.depth : b.depth) + 1u);
  me->anc   = fminf(1.0f + a.anc + b.anc, 1e9f);
  me->ganc  = fminf((input && s->cgoal[id] != 0u ? 1.0f : 0.0f) + a.ganc + b.ganc, 1e9f);
  me->eqs   = fminf((t->rule == FOL_INF_PARAMOD || t->rule == FOL_INF_DEMOD ? 1.0f : 0.0f) + a.eqs + b.eqs, 1e9f);
  me->peak  = fmaxf((float)s->cweight[id], fmaxf(a.peak, b.peak));
  me->nlits = (u16)((s->clitcnt[id] >> 8) + (s->clitcnt[id] & 255u));
  me->known = !input || p->ready;
  return *me;
}

// The terms, symbol pairs and atoms of the inputs and of the goal, before the first selection.
static void cnf_px_inputs(CnfState *s) {
  struct CnfPf *p = s->pf;
  for (u32 id = 0u; id < s->n; id++) {
    const FolClause *c = cnf_clause_at(s, id);
    if (c == NULL || s->trace[id].rule != FOL_INF_INPUT) {
      continue;
    }
    u8  g    = s->cgoal[id] != 0u;
    u32 flag = PX_IN | (g ? PX_GOAL : 0u), n = cnf_pf_toks(p, c);
    for (u32 i = 0u; i < n;) {
      CnfPxSeen w = {0};
      u32 neg = p->tok[i].neg, size = 0u, shape = 0u, h = cnf_px_term(p, &i, n, flag, &w, &size, &shape);
      u32 *v = cnf_px_slot(p, cnf_px_mix(h, 23u), 1u);
      if (v != NULL) {
        *v |= (neg ? PX_IN_NEG : PX_IN_POS) | (g ? (neg ? PX_GOAL_NEG : PX_GOAL_POS) : 0u);
      }
    }
  }
}

// Past the subterm at t[i].
static u32 cnf_px_skip(const struct CnfPfTok *t, u32 i, u32 n) {
  u32 need = 1u;
  while (need != 0u && i < n) {
    need += (t[i].kind != 0u ? t[i].arity : 0u);
    need--;
    i++;
  }
  return i;
}

// Whether two atoms could unify, each variable's uses taken apart: 1 + the symbols they share, or 0.
static u32 cnf_px_fit(const struct CnfPfTok *a, u32 i, u32 na, const struct CnfPfTok *b, u32 j, u32 nb) {
  u32 ei = cnf_px_skip(a, i, na), same = 1u;
  while (i < ei && j < nb) {
    if (a[i].kind == 0u || b[j].kind == 0u) {
      i = cnf_px_skip(a, i, na);
      j = cnf_px_skip(b, j, nb);
      continue;
    }
    if (a[i].sym != b[j].sym || a[i].kind != b[j].kind || a[i].arity != b[j].arity) {
      return 0u;
    }
    same++;
    i++;
    j++;
  }
  return same;
}

// The goal's literals, the predicates' literals by sign and the problem's own numbers.
static void cnf_px_problem(CnfState *s) {
  struct CnfPf *p = s->pf;
  p->gtok    = (struct CnfPfTok *)calloc(PNET_GTOKS, sizeof *p->gtok);
  p->npcount = 2u * p->nsym;
  p->pcount  = (u32 *)calloc(p->npcount != 0u ? p->npcount : 1u, sizeof(u32));
  if (p->gtok == NULL || p->pcount == NULL) {
    return;
  }
  u32 inputs = 0u, horn = 0u, preds = 0u, funs = 0u, cons = 0u;
  double weight = 0.0;
  for (u32 id = 0u; id < s->n; id++) {
    const FolClause *c = cnf_clause_at(s, id);
    if (c == NULL || s->trace[id].rule != FOL_INF_INPUT) {
      continue;
    }
    u32 n = cnf_pf_toks(p, c), pos = 0u;
    for (u32 i = 0u; i < c->n_lits; i++) {
      pos += c->lits[i].sign == 0u;
    }
    inputs++;
    horn   += pos <= 1u;
    weight += (double)s->cweight[id];
    for (u32 i = 0u; i < n; i = cnf_px_skip(p->tok, i, n)) {
      const struct CnfPfTok *t = &p->tok[i];
      if (t->kind == 2u && t->sym < p->nsym) {
        p->pcount[2u * t->sym + (t->neg != 0u)]++;
      }
      u32 e = cnf_px_skip(p->tok, i, n);
      if (s->cgoal[id] != 0u && p->glits < PNET_GLITS && p->gn + (e - i) <= PNET_GTOKS) {
        p->gat[p->glits++] = p->gn;
        memcpy(p->gtok + p->gn, t, (e - i) * sizeof *t);
        p->gn += e - i;
        p->gat[p->glits] = p->gn;
      }
    }
    for (u32 i = 0u; i < n; i++) {   // a symbol is new when this clause is the first to use it
      const struct CnfPfTok *t = &p->tok[i];
      if (t->kind == 0u || t->kind == 3u) {
        continue;
      }
      u32 *v = cnf_px_slot(p, cnf_px_mix(cnf_px_mix(43u, t->sym), t->kind), 1u);
      if (v != NULL && *v == 0u) {
        *v = 1u;
        preds += t->kind == 2u;
        funs  += t->kind == 1u && t->arity != 0u;
        cons  += t->kind == 1u && t->arity == 0u;
      }
    }
  }
  p->pglob[0] = inputs != 0u ? 8.0f * (float)horn / (float)inputs : 0.0f;
  p->pglob[1] = (float)p->glits;
  p->pglob[2] = (float)preds;
  p->pglob[3] = (float)funs;
  p->pglob[4] = (float)cons;
  p->pglob[5] = inputs != 0u ? (float)(weight / inputs) : 0.0f;
}

// Numbers 96 to 121: the clause against the goal's literals and the inputs' predicates.
static void cnf_px_more(CnfState *s, u32 id, const float *f, u32 n, float *x) {
  struct CnfPf *p = s->pf;
  u32   opp = 0u, same = 0u, big_opp = 0u, big_same = 0u, popp = 0u, psame = 0u, dead = 0u, fresh = 0u;
  float least = 1e9f, most = 0.0f, sum = 0.0f, vdeep = 0.0f, vhigh = 1e9f;
  for (u32 i = 0u; i < n; i = cnf_px_skip(p->tok, i, n)) {
    const struct CnfPfTok *t = &p->tok[i];
    u32 fo = 0u, fs = 0u, po = 0u, ps = 0u;
    for (u32 g = 0u; g < p->glits; g++) {
      const struct CnfPfTok *q = p->gtok + p->gat[g];
      if (q->sym != t->sym || q->kind != t->kind) {
        continue;
      }
      u32 k = cnf_px_fit(p->tok, i, n, p->gtok, p->gat[g], p->gat[g + 1u]);
      if ((q->neg != 0u) != (t->neg != 0u)) {
        po = 1u;
        fo = k > fo ? k : fo;
      } else {
        ps = 1u;
        fs = k > fs ? k : fs;
      }
    }
    opp      += fo != 0u;
    same     += fs != 0u;
    big_opp   = fo > big_opp ? fo : big_opp;
    big_same  = fs > big_same ? fs : big_same;
    popp     += po;
    psame    += ps;
    if (t->kind == 2u) {
      u8    known = 2u * t->sym + 1u < p->npcount;
      u32   other = known ? p->pcount[2u * t->sym + (t->neg == 0u)] : 0u;
      u32   mine  = known ? p->pcount[2u * t->sym + (t->neg != 0u)] : 0u;
      dead  += other == 0u;
      fresh += other + mine == 0u;
      least  = (float)other < least ? (float)other : least;
      most   = (float)other > most ? (float)other : most;
      sum   += cnf_pn_lg((float)other);
    }
  }
  for (u32 i = 0u; i < n; i++) {
    if (p->tok[i].kind == 0u) {
      vdeep = fmaxf(vdeep, p->tok[i].depth);
      vhigh = fminf(vhigh, p->tok[i].depth);
    }
  }
  const CnfPxId *me = &p->px[id];
  const float y[PNET_RAW - PNET_V1] = {
    opp, same, big_opp, big_same, f[0] - (float)opp, popp, psame, dead, least < 1e9f ? least : 0.0f, most, sum, fresh,
    p->sel_w > 0 ? 8.0f * f[6] / p->sel_w : 8.0f, p->put_w > 0 ? 8.0f * f[6] / p->put_w : 8.0f,
    me->anc > 0 ? 8.0f * me->ganc / me->anc : 0.0f, me->ganc, me->eqs, me->peak, vdeep, vhigh < 1e9f ? vhigh : 0.0f,
    p->pglob[0], p->pglob[1], p->pglob[2], p->pglob[3], p->pglob[4], p->pglob[5],
  };
  for (u32 i = 0u; i < PNET_RAW - PNET_V1; i++) {
    x[PNET_V1 + i] = cnf_pn_lg(y[i]);
  }
  p->put_w += (f[6] - p->put_w) / (p->stored < 200u ? (float)p->stored + 1.0f : 200.0f);
}

// All numbers of clause id, each through log2(1 + x); tok holds its n symbols.
static void cnf_px_all(CnfState *s, u32 id, const float *f, u32 n, float *x) {
  struct CnfPf   *p = s->pf;
  const FolTrace *t = &s->trace[id];
  cnf_pn_features(f, p->tok, n, x);
  if (cnf_px_id(s, id) == NULL) {
    memset(x + PNET_M, 0, (PNET_RAW - PNET_M) * sizeof *x);
    return;
  }
  CnfPxId *me = &p->px[id];
  u8 first = !me->put, input = t->rule == FOL_INF_INPUT;
  (void)cnf_px_line(s, id, 0u);
  CnfPxId a = cnf_px_line(s, t->parent_a, 0u), b = cnf_px_line(s, t->parent_b, 0u);
  if (first && t->parent_a < p->npx && a.kids < 65535u) {
    p->px[t->parent_a].kids++;
  }
  if (first && t->parent_b < p->npx && b.kids < 65535u) {
    p->px[t->parent_b].kids++;
  }
  me->nlits = (u16)f[0];
  me->put = 1u;
  CnfPxSeen w = {0};
  u32 g_same = 0u, g_opp = 0u, i_same = 0u, i_opp = 0u, whole = 0u, shapes = 0u, least = 0u, preds = 0u, last = ~0u;
  for (u32 i = 0u; i < n;) {
    u32 neg = p->tok[i].neg, size = 0u, shape = 0u;
    preds += p->tok[i].kind == 2u && p->tok[i].sym != last;
    last   = p->tok[i].sym;
    u32        h = cnf_px_term(p, &i, n, 0u, &w, &size, &shape);
    const u32 *v = cnf_px_slot(p, cnf_px_mix(h, 23u), 0u);
    u32        q = v != NULL ? *v : 0u;
    g_same += (q & (neg ? PX_GOAL_NEG : PX_GOAL_POS)) != 0u;
    g_opp  += (q & (neg ? PX_GOAL_POS : PX_GOAL_NEG)) != 0u;
    i_same += (q & (neg ? PX_IN_NEG : PX_IN_POS)) != 0u;
    i_opp  += (q & (neg ? PX_IN_POS : PX_IN_NEG)) != 0u;
    whole  += cnf_px_mix(h, 29u + neg);
    shapes += cnf_px_mix(shape, 31u + neg);
    least   = least == 0u || size < least ? size : least;
  }
  u32 *c1 = p->ready ? cnf_px_slot(p, cnf_px_mix(whole, 37u), 1u) : NULL;
  u32  n1 = c1 != NULL ? (*c1)++ : 0u;
  u32 *c2 = p->ready ? cnf_px_slot(p, cnf_px_mix(shapes, 41u), 1u) : NULL;
  u32  n2 = c2 != NULL ? (*c2)++ : 0u;
  p->stored += first;
  // Variables: the most used one, those used once, those in more than one literal.
  u32 vmax = 0u, once = 0u, across = 0u, vn = 0u;
  struct { u32 v, n, lit; u8 more; } var[32];
  for (u32 i = 0u; i < n; i++) {
    if (p->tok[i].kind != 0u) {
      continue;
    }
    u32 k = 0u;
    while (k < vn && var[k].v != p->tok[i].sym) {
      k++;
    }
    if (k == vn) {
      if (vn == 32u) {
        continue;
      }
      var[vn].v = p->tok[i].sym;
      var[vn].n = 0u;
      var[vn].lit = p->tok[i].lit;
      var[vn++].more = 0u;
    }
    var[k].n++;
    var[k].more |= var[k].lit != p->tok[i].lit;
  }
  for (u32 k = 0u; k < vn; k++) {
    vmax    = var[k].n > vmax ? var[k].n : vmax;
    once   += var[k].n == 1u;
    across += var[k].more;
  }
  float wa = f[CNF_PF_OWN + 4], wb = f[CNF_PF_OWN + 5], wp = wa > wb ? wa : wb;
  u32   r = t->rule, lits = (u32)f[0], pos = (u32)f[1], posq = (u32)f[4];
  float g = 0, all = 0;
  for (u32 i = 0u; i < n; i++) {
    g   += p->tok[i].kind != 0u && p->tok[i].goal > 0;
    all += p->tok[i].kind == 1u || p->tok[i].kind == 2u;
  }
  u8 simp = r == FOL_INF_FSD || r == FOL_INF_REFLEX || r == FOL_INF_FACTOR || r == FOL_INF_EQ_FACTOR;
  const float y[PNET_V1 - PNET_M] = {
    input, r == FOL_INF_RESOLVE, r == FOL_INF_PARAMOD, r == FOL_INF_DEMOD, simp,
    !input && !simp && r != FOL_INF_RESOLVE && r != FOL_INF_PARAMOD && r != FOL_INF_DEMOD,
    me->gdist, me->depth, me->anc, a.nlits, b.nlits, a.kids, b.kids, a.gdist, b.gdist,
    f[6] > wp ? f[6] - wp : 0, wp > f[6] ? wp - f[6] : 0,
    w.terms, w.t_goal, w.big_goal, w.t_in, w.big_in, w.t_new, w.p_goal, w.p_new, w.pairs,
    g_same, g_opp, i_same, i_opp, n1, n2, p->sel, p->stored,
    lits == 1u, lits > 1u && pos <= 1u, pos == 0u, lits == 1u && posq == 1u,
    vmax, once, across, w.eqvar, w.open, least, preds, all > 0 ? 8 * g / all : 0,
  };
  for (u32 i = 0u; i < PNET_V1 - PNET_M; i++) {
    x[PNET_M + i] = cnf_pn_lg(y[i]);
  }
  cnf_px_more(s, id, f, n, x);
}

// The net's value, high for a clause to select.
static float cnf_pf_net(const struct CnfPf *p, const float *x) {
  const CnfPfNet *q = &p->net;
  float  v[2][PNET_WIDE];
  float *in = v[0], *out = v[1];
  for (u32 j = 0u; j < q->m; j++) {
    in[j] = (x[q->idx[j]] - q->mean[j]) * q->istd[j];
  }
  for (u32 l = 0u; l < q->layers; l++) {
    u32 ni = q->n[l], no = q->n[l + 1u];
    memcpy(out, q->b[l], no * sizeof *out);
    for (u32 i = 0u; i < ni; i++) {
      float        z = in[i];
      const float *w = q->w[l] + (size_t)i * no;
      if (z == 0.0f) {
        continue;
      }
      for (u32 j = 0u; j < no; j++) {
        out[j] += z * w[j];
      }
    }
    for (u32 j = 0u; j < no && l + 1u < q->layers; j++) {
      out[j] = out[j] > 0 ? out[j] : 0;
    }
    float *swap = in;
    in  = out;
    out = swap;
  }
  return in[0];
}

static void cnf_px_pop(CnfState *s, u32 id) {
  struct CnfPf *p = s->pf;
  p->sel_w += ((float)s->cweight[id] - p->sel_w) / (p->sel < 50u ? (float)p->sel + 1.0f : 50.0f);
  p->sel++;
}
