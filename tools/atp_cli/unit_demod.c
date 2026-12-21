// Match both faces of the rule at one site, keeping rule variables
// separate from source variables. For every variable shared by the two
// faces, its before-image under the source substitution must equal its
// after-image. Variables on just one face are universally quantified.
static u8 pc_demod_site(Term l, Term r, Term before, Term after, RewriteSubst *source) {
  RewriteSubst left = {{0}}, right = {{0}};
  if (!thvm_match(l, before, &left) || !thvm_match(r, after, &right)) {
    return 0u;
  }
  RewriteSubst trial = *source;
  for (u32 i = 0; i < REWRITE_MAX_VAR; i++) {
    if (left.bindings[i] && right.bindings[i] &&
        !thvm_match(left.bindings[i], right.bindings[i], &trial)) {
      return 0u;
    }
  }
  *source = trial;
  return 1u;
}

typedef struct { Term before, after; } PcDemodSite;

// Each disjoint rewrite site can use a fresh instance of the same
// rule. All the contexts in one source clause share one substitution.
static u8 pc_demod_walk(Term l, Term r, PcDemodSite *local, u32 n,
                        RewriteSubst *source, u8 *changed) {
  PcDemodSite *walk = local;
  u32 cap = ATP_WALK_INL;
  u8 ok = 1u;
  while (n > 0u) {
    PcDemodSite site = walk[--n];
    Term x = site.before, y = site.after;
    if (term_tag(x) == TAG_FVR && thvm_match(x, y, source)) {
      continue;
    }
    if (term_tag(x) == TAG_CTR && term_ext(x) == term_ext(l) &&
        (term_tag(r) == TAG_FVR || term_ext(y) == term_ext(r)) &&
        pc_demod_site(l, r, x, y, source)) {
      *changed = 1u;
      continue;
    }
    if (term_tag(x) != TAG_CTR || term_tag(y) != TAG_CTR ||
        term_ext(x) != term_ext(y) || term_ctr_n(x) != term_ctr_n(y)) {
      ok = 0u;
      break;
    }
    for (u32 i = term_ctr_n(x); i > 0u; i--) {
      if (n == cap) {
        walk = (PcDemodSite *)term_stack_grow(walk, local, &cap, sizeof(PcDemodSite));
      }
      walk[n++] = (PcDemodSite){ term_ctr_at(x, i - 1u), term_ctr_at(y, i - 1u) };
    }
  }
  term_stack_release(walk, local);
  return ok;
}

static u8 pc_demod_pair(Term l, Term r, Term a, Term b, Term c, Term d) {
  PcDemodSite local[ATP_WALK_INL] = {{b, d}, {a, c}};
  RewriteSubst source = {{0}};
  u8 changed = 0u;
  return pc_demod_walk(l, r, local, 2u, &source, &changed) && changed;
}

static u8 pc_demod_eq(Term l, Term r, Term a, Term b, Term c, Term d) {
  return (term_tag(l) == TAG_CTR &&
          (pc_demod_pair(l, r, a, b, c, d) || pc_demod_pair(l, r, a, b, d, c))) ||
         (term_tag(r) == TAG_CTR &&
          (pc_demod_pair(r, l, a, b, c, d) || pc_demod_pair(r, l, a, b, d, c)));
}
