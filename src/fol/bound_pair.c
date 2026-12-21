// SubstHelper.hpp:57-103. Each side is above the substitution until
// its first variable. Variables inside the image must stay untouched.
enum { FOL_LEFT = 1u, FOL_RIGHT = 2u, FOL_BOTH = FOL_LEFT | FOL_RIGHT };

fn Term fol_binding(const FolSubst *subst, Term t) {
  u32 id = term_ext(t);
  return id < FOL_MAX_VAR && subst->bindings[id] ? subst->bindings[id] : t;
}

fn u8 fol_bound_pair(const FolSubst *subst, Term *s, Term *t, u8 pending) {
  if ((pending & FOL_LEFT) && term_tag(*s) == TAG_FVR) {
    *s = fol_binding(subst, *s);
    pending &= ~FOL_LEFT;
  }
  if ((pending & FOL_RIGHT) && term_tag(*t) == TAG_FVR) {
    *t = fol_binding(subst, *t);
    pending &= ~FOL_RIGHT;
  }
  return pending;
}
