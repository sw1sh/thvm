enum { PC_THF_EXPAND_NODES = 4096 };

// Each original predicate equation has one fully applied use. Its name
// must be cited in the same order as the substitutions.
typedef struct {
  ThOriginal *defs[TH_ORIGINAL_MAX_RECORDS];
  u8          order[TH_ORIGINAL_MAX_RECORDS];
  int         count;
  int         used;
  int         remaining;
} PcThfExpansion;

static int pc_thf_definition_body(const ThTm *t, int depth, int *remaining) {
  if (t == NULL) {
    return 1;
  }
  if (depth >= PC_THF_BIND_DEPTH || (*remaining)-- <= 0 || t->k == THK_LAM) {
    return 0;
  }
  return pc_thf_definition_body(t->a, depth + 1, remaining) &&
         pc_thf_definition_body(t->b, depth + 1, remaining);
}

static ThTm *pc_thf_expand(PcThfExpansion *ctx, ThTm *t, int depth) {
  if (depth >= PC_THF_BIND_DEPTH || ctx->remaining-- <= 0 || t->k == THK_LAM) {
    return NULL;
  }
  if (t->k == THK_CONST || (t->k == THK_APP && t->a->k == THK_CONST)) {
    const ThConst *head = t->k == THK_CONST ? t->c : t->a->c;
    for (int i = 0; i < ctx->count; i++) {
      const ThOriginal *def = ctx->defs[i];
      if (def->formula->a->c != head) {
        continue;
      }
      if (t->k != THK_APP || ctx->used >= ctx->count || ctx->order[ctx->used] != i) {
        return NULL;
      }
      ctx->used++;
      ThTm *lambda = def->formula->b;
      ThEnv subst = {lambda->v, t->b, NULL};
      return pc_thf_expand(ctx, th_subst(lambda->a, &subst), depth + 1);
    }
  }
  if (t->a == NULL) {
    return t;
  }
  ThTm *a = pc_thf_expand(ctx, t->a, depth + 1);
  ThTm *b = t->b == NULL ? NULL : pc_thf_expand(ctx, t->b, depth + 1);
  if (a == NULL || (t->b != NULL && b == NULL)) {
    return NULL;
  }
  return th_copy(t, a, b);
}

static int pc_thf_unfold_order(PcThfExpansion *ctx, const char *s) {
  if (strlen(s) > TH_ORIGINAL_MAX_BYTES) {
    return 0;
  }
  PcGt *info = pc_gt_parse(&s, 0);
  int matched = 0;
  if (info != NULL && *pc_gt_ws(s) == '\0' && !info->lossy && info->is_list && info->nkid == 1) {
    const PcGt *unfold = info->kid[0];
    if (!unfold->lossy && !unfold->is_list && unfold->nkid == 1 &&
        strcmp(unfold->functor, "definition_unfolding") == 0) {
      const PcGt *names = unfold->kid[0];
      if (!names->lossy && names->is_list && names->nkid == ctx->count) {
        u8 cited[TH_ORIGINAL_MAX_RECORDS] = {0};
        for (int i = 0; i < ctx->count; i++) {
          for (int j = 0; j < ctx->count; j++) {
            if (!cited[j] && pc_gt_thf_atom(names->kid[i], ctx->defs[j]->tag)) {
              cited[j] = 1u;
              ctx->order[i] = (u8)j;
              matched++;
              break;
            }
          }
        }
      }
    }
  }
  pc_gt_free(info);
  return matched == ctx->count;
}

static int pc_thf_unfold(ThOriginalIndex *index) {
  PcThfExpansion ctx = {.remaining = PC_THF_EXPAND_NODES};
  int definition_nodes = PC_THF_EXPAND_NODES;
  ThOriginal *goal = NULL;
  int axioms = 0;
  for (int i = 0; i < index->count; i++) {
    ThOriginal *r = &index->records[i];
    if (strcmp(r->role, "definition") == 0) {
      const ThTm *eq = r->formula;
      if (eq == NULL || eq->k != THK_EQ || eq->a->k != THK_CONST || eq->b->k != THK_LAM ||
          eq->a->ty != eq->b->ty || eq->b->v->ty->fun || eq->b->v->ty == g_th_o ||
          eq->b->a->ty != g_th_o || !pc_thf_definition_body(eq->b->a, 0, &definition_nodes)) {
        return 0;
      }
      for (int j = 0; j < ctx.count; j++) {
        if (ctx.defs[j]->formula->a->c == eq->a->c) {
          return 0;
        }
      }
      ctx.defs[ctx.count++] = r;
    } else if (strcmp(r->role, "conjecture") == 0) {
      goal = r;
    } else if (r->formula != NULL) {
      axioms++;
    }
  }
  const PcStep *leaf = NULL;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->role == PC_ROLE_CONJ && step->rule == R_INPUT && ctx.count > 0) {
      if (leaf != NULL || !step->exact_fof_file || step->thf_info == NULL ||
          goal == NULL || strcmp(step->src_name, goal->tag) != 0) {
        return 0;
      }
      leaf = step;
    } else if (step->thf_info != NULL) {
      return 0;
    }
  }
  if (ctx.count == 0) {
    return 1;
  }
  if (leaf == NULL || axioms || goal == NULL || !pc_thf_unfold_order(&ctx, leaf->thf_info)) {
    return 0;
  }
  ThTm *expanded = pc_thf_expand(&ctx, goal->formula, 0);
  if (expanded == NULL || ctx.used != ctx.count) {
    return 0;
  }
  goal->formula = expanded;
  for (int i = 0; i < ctx.count; i++) {
    ctx.defs[i]->formula = NULL;
  }
  pc_thf_trace("PCDBG THF unfolded %d definitions into %s\n", ctx.used, goal->tag);
  return 1;
}
