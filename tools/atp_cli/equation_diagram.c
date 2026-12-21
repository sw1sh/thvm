// Congruence closure of a finite diagram. Each link between roots
// remembers the original endpoints of the merge. Its proof can only
// need paths that existed before that link was inserted.
typedef struct {
  u16 parent, size, time, a, b;
  int row, proof;
  u8 reverse;
} EdLink;

typedef struct {
  LoState *s;
  EdLink link[LO_TERMS];
  u16 table[LO_MAP];
  u32 known, merges;
  int reflex;
} EdState;

typedef struct {
  u16 a, b;
  int row;
  u8 reverse;
} EdRule;

static u32 ed_arity(u32 op) {
  switch (op) {
    case 0u: case 1u: case LO_MUL: case LO_LEFT: case LO_RIGHT: return 2u;
    case LO_COMP: case LO_CONVERSE: return 1u;
    default: return lo_app(op);
  }
}

static void ed_extend(EdState *d) {
  while (d->known < d->s->n) {
    u16 i = d->known++;
    d->link[i] = (EdLink){.parent = i, .size = 1u, .time = UINT16_MAX};
  }
}

static u16 ed_root(const EdState *d, u16 t) {
  while (d->link[t].parent != t) {
    t = d->link[t].parent;
  }
  return t;
}

static int ed_same(EdState *d, u16 a, u16 b) {
  ed_extend(d);
  return ed_root(d, a) == ed_root(d, b);
}

// Union by size without path compression. Link times increase strictly
// on the path from a node to its current representative.
static void ed_merge(EdState *d, u16 a, u16 b, int row, int reverse) {
  ed_extend(d);
  u16 x = ed_root(d, a), y = ed_root(d, b);
  if (x == y) {
    return;
  }
  if (d->link[x].size > d->link[y].size) {
    u16 t = x;
    x = y;
    y = t;
    t = a;
    a = b;
    b = t;
    reverse = !reverse;
  }
  EdLink *p = &d->link[x];
  p->parent = y;
  p->time = ++d->merges;
  p->a = a;
  p->b = b;
  p->row = row;
  p->reverse = reverse;
  d->link[y].size += p->size;
}

static int ed_close(EdState *d) {
  LoState *s = d->s;
  ed_extend(d);
  u32 before;
  do {
    if (lo_late(s)) {
      return 0;
    }
    before = d->merges;
    memset(d->table, 0, sizeof d->table);
    for (u16 i = 0u; i < d->known; i++) {
      LoTerm t = s->term[i];
      u32 n = ed_arity(t.op);
      if (!n) {
        continue;
      }
      u16 a = ed_root(d, t.a), b = n == 1u ? 0u : ed_root(d, t.b);
      u32 h = (t.op * 0x9e3779b9u + a * 0x31a32au + b * 0x210debu) & (LO_MAP - 1u);
      while (d->table[h]) {
        u16 j = d->table[h] - 1u;
        LoTerm q = s->term[j];
        if (q.op == t.op && ed_root(d, q.a) == a && (n == 1u || ed_root(d, q.b) == b)) {
          ed_merge(d, i, j, 0, 0);
          break;
        }
        h = (h + 1u) & (LO_MAP - 1u);
      }
      if (!d->table[h]) {
        d->table[h] = i + 1u;
      }
    }
  } while (before != d->merges);
  return 1;
}

// A variable stands for the entire argument, even when that argument
// contains other variables. The substitution is simultaneous.
static u16 ed_subst(LoState *s, const LoTerm *terms, u16 x, const u16 *v) {
  LoTerm t = terms[x];
  switch (ed_arity(t.op)) {
    case 2u: {
      u16 a = ed_subst(s, terms, t.a, v);
      u16 b = ed_subst(s, terms, t.b, v);
      return lo_term(s, t.op, a, b);
    }
    case 1u: return lo_term(s, t.op, ed_subst(s, terms, t.a, v), 0u);
    default: return t.op == LO_VAR ? v[t.a] : lo_term(s, t.op, 0u, 0u);
  }
}

static void ed_apply(EdState *d, EdRule r, u16 x, u16 y, u16 z) {
  if (!r.row || d->s->stop) {
    return;
  }
  u16 v[] = {x, y, z};
  u16 a = ed_subst(d->s, d->s->term, r.a, v);
  u16 b = ed_subst(d->s, d->s->term, r.b, v);
  ed_merge(d, a, b, r.row, r.reverse);
}

static int ed_prove(EdState *d, u16 x, u16 y, u32 depth);

static int ed_edge(EdState *d, EdLink *p, u32 depth) {
  LoState *s = d->s;
  if (p->proof || s->stop) {
    return p->proof;
  }
  int h;
  if (p->row) {
    if (p->reverse) {
      h = lo_step(s, p->b, p->a, p->row, 0, 0);
      h = lo_rw(s, lo_step(s, p->a, p->a, d->reflex, 0, 0), h, p->a, p->b);
    } else {
      h = lo_step(s, p->a, p->b, p->row, 0, 0);
    }
  } else {
    LoTerm a = s->term[p->a], b = s->term[p->b];
    h = lo_step(s, p->a, p->a, d->reflex, 0, 0);
    if (a.a != b.a) {
      int q = ed_prove(d, a.a, b.a, depth + 1u);
      h = lo_rw(s, h, q, p->a, lo_term(s, a.op, b.a, a.b));
    }
    if (a.b != b.b) {
      int q = ed_prove(d, a.b, b.b, depth + 1u);
      h = lo_rw(s, h, q, p->a, p->b);
    }
  }
  p->proof = h;
  return h;
}

// Split at the most recent merge on the path. On each side only
// earlier links are needed to get back to the original endpoints.
static int ed_prove(EdState *d, u16 x, u16 y, u32 depth) {
  LoState *s = d->s;
  if (depth > 256u || s->stop || !ed_same(d, x, y)) {
    s->stop = 1;
    return 0;
  }
  if (x == y) {
    return lo_step(s, x, y, d->reflex, 0, 0);
  }
  u16 a = x, b = y;
  EdLink *p = NULL;
  int reverse = 0;
  while (a != b) {
    reverse = d->link[a].time > d->link[b].time;
    if (reverse) {
      p = &d->link[b];
      b = p->parent;
    } else {
      p = &d->link[a];
      a = p->parent;
    }
  }
  int h = ed_edge(d, p, depth);
  u16 l = reverse ? p->b : p->a, r = reverse ? p->a : p->b;
  if (reverse) {
    h = lo_rw(s, lo_step(s, l, l, d->reflex, 0, 0), h, l, r);
  }
  if (x != l) {
    int q = ed_prove(d, x, l, depth + 1u);
    h = lo_rw(s, h, q, x, r);
  }
  if (y != r) {
    int q = ed_prove(d, r, y, depth + 1u);
    h = lo_rw(s, h, q, x, y);
  }
  return h;
}
