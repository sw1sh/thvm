// A fresh P : $int > $o names X != t. Check t with no variables or
// pending declarations in scope before making the predicate visible.
static int pc_tff_ins_definition(PcTffCheck *check, const PcTffRecord *record, int index) {
  const PcGt *src = record->source;
  I10Form *form = record->formula;
  if (!record->definition || !pc_tff_gt(src, "introduced", 2) ||
      !pc_gt_single_definition(src, 0) || form->kind != I10F_ALL || form->vs.n != 1) {
    return 0;
  }
  I10Name *x = form->vs.v[0];
  I10Form *body = form->k[0];
  if (x->sort == NULL || strcmp(x->sort, "$int") != 0 ||
      body->kind != I10F_EQUIV || body->n != 2 ||
      body->k[0]->kind != I10F_LIT || body->k[1]->kind != I10F_LIT) {
    return 0;
  }
  I10Lit *head = body->k[0]->lit, *neq = body->k[1]->lit;
  I10Term *pred = head->a->l;
  if (head->neg || head->a->eq || pred->var != NULL || pred->fool != I10X_PLAIN ||
      pred->fun == NULL || pred->nargs != 1 || pred->args[0]->var != x ||
      !neq->neg || !neq->a->eq || neq->a->l->var != x || check->allow_pending ||
      !pc_tff_sorted(check, neq->a->r, "$int", NULL, 0, 0)) {
    return 0;
  }
  const char *name = pred->fun->name->base;
  int id = *i10_sm_slot(&check->pending_ins, name);
  if (!id || pc_tff_type(check, name) != NULL ||
      !pc_tff_gt(src->kid[1]->kid[0]->kid[1]->kid[0], name, 0)) {
    return 0;
  }
  const I10Decl *decl = ((PcTffRecord *)pc_tff_steps.v[id - 1])->decl;
  if (!pc_tff_int_decl(decl) || decl->nargs != 1 || strcmp(decl->res, "$o") != 0) {
    return 0;
  }
  check->proof[index].formula = form;
  *i10_sm_slot(&check->fresh_types, name) = id;
  *i10_sm_slot(&check->ins, name) = index + 1;
  check->introduced_count++;
  return 1;
}

static int pc_tff_ins_inference(PcTffCheck *check, const char *rule, const PcGt *parents,
                                const PcTffClause *out) {
  int intro = strcmp(rule, "inequality_splitting_name_introduction") == 0;
  if ((!intro && strcmp(rule, "inequality_splitting") != 0) ||
      parents->nkid != (intro ? 1 : 2) || out->binder || out->n != 1 ||
      out->lits[0].neg != intro || out->lits[0].atom->eq) {
    return 0;
  }
  I10Term *pred = out->lits[0].atom->l;
  if (pred->nargs != 1) {
    return 0;
  }
  int id = *i10_sm_slot(&check->ins, pred->fun->name->base);
  if (!pc_tff_guard_cited(check, parents->kid[parents->nkid - 1], id)) {
    return 0;
  }
  I10Form *body = check->proof[id - 1].formula->k[0];
  I10Term *t = body->k[1]->lit->a->r;
  I10Term *arg = pred->args[0];
  if (intro) {
    return i10_eq_term(arg, t);
  }
  int unit = pc_tff_parent(check, parents->kid[0]);
  if (unit < 0 || ((PcTffRecord *)pc_tff_steps.v[unit])->role == PC_ROLE_CONJ) {
    return 0;
  }
  const PcTffClause *from = &check->proof[unit];
  if (from->binder || from->n != 1 || !from->lits[0].neg || !from->lits[0].atom->eq) {
    return 0;
  }
  I10Atom *eq = from->lits[0].atom;
  return (i10_eq_term(eq->l, arg) && i10_eq_term(eq->r, t)) ||
         (i10_eq_term(eq->l, t) && i10_eq_term(eq->r, arg));
}
