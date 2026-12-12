typedef struct {
  const char *name;
  const char *text;
  int         role;
  int         definition;
  int         hypothesis;
  int         include_group;
  I10Decl    *decl;
  I10Form    *formula;
  PcGt       *source;
} PcTffRecord;

static I10Vec pc_tff_steps;
static I10Vec pc_tff_inputs;
static int    pc_tff_saved_tff;
static int    pc_tf1_original;

static int pc_tff_descent_proof(void);
static int pc_tff_check(int descent);  // after the exact arithmetic helpers

static void pc_tff_begin(void) {
  pc_tf1_original = 0;
  pc_tff_saved_tff = g_i10_tff;
  i10_reset();
  g_i10_tff = 1;
}

static void pc_tff_end(void) {
  for (int i = 0; i < pc_tff_steps.n; i++) {
    pc_gt_free(((PcTffRecord *)pc_tff_steps.v[i])->source);
  }
  for (int i = 0; i < pc_tff_inputs.n; i++) {
    pc_gt_free(((PcTffRecord *)pc_tff_inputs.v[i])->source);
  }
  pc_tff_steps = (I10Vec){0};
  pc_tff_inputs = (I10Vec){0};
  pc_tf1_original = 0;
  i10_reset();
  g_i10_tff = pc_tff_saved_tff;
}

static int pc_tff_gt(const PcGt *g, const char *name, int arity) {
  return g != NULL && !g->lossy && !g->is_list && g->nkid == arity &&
         (name == NULL || strcmp(g->functor, name) == 0);
}

static int pc_tff_file(const PcGt *g) {
  return pc_tff_gt(g, "file", 2) && pc_tff_gt(g->kid[0], NULL, 0) &&
         pc_tff_gt(g->kid[1], NULL, 0);
}

static const PcGt *pc_tff_source_file(const PcGt *src) {
  if (pc_tff_file(src)) {
    return src;
  }
  if (!pc_tff_gt(src, "inference", 3) || !pc_tff_gt(src->kid[0], "theory_normalization", 0)) {
    return NULL;
  }
  const PcGt *info = src->kid[1];
  const PcGt *from = src->kid[2];
  if (info->lossy || !info->is_list || info->nkid != 1 || !pc_tff_gt(info->kid[0], "status", 1) ||
      !pc_tff_gt(info->kid[0]->kid[0], "thm", 0) || from->lossy || !from->is_list ||
      from->nkid != 1 || !pc_tff_file(from->kid[0])) {
    return NULL;
  }
  return from->kid[0];
}

static int pc_tff_read(const char *rec, I10Vec *records, char *source_file) {
  if (records->n == PC_MAX_STEPS) {
    return PC_TFF_UNREAD;
  }
  for (const unsigned char *p = (const unsigned char *)rec; *p != '\0'; p++) {
    if (iscntrl(*p) && !isspace(*p)) {
      return PC_TFF_UNREAD;
    }
  }
  g_i10_tf1 = 0;
  if (setjmp(g_i10_jb) != 0) {
    return PC_TFF_UNREAD;
  }

  const char *text = i10_strn(rec, strlen(rec));
  int erased_input = !source_file && records == &pc_tff_inputs && !pc_tff_steps.n &&
                     pc_nstep && pc_prob_full_tff && pc_strict();
  I10Parser ps = {.p = text, .file = "typed proof record", .line = 1, .strict_types = 1,
                  .erased_sorts = erased_input};
  i10_lex(&ps);
  if (ps.tok != I10T_ATOM || strcmp(ps.text, "tff") != 0) {
    i10_syntax(&ps, "expected tff");
  }
  i10_lex(&ps);
  i10_expect(&ps, I10T_LP, "'('");
  if (ps.tok != I10T_ATOM && ps.tok != I10T_NUM) {
    i10_syntax(&ps, "expected a record name");
  }
  if (ps.tok == I10T_NUM && ps.text[strspn(ps.text, "0123456789")] != '\0') {
    i10_syntax(&ps, "expected an integer record name");
  }
  PcTffRecord *record = i10_alloc(sizeof *record);
  record->name = ps.text;
  record->text = text;
  i10_lex(&ps);
  i10_expect(&ps, I10T_COMMA, "',' after the record name");
  if (ps.tok != I10T_ATOM) {
    i10_syntax(&ps, "expected a record role");
  }
  int declaration = strcmp(ps.text, "type") == 0;
  record->role = pc_role_of(ps.text);
  record->definition = strcmp(ps.text, "definition") == 0;
  record->hypothesis = strcmp(ps.text, "hypothesis") == 0;
  i10_lex(&ps);
  i10_expect(&ps, I10T_COMMA, "',' after the record role");

  if (declaration) {
    record->decl = i10_p_typing(&ps, record->name, NULL);
  } else {
    I10Scope scope = {.typed = 1};
    record->formula = i10_p_formula(&ps, &scope);
  }
  if ((g_i10_tf1 && !erased_input) || (ps.tok != I10T_COMMA && ps.tok != I10T_RP)) {
    i10_syntax(&ps, "unsupported type or incomplete formula");
  }

  i10_push(records, record);
  const char *end = ps.p;
  int valid = 1;
  if (ps.tok == I10T_COMMA) {
    int typed_binds = source_file != NULL && !declaration && record->role == PC_ROLE_PLAIN;
    record->source = pc_gt_read(&end, 0, typed_binds);
    if (*end == ',') {
      end++;
      PcGt *info = pc_gt_parse(&end, 0);
      if (info == NULL || !info->is_list) {
        valid = 0;
      }
      pc_gt_free(info);
    }
    if (record->source == NULL || *end != ')') {
      valid = 0;
    } else {
      end++;
    }
  }
  if (!valid || *pc_gt_ws(end) != '\0') {
    pc_gt_free(record->source);
    records->n--;
    return PC_TFF_UNREAD;
  }
  const PcGt *file = pc_tff_source_file(record->source);
  if (!declaration && source_file != NULL && source_file[0] == '\0' && file != NULL) {
    snprintf(source_file, PC_NAME, "%s", file->kid[0]->functor);
  }
  if (g_i10_tf1) {
    pc_tf1_original = 1;
  }
  return declaration ? PC_TFF_DECLARATION : PC_TFF_FORMULA;
}
