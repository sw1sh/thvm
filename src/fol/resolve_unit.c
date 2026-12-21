// Kernel/RobSubstitution.hpp:218-251,296 memoizes dereferenced compound
// terms for a single substitution. A completed subtree has already given
// all its free variables their permanent numbers in the result clause.
enum { FOL_URR_BITS = 9u, FOL_URR_MEMO = 1u << FOL_URR_BITS };

typedef struct {
  struct { Term key, value; } memo[FOL_URR_MEMO];
  u64 valid[FOL_URR_MEMO / 64u];
  u32 names[2u * FOL_MAX_VAR];
  u32 next, tick;
  u64 capacity;
} FolUrrMap;

fn u32 fol_urr_slot(Term t) {
  return (u32)((term_val(t) * 11400714819323198485ull) >> (64u - FOL_URR_BITS));
}

static u8 fol_urr_term(FolUrrMap *m, Term *out, Term t, const Term *bind) {
  RewriteNodeFrame  frames[REWRITE_WALK_INL];
  Term              values[REWRITE_WALK_INL];
  RewriteNodeFrame *stack = frames;
  Term             *vals  = values;
  u32 sp = 0u, nv = 0u, cap = REWRITE_WALK_INL, cv = REWRITE_WALK_INL;
  u8 ok = 0u;
  for (;;) {
    if ((++m->tick & 8191u) == 0u && cnf_wall_fired()) {
      break;
    }
    if (bind) {
      t = unify_walk(t, bind, 2u * FOL_MAX_VAR);
    }
    Term v = t;
    u8 leaf = 1u;
    if (term_tag(t) == TAG_FVR) {
      u32 id = term_ext(t);
      if (id >= (bind ? 2u * FOL_MAX_VAR : FOL_MAX_VAR)) {
        fol_lost(FOL_LOST_VARS);
        break;
      }
      if (!bind) {
        v = term_new_fvr(id + FOL_MAX_VAR);
      } else {
        if (m->names[id] == ~0u) {
          m->names[id] = m->next++;
        }
        v = term_new_fvr(m->names[id]);
      }
    } else if (term_tag(t) == TAG_CTR) {
      u32 h = fol_urr_slot(t);
      if ((m->valid[h >> 6u] & (1ull << (h & 63u))) && m->memo[h].key == t) {
        v = m->memo[h].value;
      } else {
        u32 n = term_ctr_n(t);
        if (n) {
          if (sp == cap) {
            stack = term_stack_grow(stack, frames, &cap, sizeof *stack);
          }
          stack[sp++] = (RewriteNodeFrame){t, term_val(t), 0u, n};
          leaf = 0u;
        }
      }
    }
    if (leaf) {
      if (nv == cv) {
        vals = term_stack_grow(vals, values, &cv, sizeof *vals);
      }
      vals[nv++] = v;
    }
    while (sp && stack[sp - 1u].i == stack[sp - 1u].n) {
      RewriteNodeFrame *f = &stack[--sp];
      if (HEAP_NEXT + 1u + f->n > m->capacity) {
        goto done;
      }
      nv -= f->n;
      Term result = rewrite_node_rebuild(f, vals + nv);
      vals[nv++] = result;
      u32 h = fol_urr_slot(f->t);
      m->memo[h].key   = f->t;
      m->memo[h].value = result;
      m->valid[h >> 6u] |= 1ull << (h & 63u);
    }
    if (!sp) {
      *out = vals[0];
      ok = 1u;
      break;
    }
    RewriteNodeFrame *f = &stack[sp - 1u];
    t = heap_read(f->base + 1u + f->i++);
  }
done:
  term_stack_release(stack, frames);
  term_stack_release(vals, values);
  return ok;
}

static FolClause *fol_resolve_unit(CnfState *s, const FolClause *base, u32 li,
                                   const FolClause *unit, u32 uid) {
  if (base->lits[li].sign == unit->lits[0].sign) {
    return NULL;
  }
  FolUrrMap map;
  map.capacity = gc_enabled() ? gc_from_end() : thvm_heap_cells();
  map.tick = 0u;
  Term rhs = unit->lits[0].atom;
  // No collection or reference to temporary renamed cells can escape a failed pivot.
  u64 mark = HEAP_NEXT;
  if (uid >= s->n || s->clauses[uid] != unit || s->cnvars[uid] != 0u) {
    memset(map.valid, 0, sizeof map.valid);
    if (!fol_urr_term(&map, &rhs, rhs, NULL)) {
      HEAP_NEXT = mark;
      s->status = ATP_ABORTED;
      return NULL;
    }
  }
  // The canonical base can fill all FOL_MAX_VAR slots. Keep the unit disjoint.
  Term subst[2u * FOL_MAX_VAR] = {0};
  if (!thvm_unify_n(base->lits[li].atom, rhs, subst, 2u * FOL_MAX_VAR)) {
    HEAP_NEXT = mark;
    return NULL;
  }
  FolClause *out = fol_clause_new(base->n_lits - 1u);
  if (!out) {
    HEAP_NEXT = mark;
    return NULL;
  }
  memset(map.valid, 0, sizeof map.valid);
  memset(map.names, 0xff, sizeof map.names);
  map.next = 0u;
  for (u32 k = 0u, j = 0u; k < base->n_lits; k++) {
    if (k == li) {
      continue;
    }
    FolLit lit = base->lits[k];
    if (!fol_urr_term(&map, &lit.atom, lit.atom, subst)) {
      HEAP_NEXT = mark;
      s->status = ATP_ABORTED;
      fol_clause_free(out);
      return NULL;
    }
    if (map.next > FOL_MAX_VAR) {
      HEAP_NEXT = mark;
      fol_lost(FOL_LOST_VARS);
      fol_clause_free(out);
      return NULL;
    }
    out->lits[j++] = lit;
  }
  return out;
}
