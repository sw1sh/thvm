// Typed names declared with several numbers of arguments.
//
// TPTP tells color/1 from color/2, but the typed readers know a symbol by its
// name alone. Each arity of such a name but the smallest gets a name of its
// own, color_a2, before anything reads the text, and the output restores it
// (tp_ren_note). The checker renames the problem and the proof alike.

static void tp_ren_note(const char *from, size_t from_n, const char *to, size_t to_n);

enum { TFF_ARITY_NAMES = 64, TFF_ARITY_TOP = 32, TFF_ARITY_LEN = 40 };

typedef struct {
  char name[TFF_ARITY_LEN + 1];
  u32  arities;  // bit k: declared with k arguments
} TffArity;

static TffArity g_tff_arity[TFF_ARITY_NAMES];
static int      g_tff_narity;

static size_t tff_arity_word(const char *p) {
  size_t n = 0;
  while (isalnum((unsigned char)p[n]) || p[n] == '_') {
    n++;
  }
  return n;
}

// The number of arguments of the type at p, or -1 for one that is not a
// plain mapping of sorts.
static int tff_arity_type(const char *p) {
  int depth = 0, stars = 0, arrows = 0;
  for (; *p != '\0' && depth >= 0; p++) {
    if (*p == '\'') {
      const char *e = tp_quote_end(p);
      if (e == NULL) {
        return -1;
      }
      p = e;
    } else if (*p == '(') {
      depth++;
    } else if (*p == ')') {
      depth--;
    } else if ((*p == ',' || *p == '.') && depth == 0) {
      break;
    } else if (*p == '*') {
      stars++;
    } else if (*p == '>') {
      arrows++;
    } else if (*p == '!' || *p == '[') {
      return -1;
    }
  }
  return arrows > 1 ? -1 : arrows == 0 ? 0 : stars + 1;
}

// The number of arguments of the occurrence of a name that ends before p.
static int tff_arity_at(const char *p) {
  p = tp_skip_blank(p);
  if (*p == ':' && p[1] != '=') {
    return tff_arity_type(p + 1);
  }
  if (*p != '(') {
    return 0;
  }
  int depth = 0, n = 1;
  for (; *p != '\0'; p++) {
    if (*p == '\'' || *p == '"') {
      const char *e = tp_quote_end(p);
      if (e == NULL) {
        return -1;
      }
      p = e;
    } else if (*p == '(' || *p == '[') {
      depth++;
    } else if (*p == ')' || *p == ']') {
      if (--depth == 0) {
        return n;
      }
    } else if (*p == ',' && depth == 1) {
      n++;
    }
  }
  return -1;
}

typedef struct {
  const char *s;
  size_t      n;
  int         arity;
} TffDeclared;

static int tff_declared_cmp(const void *a, const void *b) {
  const TffDeclared *x = (const TffDeclared *)a, *y = (const TffDeclared *)b;
  int c = memcmp(x->s, y->s, x->n < y->n ? x->n : y->n);
  return c != 0 ? c : x->n != y->n ? (x->n < y->n ? -1 : 1) : x->arity - y->arity;
}

// The declaration in the record at rec: 0 when it holds none.
static int tff_declared(const char *rec, TffDeclared *d) {
  if (strncmp(rec, "tff", 3) != 0 && strncmp(rec, "tcf", 3) != 0) {
    return 0;
  }
  const char *p = tp_skip_blank(rec + 3);
  if (*p != '(') {
    return 0;
  }
  p = tp_skip_blank(p + 1);
  if (*p == '\'') {
    p = tp_quote_end(p);
    p = p == NULL ? "" : p + 1;
  } else {
    p += tff_arity_word(p);
  }
  p = tp_skip_blank(p);
  if (*p != ',') {
    return 0;
  }
  p = tp_skip_blank(p + 1);
  if (tff_arity_word(p) != 4 || strncmp(p, "type", 4) != 0) {
    return 0;
  }
  p = tp_skip_blank(p + 4);
  if (*p != ',') {
    return 0;
  }
  do {
    p = tp_skip_blank(p + 1);
  } while (*p == '(');
  d->s = p;
  d->n = tff_arity_word(p);
  p    = tp_skip_blank(p + d->n);
  if (d->n == 0 || *p != ':') {
    return 0;
  }
  d->arity = tff_arity_type(p + 1);
  return d->arity >= 0 && d->arity < TFF_ARITY_TOP;
}

// Fill g_tff_arity with the names that text declares with several arities:
// how many.
static int tff_arity_scan(const char *text) {
  TffDeclared *v   = NULL;
  size_t       n   = 0, cap = 0;
  g_tff_narity = 0;
  for (const char *r = tp_skip_blank(text); *r != '\0';) {
    const char *end = tp_record_end(r);
    TffDeclared d;
    if (end == NULL) {
      break;
    }
    if (tff_declared(r, &d)) {
      if (n == cap) {
        cap = cap ? 2 * cap : 256;
        TffDeclared *nv = (TffDeclared *)realloc(v, cap * sizeof *v);
        if (nv == NULL) {
          free(v);
          return 0;
        }
        v = nv;
      }
      v[n++] = d;
    }
    r = tp_skip_blank(end + 1);
  }
  if (n != 0) {
    qsort(v, n, sizeof *v, tff_declared_cmp);
  }
  for (size_t i = 0, j; i < n; i = j) {
    u32 arities = 0;
    for (j = i; j < n && v[j].n == v[i].n && memcmp(v[j].s, v[i].s, v[i].n) == 0; j++) {
      arities |= 1u << v[j].arity;
    }
    if ((arities & (arities - 1u)) != 0 && v[i].n <= TFF_ARITY_LEN && g_tff_narity < TFF_ARITY_NAMES) {
      TffArity *a = &g_tff_arity[g_tff_narity++];
      memcpy(a->name, v[i].s, v[i].n);
      a->name[v[i].n] = '\0';
      a->arities      = arities;
    }
  }
  free(v);
  return g_tff_narity;
}

static void tff_arity_name(const TffArity *a, int arity, char out[TFF_ARITY_LEN + 8]) {
  snprintf(out, TFF_ARITY_LEN + 8, "%s_a%d", a->name, arity);
}

// A copy of text with the names of g_tff_arity set apart, or NULL when text
// already has one of the new names.
static char *tff_arity_apply(const char *text) {
  TpBuf b = {0};
  char  name[TFF_ARITY_LEN + 8];
  for (const char *p = text; *p != '\0';) {
    size_t n = tff_arity_word(p);
    if (n == 0) {
      const char *e = *p == '\'' || *p == '"' ? tp_quote_end(p) : NULL;
      n = e != NULL ? (size_t)(e - p) + 1u : 1u;
      tp_buf_put(&b, p, n);
      p += n;
      continue;
    }
    const char *out = p;
    size_t      len = n;
    for (int i = 0; i < g_tff_narity && n <= TFF_ARITY_LEN + 7; i++) {
      const TffArity *a = &g_tff_arity[i];
      size_t          m = strlen(a->name);
      if (n < m || memcmp(p, a->name, m) != 0) {
        continue;
      }
      if (n == m) {
        int k = tff_arity_at(p + n);
        if (k > 0 && k < TFF_ARITY_TOP && (a->arities & (1u << k)) != 0 && (a->arities & ((1u << k) - 1u)) != 0) {
          tff_arity_name(a, k, name);
          out = name;
          len = strlen(name);
        }
        break;
      }
      for (int k = 1; k < TFF_ARITY_TOP; k++) {
        tff_arity_name(a, k, name);
        if ((a->arities & (1u << k)) != 0 && strlen(name) == n && memcmp(p, name, n) == 0) {
          free(b.s);
          return NULL;
        }
      }
    }
    tp_buf_put(&b, out, len);
    p += n;
  }
  if (b.s == NULL) {
    tp_buf_put(&b, "", 0);
  }
  b.s[b.n] = '\0';
  return b.s;
}

// The problem text (malloc'd) with one arity per name, for the prover.
static char *tff_arity_split(char *text) {
  if (tff_arity_scan(text) == 0) {
    return text;
  }
  char *out = tff_arity_apply(text);
  if (out == NULL) {
    return text;
  }
  for (int i = 0; i < g_tff_narity; i++) {
    const TffArity *a = &g_tff_arity[i];
    for (int k = 1; k < TFF_ARITY_TOP; k++) {
      if ((a->arities & (1u << k)) != 0) {
        char name[TFF_ARITY_LEN + 8];
        tff_arity_name(a, k, name);
        tp_ren_note(name, strlen(name), a->name, strlen(a->name));
      }
    }
  }
  free(text);
  return out;
}
