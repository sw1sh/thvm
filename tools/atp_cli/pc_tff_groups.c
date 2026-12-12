// Some integer certificates keep universal premises while negating the
// goal. The quantifiers are siblings, never in the scope of each other.
enum { PC_TFF_GROUPS = 4, PC_TFF_GROUP_WIDTH = 8, PC_TFF_GROUP_VALUES = 16 };

static int pc_tff_group_source(const PcGt *src) {
  const PcGt *info = src->kid[1];
  return *src->b == 'i' && *src->e == ')' && *src->kid[0]->b != '\'' &&
         info->is_list && !info->lossy && info->nkid && pc_tff_gt(info->kid[0], "status", 1) &&
         *info->kid[0]->b == 's' && *info->kid[0]->kid[0]->b != '\'';
}

static int pc_tff_group_width(const I10Form *body) {
  return body->kind == I10F_AND ? body->n : 1;
}

static I10Form *pc_tff_group_item(I10Form *body, int i) {
  return body->kind == I10F_AND ? body->k[i] : body;
}

// Restrict each premise to a conjunction of clauses with one used
// integer binder. Its instances will be flattened in the same order.
static int pc_tff_group_prefix(I10Form *block, int *width) {
  if (!block || block->kind != I10F_AND || block->n > PC_TFF_GROUPS + PC_TFF_GROUP_WIDTH) {
    return 0;
  }
  int n = 0;
  *width = 0;
  while (n < block->n && block->k[n]->kind == I10F_ALL) {
    I10Form *schema = block->k[n++];
    if (n > PC_TFF_GROUPS || !pc_tff_one_int_binder(schema)) {
      return 0;
    }
    I10Form *body = schema->k[0];
    int count = pc_tff_group_width(body);
    if (!count || count > PC_TFF_GROUP_WIDTH) {
      return 0;
    }
    for (int i = 0; i < count; i++) {
      I10Form *part = pc_tff_group_item(body, i);
      if (part->kind == I10F_LIT) {
        continue;
      }
      if (part->kind != I10F_OR || !part->n || part->n > PC_TFF_GROUP_WIDTH) {
        return 0;
      }
      for (int j = 0; j < part->n; j++) {
        if (part->k[j]->kind != I10F_LIT) {
          return 0;
        }
      }
    }
    I10VSet vars = i10_free(body);
    if (vars.n != 1 || vars.v[0] != schema->vs.v[0]) {
      return 0;
    }
    *width += count;
  }
  return n < block->n && block->n - n <= PC_TFF_GROUP_WIDTH ? n : 0;
}

static int pc_tff_group_candidate(const I10Form *before) {
  if (before->kind != I10F_NOT || before->k[0]->kind != I10F_OR || before->k[0]->n < 2) {
    return 0;
  }
  const I10Form *first = before->k[0]->k[0];
  if (first->kind != I10F_NOT) {
    return 0;
  }
  const I10Form *premise = first->k[0];
  return pc_tff_one_int_binder(premise) || (premise->kind == I10F_AND && premise->n &&
                                            pc_tff_one_int_binder(premise->k[0]));
}

static I10Form *pc_tff_group_skolem(PcTffCheck *check, const PcGt *info, I10Form *before) {
  int work = PC_TFF_NNF_WORK, width;
  I10Form *block = pc_tff_nnf_tree(before, 0, &work);
  int n = pc_tff_group_prefix(block, &width);
  if (!n) {
    return NULL;
  }
  if (pc_tff_status(info, "thm") && info->nkid == 1) {
    for (int i = n; i < block->n; i++) {
      if (block->k[i]->kind != I10F_LIT || i10_free(block->k[i]).n) {
        return NULL;
      }
    }
    return block;
  }
  // Delegate the sole negative universal to the normal fresh-symbol
  // checker. No witness is allowed to depend on a premise's binder.
  I10Form *tail = block->k[n];
  if (block->n != n + 1 || tail->kind != I10F_NOT || !pc_tff_one_int_binder(tail->k[0]) ||
      tail->k[0]->k[0]->kind != I10F_LIT || !pc_tff_status(info, "esa") || info->nkid != 3 ||
      !pc_tff_gt(info->kid[1], "new_symbols", 2) || *info->kid[1]->b != 'n' ||
      *info->kid[1]->kid[0]->b != 's' ||
      !pc_tff_gt(info->kid[2], "bind", 2) || *info->kid[2]->b != 'b' ||
      !pc_tff_gt(info->kid[2]->kid[1], NULL, 0) || *info->kid[2]->kid[1]->b == '\'') {
    return NULL;
  }
  block->k[n] = pc_tff_skolemize(check, info, tail);
  return block->k[n] ? block : NULL;
}

static int pc_tff_group_match(const I10Form *pattern, const I10Form *actual, I10Subst *subst) {
  if (pattern->kind != actual->kind || pattern->n != actual->n) {
    return 0;
  }
  if (pattern->kind == I10F_LIT) {
    I10Atom *a = pattern->lit->a, *b = actual->lit->a;
    return pattern->lit->neg == actual->lit->neg && a->eq == b->eq &&
           pc_tff_match_pattern(a->l, b->l, subst) &&
           (!a->eq || pc_tff_match_pattern(a->r, b->r, subst));
  }
  for (int i = 0; i < pattern->n; i++) {
    if (!pc_tff_group_match(pattern->k[i], actual->k[i], subst)) {
      return 0;
    }
  }
  return 1;
}

static int pc_tff_group_instances(PcTffCheck *check, I10Form *before, const I10Form *after) {
  int width;
  int n = pc_tff_group_prefix(before, &width);
  if (!n || !after || after->kind != I10F_AND || after->n > PC_TFF_MAX_LITS) {
    return 0;
  }
  int tail = before->n - n;
  int count = (after->n - tail) / width;
  if (count < 1 || count > PC_TFF_GROUP_VALUES || count * width + tail != after->n) {
    return 0;
  }
  I10Term *values[PC_TFF_GROUP_VALUES] = {0};
  int pos = 0;
  for (int j = 0; j < n; j++) {
    I10Form *schema = before->k[j], *body = schema->k[0];
    for (int i = 0; i < count; i++) {
      I10Subst subst = {schema->vs.v, &values[i], 1};
      for (int k = 0; k < pc_tff_group_width(body); k++) {
        if (!pc_tff_group_match(pc_tff_group_item(body, k), after->k[pos++], &subst)) {
          return 0;
        }
      }
      if (!values[i] || !pc_tff_sorted(check, values[i], "$int", NULL, 0, 0)) {
        return 0;
      }
      for (int k = 0; k < i; k++) {
        if (i10_eq_term(values[i], values[k])) {
          return 0;
        }
      }
    }
  }
  for (int i = n; i < before->n; i++) {
    if (before->k[i]->kind != I10F_LIT || !pc_tff_same_formula(before->k[i], after->k[pos++])) {
      return 0;
    }
  }
  return 1;
}
