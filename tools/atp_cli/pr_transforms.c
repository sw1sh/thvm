static int pr_flat_term_eq(Term a, Term b) {
  u8 ta = term_tag(a), tb = term_tag(b);
  if (ta != tb) return 0;
  if (ta == TAG_CTR) {
    if (term_ext(a) != term_ext(b)) return 0;
    u32 n = term_ctr_n(a);
    if (n != term_ctr_n(b)) return 0;
    for (u32 i = 0; i < n; i++)
      if (!pr_flat_term_eq(term_ctr_at(a, i), term_ctr_at(b, i))) return 0;
    return 1;
  }
  if (ta == TAG_FVR) return term_ext(a) == term_ext(b);
  return term_val(a) == term_val(b);
}
// A named subterm must be GROUND: the fresh name is a 0-ary constant, so
// naming a variable-bearing subterm t(X) would assert sFlat = t(X) for
// EVERY X -- collapsing all instances to one value, an unsound axiom.
// (Caught live: COL069-1, a Satisfiable problem with the non-ground goal
// apply(Y,f(Y)) != ..., was "refuted" through sFlat0 = f(X1).)  The tgt
// transform handles non-ground naming soundly with a functor over the
// variables; goal flattening is ground-only by construction.
static u8 pr_flat_term_ground(Term t) {
  if (term_tag(t) == TAG_FVR) return 0u;
  if (term_tag(t) == TAG_CTR) {
    u32 n = term_ctr_n(t);
    for (u32 i = 0; i < n; i++)
      if (!pr_flat_term_ground(term_ctr_at(t, i))) return 0u;
  }
  return 1u;
}
static void pr_flatten_collect(Term t, Term *subs, u32 *nsub, u32 cap) {
  if (term_tag(t) != TAG_CTR) return;
  u32 n = term_ctr_n(t);
  if (n == 0u) return;                       // constant: not compound
  for (u32 i = 0; i < n; i++)
    pr_flatten_collect(term_ctr_at(t, i), subs, nsub, cap);   // inner first
  if (!pr_flat_term_ground(t)) return;       // ground-only (soundness)
  for (u32 i = 0; i < *nsub; i++)
    if (pr_flat_term_eq(subs[i], t)) return; // already named
  if (*nsub < cap) subs[(*nsub)++] = t;
}
static void pr_flatten_goal(PrProblem *pr) {
  if (pr->goal_l == 0) return;
  Term subs[128];
  u32  nsub = 0;
  pr_flatten_collect(pr->goal_l, subs, &nsub, 128u);
  pr_flatten_collect(pr->goal_r, subs, &nsub, 128u);
  if (nsub == 0u) return;
  // Open a strictly-minimal precedence BAND for the fresh names.  twee
  // ranks every symbol by a total occurrence-count key (SequentialMain
  // funOccs) -- there are NO precedence ties.  Giving all fresh constants
  // the same precedence (0) leaves every fresh<->fresh and fresh<->skolem
  // equation KBO-incomparable, so the distributivity / median completions
  // (ALG212-10 etc.) drown in unorientable pairs instead of orienting the
  // named definitions.  Shift every existing symbol whose precedence is in
  // the real band (>= PR_LABEL_BASE) up by nsub, then hand the fresh
  // constants DISTINCT precedences PR_LABEL_BASE .. PR_LABEL_BASE+nsub-1
  // (inner subterms, collected first, lowest) so they stay below every
  // original function yet remain mutually comparable.
  u32 ncap = PR_MAX_SYMS + PR_LABEL_BASE;
  for (u32 l = PR_LABEL_BASE; l < ncap; l++)
    if (pr->precedence[l] >= PR_LABEL_BASE) pr->precedence[l] += nsub;
  pr->fresh_sym_base = pr->n_syms;
  for (u32 i = 0; i < nsub; i++) {
    if (pr->n_syms >= PR_MAX_SYMS) break;
    if (pr->n_eqns >= PR_MAX_EQNS) break;
    u32 lbl = PR_LABEL_BASE + pr->n_syms;
    snprintf(pr->syms[pr->n_syms].name, PR_NAME_LEN, "sFlat%u", i);
    pr->syms[pr->n_syms].arity = 0u;
    pr->weights[lbl]    = 1u;                  // minimal weight -> subterm > fresh
    pr->precedence[lbl] = PR_LABEL_BASE + i;   // distinct, minimal band
    pr->n_syms++;
    Term fresh = term_new_ctr(lbl, NULL, 0);
    pr->eq_l[pr->n_eqns] = fresh;   // fresh = subterm  (orients subterm -> fresh)
    pr->eq_r[pr->n_eqns] = subs[i];
    pr->eq_def[pr->n_eqns] = lbl;
    pr->n_eqns++;
  }
  pr->n_fresh_syms = pr->n_syms - pr->fresh_sym_base;
}

// --- Vampire tgt (twee_goal_transformation) port ----------------------
//
// Vampire's `tgt=ground|full` (Shell/TweeGoalTransformation.cpp, used
// by 191 of ~400 UEQ-schedule strategies) is Twee's goal-directed
// preprocessing applied to EVERY goal-derived unit: name each compound
// subterm of the negated conjecture bottom-up with a fresh minimal
// symbol.  pr_flatten_goal above is the goal-equation-only, ground-only
// special case; on the machine-equationalized '-10' class the final
// goal equation is a bare `a != b` while the conjecture's content
// lives in its sibling negated_conjecture units, so the goal-only
// flatten is a no-op exactly where the transformation matters.
//
// pr_tgt_transform generalizes it:
//   * scope: the CONCLUSION goal sides AND every conjecture-role
//     EQUATION -- the FindProof CLI exports their emitted indices via
//     THVM_ATP_TGT_EQNS (the .pr format has no role field).
//   * full mode (ground_only=0): non-ground subterms are named too,
//     with a fresh FUNCTION over the subterm's distinct variables --
//     skipped when folding would not decrease constant-weight KBO
//     (nodes <= nvars + 1: Vampire's linear-term guard, e.g. f(X,Y)),
//     and when the fresh functor would exceed the term reader's
//     arity-8 bound.
//   * dedup modulo variable renaming (Vampire's Renaming::normalize):
//     keys are first-occurrence renumbered clones, so alpha-equivalent
//     subterms across clauses share one definition.
// Definitions `fresh(vars) = subterm` are ADDED as axioms and nothing
// is replaced in-place -- intake interreduction folds the conjecture
// cone onto the fresh names (Vampire makes the same observation:
// "Simplification will rewrite the first axiom to f(sF1,b) = sF0").
// Soundness: conservative definitional extension, exactly
// pr_flatten_goal's argument.  Default OFF (THVM_ATP_TGT unset).
#define PR_TGT_MAX_SUBS 512u
static Term pr_tgt_subs[PR_TGT_MAX_SUBS];    // normalized keys, inner-first
static u32  pr_tgt_sub_nv[PR_TGT_MAX_SUBS];  // distinct vars per key
static u8   pr_tgt_sub_goal[PR_TGT_MAX_SUBS];// key seen in the CONJECTURE cone
static u32  pr_tgt_nsubs;

// Renumber-clone: variables mapped to 0..k-1 by first occurrence;
// counts nodes (symbols + variable occurrences, Vampire t->weight()).
static Term pr_tgt_norm_rec(Term t, u32 *map, u32 *nv, u32 *nodes) {
  (*nodes)++;
  u8 tg = term_tag(t);
  if (tg == TAG_FVR) {
    u32 id = term_ext(t);
    u32 j;
    for (j = 0; j < *nv; j++) if (map[j] == id) break;
    if (j == *nv) { map[*nv] = id; (*nv)++; }
    return term_new_fvr(j);
  }
  if (tg != TAG_CTR) return t;
  Term kids[8];
  u32 n = term_ctr_n(t);
  for (u32 i = 0; i < n; i++)
    kids[i] = pr_tgt_norm_rec(term_ctr_at(t, i), map, nv, nodes);
  return term_new_ctr(term_ext(t), (n > 0u) ? kids : NULL, n);
}

// goal_mark = 1 when collecting from the CONJECTURE cone (goal sides /
// conjecture-role units): sets the key's goal flag -- on the dedup hit
// too, so a subterm shared with an axiom still counts as goal-cone.
static void pr_tgt_collect(Term t, int ground_only, int goal_mark) {
  if (term_tag(t) != TAG_CTR) return;
  u32 n = term_ctr_n(t);
  if (n == 0u) return;                        // constant: not compound
  for (u32 i = 0; i < n; i++)
    pr_tgt_collect(term_ctr_at(t, i), ground_only, goal_mark); // inner first
  u32 map[PR_MAX_VARS];
  u32 nv = 0u, nodes = 0u;
  Term key = pr_tgt_norm_rec(t, map, &nv, &nodes);
  if (ground_only && nv > 0u) return;
  if (nodes <= nv + 1u) return;   // linear guard (folding not decreasing)
  if (nv > 8u) return;            // fresh functor beyond the arity-8 reader
  for (u32 i = 0; i < pr_tgt_nsubs; i++)
    if (pr_tgt_sub_nv[i] == nv && pr_flat_term_eq(pr_tgt_subs[i], key)) {
      if (goal_mark) pr_tgt_sub_goal[i] = 1u;
      return;                     // already named (modulo renaming)
    }
  if (pr_tgt_nsubs < PR_TGT_MAX_SUBS) {
    pr_tgt_subs[pr_tgt_nsubs]     = key;
    pr_tgt_sub_nv[pr_tgt_nsubs]   = nv;
    pr_tgt_sub_goal[pr_tgt_nsubs] = (u8)(goal_mark != 0);
    pr_tgt_nsubs++;
  }
}

// Render a pr-layer term with signature names (X<k> for variables),
// e.g. mult(X0,ld(X0,X1)) -- diagnostics only (the tgt debug dump).
static void pr_print_term(FILE *fp, const PrProblem *pr, Term t) {
  u8 tg = term_tag(t);
  if (tg == TAG_FVR) { fprintf(fp, "X%u", term_ext(t)); return; }
  if (tg != TAG_CTR) { fprintf(fp, "?%u/%u", tg, term_ext(t)); return; }
  u32 lbl = term_ext(t);
  if (lbl >= PR_LABEL_BASE && lbl < PR_LABEL_BASE + pr->n_syms)
    fputs(pr->syms[lbl - PR_LABEL_BASE].name, fp);
  else
    fprintf(fp, "C%u", lbl);
  u32 n = term_ctr_n(t);
  if (n == 0u) return;
  fputc('(', fp);
  for (u32 i = 0; i < n; i++) {
    if (i > 0u) fputc(',', fp);
    pr_print_term(fp, pr, term_ctr_at(t, i));
  }
  fputc(')', fp);
}

// History export ('Y' records): the signature with names, so rule content
// can be keyed by name across lanes.  No-op unless the export records s.
static void pr_history_symbols(AtpState *s, const PrProblem *pr) {
  for (u32 i = 0; i < pr->n_syms; i++) {
    u8 fresh = (u8)(i >= pr->fresh_sym_base &&
                    i < pr->fresh_sym_base + pr->n_fresh_syms);
    thvm_atp_history_symbol(s, PR_LABEL_BASE + i, pr->syms[i].arity, fresh,
                            pr->syms[i].name);
  }
}

// Fold-mode (Vampire "born already inter-reduced", TweeGoalTransformation
// .cpp:23-28 + the bottom-up transformSubterm returning `res` at :218):
// rewrite each maximal proper compound subterm of `t` that matches a
// named key (index < limit, modulo variable renaming) to fresh_j applied
// to the subterm's actual variables in key order.  only_proper=1 leaves
// the top node unfolded -- used for a definition BODY, whose own fresh
// symbol it defines; only_proper=0 may fold the whole term (goal-derived
// units, folded in place like apply()'s `u = nc` at :250).  Because
// pr_tgt_collect is inner-first, every proper subterm of key i has index
// < i, so limit=i during a body fold matches only already-materialized
// definitions.  Without this the definitions carry the full deep nesting
// (multiply(x,multiply(x,y))=sF1) and (a) their deep LHS superposes into
// the general ring axioms and (b) the goal cannot fold -- rewriting an
// inner subterm first (multiply(x,y)->sF0) breaks the deep rule's match,
// stalling the fold and flooding CP formation.
static Term pr_tgt_fold_term(const PrProblem *pr, Term t, int only_proper,
                             u32 limit) {
  if (term_tag(t) != TAG_CTR) return t;
  u32 n = term_ctr_n(t);
  if (n == 0u) return t;                        // constant / nullary
  if (!only_proper) {
    u32 map[PR_MAX_VARS];
    u32 nv = 0u, nodes = 0u;
    Term key = pr_tgt_norm_rec(t, map, &nv, &nodes);
    for (u32 i = 0; i < limit && i < pr_tgt_nsubs; i++)
      if (pr_tgt_sub_nv[i] == nv && pr_flat_term_eq(pr_tgt_subs[i], key)) {
        u32 lbl = PR_LABEL_BASE + pr->fresh_sym_base + i;
        Term args[8];
        for (u32 v = 0; v < nv; v++) args[v] = term_new_fvr(map[v]);
        return term_new_ctr(lbl, (nv > 0u) ? args : NULL, nv);
      }
  }
  Term kids[8];
  for (u32 i = 0; i < n; i++)
    kids[i] = pr_tgt_fold_term(pr, term_ctr_at(t, i), 0, limit);
  return term_new_ctr(term_ext(t), (n > 0u) ? kids : NULL, n);
}

static void pr_tgt_transform_ex(PrProblem *pr, int ground_only, int all_eqns,
                                int fold, const u8 *conj_eqns) {
  if (pr->goal_l == 0) return;
  pr_tgt_nsubs = 0u;
  // Conjecture-role equations (emitted indices from the CLI), then the
  // CONCLUSION goal sides.  Bottom-up + cached, so the numbering is
  // inner-first like pr_flatten_goal's.
  // all_eqns (Vampire gtg=all analog): EVERY input equation gets the
  // goal role, so every axiom's compound subterms are named too -- the
  // whole problem folds onto definitional layers (the shape of the
  // tgt=full:gtg=all strategy that wins Vampire's GRP loop-theory
  // family: its proofs introduce sF* definitions for AXIOM subterms
  // like mult(X0,mult(X1,X2)), not just the conjecture cone).
  if (all_eqns) {
    for (u32 i = 0; i < pr->n_eqns; i++) {
      pr_tgt_collect(pr->eq_l[i], ground_only, 0);
      pr_tgt_collect(pr->eq_r[i], ground_only, 0);
    }
  }
  // Conjecture-role units: collected with the goal mark (under all_eqns
  // this pass only re-marks already-collected keys), and the units
  // themselves are goal-derived seeds for the spb=goal derivation bit.
  if (conj_eqns != NULL) {
    for (u32 idx = 0u; idx < pr->n_eqns; idx++) {
      if (conj_eqns[idx]) {
        pr_tgt_collect(pr->eq_l[idx], ground_only, 1);
        pr_tgt_collect(pr->eq_r[idx], ground_only, 1);
        pr->eq_gd[idx] = 1u;
      }
    }
  }
  const char *el = (conj_eqns == NULL) ? getenv("THVM_ATP_TGT_EQNS") : NULL;
  if (el != NULL) {
    const char *p = el;
    while (*p != '\0') {
      while (*p != '\0' && !isdigit((unsigned char)*p)) p++;
      if (*p == '\0') break;
      u32 idx = (u32)strtoul(p, (char **)&p, 10);
      if (idx < pr->n_eqns) {
        pr_tgt_collect(pr->eq_l[idx], ground_only, 1);
        pr_tgt_collect(pr->eq_r[idx], ground_only, 1);
        pr->eq_gd[idx] = 1u;
      }
    }
  }
  u32 ng = (pr->n_goals > 0u) ? pr->n_goals : 0u;
  for (u32 g = 0; g < ng; g++) {
    pr_tgt_collect(pr->goals_l[g], ground_only, 1);
    pr_tgt_collect(pr->goals_r[g], ground_only, 1);
  }
  if (pr_tgt_nsubs == 0u) return;
  // Minimal-band precedence for the fresh names -- same discipline as
  // pr_flatten_goal (distinct precedences, below every original
  // symbol, inner subterms lowest).
  u32 nsub = pr_tgt_nsubs;
  u32 ncap = PR_MAX_SYMS + PR_LABEL_BASE;
  for (u32 l = PR_LABEL_BASE; l < ncap; l++)
    if (pr->precedence[l] >= PR_LABEL_BASE) pr->precedence[l] += nsub;
  pr->fresh_sym_base = pr->n_syms;
  u32 def_base = pr->n_eqns;         // definitions occupy [def_base, n_eqns)
  for (u32 i = 0; i < nsub; i++) {
    if (pr->n_syms >= PR_MAX_SYMS) break;
    if (pr->n_eqns >= PR_MAX_EQNS) break;
    u32 lbl = PR_LABEL_BASE + pr->n_syms;
    // Fresh name; skip over any user symbol that already spells sF<k>.
    u32 sfx = i;
    for (;;) {
      char nm[PR_NAME_LEN];
      snprintf(nm, sizeof nm, "sF%u", sfx);
      if (pr_sym_find(pr, nm, strlen(nm)) == 0u) break;
      sfx++;
    }
    snprintf(pr->syms[pr->n_syms].name, PR_NAME_LEN, "sF%u", sfx);
    sfx++;
    u32 nv = pr_tgt_sub_nv[i];
    pr->syms[pr->n_syms].arity = nv;
    pr->weights[lbl]    = 1u;                  // minimal weight
    pr->precedence[lbl] = PR_LABEL_BASE + i;   // distinct, minimal band
    pr->n_syms++;
    Term vars[8];
    for (u32 v = 0; v < nv; v++) vars[v] = term_new_fvr(v);
    Term fresh = term_new_ctr(lbl, (nv > 0u) ? vars : NULL, nv);
    pr->eq_l[pr->n_eqns] = fresh;   // fresh(vars) = subterm
    // fold: born inter-reduced (fresh(vars) = folded body, inner named
    // subterms replaced by their own fresh symbols); else the raw deep
    // subterm (existing --tgt=1/2/3 byte-identical).
    pr->eq_r[pr->n_eqns] =
        fold ? pr_tgt_fold_term(pr, pr_tgt_subs[i], 1, i) : pr_tgt_subs[i];
    // Goal-cone definitions seed the spb=goal derivation bit.
    pr->eq_gd[pr->n_eqns] = pr_tgt_sub_goal[i];
    pr->eq_def[pr->n_eqns] = lbl;
    pr->n_eqns++;
  }
  pr->n_fresh_syms = pr->n_syms - pr->fresh_sym_base;
  if (fold) {
    // Fold the goal-derived units in place (Vampire apply() `u = nc`,
    // .cpp:250): the deep goal collapses onto the top-level fresh names
    // (e.g. sF6 != sF11) instead of waiting on intake interreduction --
    // which stalls, since a partially-folded goal no longer matches the
    // deep definition rules.  Conjecture-role equations (marked in the
    // collect pass, below the definition block) fold too.
    u32 lim = pr->n_fresh_syms;
    u32 ngf = (pr->n_goals > 0u) ? pr->n_goals : 0u;
    for (u32 g = 0; g < ngf; g++) {
      pr->goals_l[g] = pr_tgt_fold_term(pr, pr->goals_l[g], 0, lim);
      pr->goals_r[g] = pr_tgt_fold_term(pr, pr->goals_r[g], 0, lim);
    }
    if (pr->n_goals > 0u) {
      pr->goal_l = pr->goals_l[0];
      pr->goal_r = pr->goals_r[0];
    } else {
      pr->goal_l = pr_tgt_fold_term(pr, pr->goal_l, 0, lim);
      pr->goal_r = pr_tgt_fold_term(pr, pr->goal_r, 0, lim);
    }
    for (u32 e = 0; e < def_base; e++)
      if (pr->eq_gd[e]) {
        pr->eq_l[e] = pr_tgt_fold_term(pr, pr->eq_l[e], 0, lim);
        pr->eq_r[e] = pr_tgt_fold_term(pr, pr->eq_r[e], 0, lim);
      }
  }
#ifndef THVM_TPTP_EMBEDDED
  if (getenv("THVM_ATP_TGT_DEBUG") != NULL) {
    fprintf(stderr, "[tgt] %u definitions introduced (%s%s%s)\n",
            nsub, ground_only ? "ground" : "full",
            all_eqns ? ", all axioms" : "", fold ? ", folded" : "");
    fprintf(stderr, "[tgt] goal after transform: ");
    pr_print_term(stderr, pr, pr->goal_l);
    fprintf(stderr, " = ");
    pr_print_term(stderr, pr, pr->goal_r);
    fputc('\n', stderr);
    // One line per definition: name, label, arity, body (name(...) form)
    // -- feeds the oracle-proof lemma aligner.
    for (u32 i = 0; i < pr->n_fresh_syms; i++) {
      u32 si = pr->fresh_sym_base + i;
      fprintf(stderr, "[tgt] def %s/%u label=%u gd=%u body=",
              pr->syms[si].name, pr->syms[si].arity, PR_LABEL_BASE + si,
              pr->eq_gd[pr->n_eqns - pr->n_fresh_syms + i]);
      pr_print_term(stderr, pr, pr->eq_r[pr->n_eqns - pr->n_fresh_syms + i]);
      fputc('\n', stderr);
    }
  }
#endif
}

static void pr_tgt_transform(PrProblem *pr, int ground_only, int all_eqns,
                             int fold) {
  pr_tgt_transform_ex(pr, ground_only, all_eqns, fold, NULL);
}

// --- Twee --distributivity-heuristic port ------------------------------
//
// Twee's flag (SequentialMain.hs:159-162) is an intake-time DEFINITIONAL
// EXTENSION, not a CP-scoring adjustment: addDistributivityHeuristic
// (SequentialMain.hs:688-728) scans every positive unit equation for the
// two distributivity shapes (checkDistributivity, :705-721; either
// orientation, variable leaves only, at most one hit per axiom)
//
//   A:  f(x, g(y,z)) = g(f(x,y), f(x,z))
//   B:  f(g(x,y), z) = g(f(x,z), f(y,z))
//
// and for each hit adds ONE fresh 3-ary definition
//
//   f_g(X,Y,Z) = g(f(X,Y), Z)
//
// as a plain axiom (kind Definition, eliminated again from the presented
// proof).  KBO orients it g(f(X,Y),Z) -> f_g(X,Y,Z) (the fresh symbol
// weighs less than g+f over the same variable multiset), so every
// derived equation containing a distributed pattern is COMPRESSED by
// plain normalization -- that is the entire size-penalty relief; twee's
// CP score function (Twee/CP.hs:239) is untouched by the flag.
// Divergences from twee: the fresh symbol joins the pr layer's minimal
// fresh precedence band (pr_flatten_goal discipline) instead of twee's
// occurrence-count rank (orientation is weight-decided either way), and
// name clashes freshen with a numeric suffix instead of newName's tick.
// Duplicate (f,g) pairs across axioms each add their own definition,
// exactly like twee's per-axiom newName.  Soundness: conservative
// definitional extension (pr_flatten_goal's argument).  Default OFF
// (THVM_ATP_DISTRIB unset) keeps intake byte-identical.
static int pr_distrib_var(Term t, u32 *v) {
  if (term_tag(t) != TAG_FVR) return 0;
  *v = term_ext(t);
  return 1;
}
static int pr_distrib_bin(Term t, u32 *f, Term *a0, Term *a1) {
  if (term_tag(t) != TAG_CTR || term_ctr_n(t) != 2u) return 0;
  *f = term_ext(t);
  *a0 = term_ctr_at(t, 0);
  *a1 = term_ctr_at(t, 1);
  return 1;
}
// twee checkDistributivity, one orientation; writes the (f, g) pair.
static int pr_distrib_check(Term t, Term u, u32 *f_out, u32 *g_out) {
  u32 f1, g1, g2, f2, f3, p0v, p1v, q0v, q1v, tv, gav, gbv;
  Term ta, tb, u0, u1, p0, p1, q0, q1, ga, gb;
  if (!pr_distrib_bin(t, &f1, &ta, &tb)) return 0;
  if (!pr_distrib_bin(u, &g2, &u0, &u1)) return 0;
  if (!pr_distrib_bin(u0, &f2, &p0, &p1)) return 0;
  if (!pr_distrib_bin(u1, &f3, &q0, &q1)) return 0;
  if (f1 != f2 || f2 != f3) return 0;
  if (!pr_distrib_var(p0, &p0v) || !pr_distrib_var(p1, &p1v)) return 0;
  if (!pr_distrib_var(q0, &q0v) || !pr_distrib_var(q1, &q1v)) return 0;
  // pattern A: t = f(x, g(y,z)), u = g(f(x,y), f(x,z))
  if (pr_distrib_var(ta, &tv) && pr_distrib_bin(tb, &g1, &ga, &gb) &&
      g1 == g2 && pr_distrib_var(ga, &gav) && pr_distrib_var(gb, &gbv) &&
      tv == p0v && p0v == q0v && gav == p1v && gbv == q1v) {
    *f_out = f1;
    *g_out = g1;
    return 1;
  }
  // pattern B: t = f(g(x,y), z), u = g(f(x,z), f(y,z))
  if (pr_distrib_bin(ta, &g1, &ga, &gb) && pr_distrib_var(tb, &tv) &&
      g1 == g2 && pr_distrib_var(ga, &gav) && pr_distrib_var(gb, &gbv) &&
      gav == p0v && gbv == q0v && tv == p1v && p1v == q1v) {
    *f_out = f1;
    *g_out = g1;
    return 1;
  }
  return 0;
}
#define PR_DISTRIB_MAX_DEFS 32u
static void pr_distrib_transform(PrProblem *pr) {
  u32 n_ax = pr->n_eqns;         // snapshot: added defs are not rescanned
  u32 hit_f[PR_DISTRIB_MAX_DEFS], hit_g[PR_DISTRIB_MAX_DEFS];
  u32 nhit = 0u;
  for (u32 i = 0; i < n_ax && nhit < PR_DISTRIB_MAX_DEFS; i++) {
    u32 f, g;
    if (pr_distrib_check(pr->eq_l[i], pr->eq_r[i], &f, &g) ||
        pr_distrib_check(pr->eq_r[i], pr->eq_l[i], &f, &g)) {
      hit_f[nhit] = f;
      hit_g[nhit] = g;
      nhit++;
    }
  }
  if (nhit == 0u) {
    if (getenv("THVM_ATP_DISTRIB_DEBUG") != NULL)
      fprintf(stderr, "[distrib] 0 definitions introduced\n");
    return;
  }
  // Minimal-band precedence for the fresh names -- same discipline as
  // pr_tgt_transform; when tgt/flatten already opened a fresh band the
  // new labels extend it (labels stay contiguous from fresh_sym_base).
  u32 ncap = PR_MAX_SYMS + PR_LABEL_BASE;
  for (u32 l = PR_LABEL_BASE; l < ncap; l++)
    if (pr->precedence[l] >= PR_LABEL_BASE) pr->precedence[l] += nhit;
  if (pr->n_fresh_syms == 0u) pr->fresh_sym_base = pr->n_syms;
  u32 added = 0u;
  for (u32 i = 0; i < nhit; i++) {
    if (pr->n_syms >= PR_MAX_SYMS) break;
    if (pr->n_eqns >= PR_MAX_EQNS) break;
    u32 lbl = PR_LABEL_BASE + pr->n_syms;
    // twee names the definition `base f ++ "_" ++ base g` and lets
    // newName freshen clashes; mirror with a numeric suffix.
    char nm[PR_NAME_LEN];
    const char *fname = pr->syms[hit_f[i] - PR_LABEL_BASE].name;
    const char *gname = pr->syms[hit_g[i] - PR_LABEL_BASE].name;
    snprintf(nm, sizeof nm, "%s_%s", fname, gname);
    for (u32 sfx = 2u; pr_sym_find(pr, nm, strlen(nm)) != 0u; sfx++)
      snprintf(nm, sizeof nm, "%s_%s%u", fname, gname, sfx);
    snprintf(pr->syms[pr->n_syms].name, PR_NAME_LEN, "%s", nm);
    pr->syms[pr->n_syms].arity = 3u;
    pr->weights[lbl]    = 1u;                  // minimal weight
    pr->precedence[lbl] = PR_LABEL_BASE + i;   // distinct, minimal band
    pr->n_syms++;
    Term x = term_new_fvr(0), y = term_new_fvr(1), z = term_new_fvr(2);
    Term fxy_args[2] = {x, y};
    Term fxy = term_new_ctr(hit_f[i], fxy_args, 2);
    Term rhs_args[2] = {fxy, z};
    Term dvars[3] = {x, y, z};
    pr->eq_l[pr->n_eqns] = term_new_ctr(lbl, dvars, 3);
    pr->eq_r[pr->n_eqns] = term_new_ctr(hit_g[i], rhs_args, 2);
    pr->eq_def[pr->n_eqns] = lbl;
    pr->n_eqns++;
    pr->n_fresh_syms++;
    added++;
    if (getenv("THVM_ATP_DISTRIB_DEBUG") != NULL)
      fprintf(stderr, "[distrib] def %s(X,Y,Z) = %s(%s(X,Y),Z)\n",
              nm, gname, fname);
  }
  if (getenv("THVM_ATP_DISTRIB_DEBUG") != NULL)
    fprintf(stderr, "[distrib] %u definitions introduced\n", added);
}

// The otter lanes' exit-fast gate (--otter-exit): the lane's lever is LPO
// orienting a distributivity law as EXPANSION (the goal operator above the
// one it distributes over, via --spb-prec), which turns the ring's defined
// operators into folds and linearizes the alternative laws.  Without such
// an axiom under the final precedence the slot goes back to the schedule.
#ifndef THVM_TPTP_EMBEDDED
#define PR_GATE_OTTER "otter slice: no distributivity law orients as expansion"

static int pr_otter_expands(const PrProblem *prp) {
  for (u32 e = 0; e < prp->n_eqns; e++) {
    u32 f = 0, g = 0;
    if ((pr_distrib_shape(prp->eq_l[e], prp->eq_r[e], &f, &g) ||
         pr_distrib_shape(prp->eq_r[e], prp->eq_l[e], &f, &g)) &&
        prp->precedence[f] > prp->precedence[g]) {
      return 1;
    }
  }
  return 0;
}
#endif

// The symbol precedence --sym-prec / --spb-prec derive for the loaded
// problem (symprec, spbp: THVM_ATP_SYM_PREC, THVM_ATP_SPB_PREC; NULL when
// unset), written into prp->precedence (and prp->weights for
// weighted-frequency).  A no-op when neither knob applies.  The bench main
// and the static gate replica (the otter lanes' exit-fast gate) both
// derive it here.
static void pr_sym_prec(PrProblem *prp, const char *symprec,
                        const char *spbp) {
  // Vampire symbol-precedence knob on the REAL completion path
  // (THVM_ATP_SYM_PREC), opt-in.  RESURRECTS what only ever ran under
  // the never-CLI-set ATP_BENCH_AUTO_WEIGHTS gate in main: recompute the
  // KBO ordering from an occurrence census of the loaded problem
  // (axioms + goal, post tgt/tgt-fold), REPLACING the .pr's declared
  // ORDERING chain.  On unit equalities the simplification ordering is
  // what decides which superpositions fire (Vampire's `sp=` lever), so
  // this is the discrimination the .pr's uniform weight-1 + arity-ladder
  // precedence cannot express.  Unset = byte-identical .pr ordering, so
  // the wm/twee competition lanes never move.  Gated off when the -auto
  // matrix path owns SYM_PREC (ATP_BENCH_AUTO_WEIGHTS) so the two never
  // interact.
  //   frequency          = Vampire `sp=frequency`  (rarest sym highest)
  //   reverse-frequency  = Vampire `sp=reverse_frequency` (common highest)
  //   weighted-frequency = sp=frequency precedence + the KBO FREQUENCY
  //                        weight scheme (weight = occurrence count,
  //                        Kernel/KBO.cpp), so orientation follows symbol
  //                        frequency, not just the precedence tie-break.
  {
    if (symprec != NULL && symprec[0] != '\0'
        && getenv("ATP_BENCH_AUTO_WEIGHTS") == NULL) {
      u32 cap = prp->n_syms + PR_LABEL_BASE;
      if (strcmp(symprec, "reverse-frequency") == 0) {
        atp_frequency_precedence_g(prp->eq_l, prp->eq_r, prp->n_eqns,
            prp->goal_l, prp->goal_r, cap, prp->precedence, /*common_high=*/1);
      } else if (strcmp(symprec, "weighted-frequency") == 0) {
        atp_frequency_precedence_g(prp->eq_l, prp->eq_r, prp->n_eqns,
            prp->goal_l, prp->goal_r, cap, prp->precedence, /*common_high=*/0);
        atp_frequency_weights_g(prp->eq_l, prp->eq_r, prp->n_eqns,
            prp->goal_l, prp->goal_r, cap, prp->weights);
      } else if (strcmp(symprec, "frequency") == 0) {
        atp_frequency_precedence_g(prp->eq_l, prp->eq_r, prp->n_eqns,
            prp->goal_l, prp->goal_r, cap, prp->precedence, /*common_high=*/0);
      }
      if (getenv("THVM_ATP_DEBUG_SYMPREC") != NULL) {
        fprintf(stderr, "SYM-PREC[%s] label: prec / weight\n", symprec);
        for (u32 l = PR_LABEL_BASE; l < cap; l++) {
          fprintf(stderr, "  %-22s %u / %u\n",
                  prp->syms[l - PR_LABEL_BASE].name,
                  prp->precedence[l], prp->weights[l]);
        }
      }
    }
  }
  // Vampire symbol precedence port (Kernel/Ordering.cpp
  // sortAuxBySymbolPrecedence): --sym-prec=arity|reverse-arity|
  // unary-first|const-max|const-min|const-frequency|unary-frequency|
  // occurrence ranks the signature with Vampire's comparator chain,
  // and --spb-prec (THVM_ATP_SPB_PREC, Vampire spb=goal) wraps any
  // scheme -- including frequency / reverse-frequency, and Vampire's
  // default sp=frequency when --sym-prec is unset -- in the goal band:
  // every goal-occurring symbol outranks every other.  Distinct from
  // --spb-goal, which scales CP WEIGHTS by conjecture ancestry.  The
  // RNG Moufang lever under --ord=lpo: multiply above the additive
  // theory orients distributivity as expansion and the associator /
  // commutator definitions as folds (Vampire's RNG027-5 winner
  // lrs+10_2_to=lpo:sp=const_frequency:spb=goal:... ranks
  // additive_identity < add < additive_inverse < associator <
  // commutator < cx < cz < cy < multiply).  The existing
  // frequency / reverse-frequency / weighted-frequency paths above
  // stay byte-identical when --spb-prec is unset.
  {
    const char *spn = symprec;
    int boost = (spbp != NULL && spbp[0] != '\0' && spbp[0] != '0');
    int scheme = atp_vampire_sp_scheme(spn);
    if (boost && scheme < 0) {
      scheme = ATP_VSP_FREQUENCY;   // sp default, weighted too
    }
    int legacy = (spn != NULL && (strcmp(spn, "frequency") == 0 ||
                                  strcmp(spn, "reverse-frequency") == 0));
    if (scheme >= 0 && (boost || !legacy)
        && getenv("ATP_BENCH_AUTO_WEIGHTS") == NULL) {
      u32 cap2 = prp->n_syms + PR_LABEL_BASE;
      u32 *ar = (u32 *)calloc((size_t)cap2, sizeof(u32));
      if (ar != NULL) {
        for (u32 l = PR_LABEL_BASE; l < cap2; l++) {
          ar[l] = prp->syms[l - PR_LABEL_BASE].arity;
        }
        atp_vampire_precedence_g(prp->eq_l, prp->eq_r, prp->n_eqns,
                                 prp->goal_l, prp->goal_r, PR_LABEL_BASE,
                                 cap2, ar, scheme, boost, prp->precedence);
        free(ar);
      }
      if (getenv("THVM_ATP_DEBUG_SYMPREC") != NULL) {
        fprintf(stderr, "VAMPIRE-SP[%s%s] label: prec\n",
                spn != NULL ? spn : "frequency", boost ? "+spb=goal" : "");
        for (u32 l = PR_LABEL_BASE; l < cap2; l++) {
          fprintf(stderr, "  %-22s %u\n",
                  prp->syms[l - PR_LABEL_BASE].name, prp->precedence[l]);
        }
      }
    }
  }
}

enum { PR_KMZ_OFF, PR_KMZ_UNARY, PR_KMZ_NONCONSTANT };

static void pr_kbo_max_zero(PrProblem *prp, int mode) {
  if (mode == PR_KMZ_OFF || prp->n_syms == 0u) {
    return;
  }
  u32 max_l = PR_LABEL_BASE;
  for (u32 k = PR_LABEL_BASE + 1u; k < prp->n_syms + PR_LABEL_BASE; k++) {
    if (prp->precedence[k] > prp->precedence[max_l]) {
      max_l = k;
    }
  }
  u32 arity = prp->syms[max_l - PR_LABEL_BASE].arity;
  if (arity == 1u || (mode == PR_KMZ_NONCONSTANT && arity > 1u)) {
    prp->weights[max_l] = 0u;
    if (getenv("THVM_ATP_DEBUG_SYMPREC") != NULL) {
      fprintf(stderr, "KBO max-zero: %s/%u at weight 0\n",
              prp->syms[max_l - PR_LABEL_BASE].name, arity);
    }
  }
}

// KBO symbol weights from a Vampire kbo_weight_scheme (Kernel/KBO.cpp weightsFromOpts):
// const | precedence | inv-precedence | arity | inv-arity | arity-sq | inv-arity-sq |
// frequency | inv-frequency.  It runs after pr_sym_prec, since the precedence schemes read
// the precedence. Vampire's kbo_max_zero permits a zero weight for the
// maximal nonconstant symbol (Kernel/KBO.cpp:614-636). A zero-weight
// symbol of arity two or more still contributes leaves of positive weight.
// The existing unary mode keeps its restriction for the scheduled lane.
static void pr_kws(PrProblem *prp, const char *kws, int kmz) {
  u32 cap = prp->n_syms + PR_LABEL_BASE;
  if (kws == NULL || kws[0] == '\0' || cap <= PR_LABEL_BASE) {
    return;
  }
  const Term *l = prp->eq_l, *r = prp->eq_r;
  u32 n = prp->n_eqns;
  Term gl = prp->goal_l, gr = prp->goal_r;
  if (strcmp(kws, "const") == 0) {
    for (u32 k = PR_LABEL_BASE; k < cap; k++) {
      prp->weights[k] = 1u;
    }
  } else if (strcmp(kws, "precedence") == 0) {
    atp_precedence_weights_g(l, r, n, gl, gr, cap, prp->precedence, prp->weights, 0);
  } else if (strcmp(kws, "inv-precedence") == 0) {
    atp_precedence_weights_g(l, r, n, gl, gr, cap, prp->precedence, prp->weights, 1);
  } else if (strcmp(kws, "arity") == 0) {
    atp_arity_weights_g(l, r, n, gl, gr, cap, prp->weights, 0);
  } else if (strcmp(kws, "inv-arity") == 0) {
    atp_arity_weights_g(l, r, n, gl, gr, cap, prp->weights, 1);
  } else if (strcmp(kws, "arity-sq") == 0) {
    atp_arity_weights_g(l, r, n, gl, gr, cap, prp->weights, 2);
  } else if (strcmp(kws, "inv-arity-sq") == 0) {
    atp_arity_weights_g(l, r, n, gl, gr, cap, prp->weights, 3);
  } else if (strcmp(kws, "frequency") == 0) {
    atp_frequency_weights_g(l, r, n, gl, gr, cap, prp->weights);
  } else if (strcmp(kws, "inv-frequency") == 0) {
    atp_inv_frequency_weights_g(l, r, n, gl, gr, cap, prp->weights);
  }
  pr_kbo_max_zero(prp, kmz);
  if (getenv("THVM_ATP_DEBUG_SYMPREC") != NULL) {
    fprintf(stderr, "KWS[%s%s] label: prec / weight\n", kws, kmz ? "+kmz" : "");
    for (u32 k = PR_LABEL_BASE; k < cap; k++) {
      fprintf(stderr, "  %-22s %u / %u\n", prp->syms[k - PR_LABEL_BASE].name,
              prp->precedence[k], prp->weights[k]);
    }
  }
}
