// Standalone check of FindProof's untyped unit-equality models. Read the
// printed tables, then evaluate the source independently of the prover.
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_FUN = 8192, MAX_VAR = 256, MAX_TERM = 8192, MAX_N = 64 };
typedef struct {
  const char *s;
  size_t      len;
} Word;
typedef struct {
  Word name;
  int arity;
  unsigned char *table;
} Symbol;

static const char *p;
static Word       clause;
static Symbol     symbols[MAX_FUN];
static Word       vars[MAX_VAR];
static int        n, nf, nv, nc;
static int        code[MAX_TERM], len;
static int        values[MAX_VAR], stack[MAX_TERM];
static unsigned long long instances;

static void require(int ok, const char *msg) {
  if (!ok) {
    fprintf(stderr, "%s near %.72s\n", msg, p ? p : "");
    exit(1);
  }
}

static char *read_text(const char *file, long limit) {
  FILE *in = fopen(file, "rb");
  if (!in) {
    perror(file);
    exit(1);
  }
  require(fseek(in, 0, SEEK_END) == 0, "cannot seek");
  long size = ftell(in);
  require(size >= 0 && size <= limit, "bad file size");
  rewind(in);
  char *s = malloc((size_t)size + 1u);
  require(s && fread(s, 1, (size_t)size, in) == (size_t)size, "cannot read");
  fclose(in);
  s[size] = '\0';
  require(strlen(s) == (size_t)size, "embedded NUL");
  return s;
}

static void skip(void) {
  for (;;) {
    while (isspace((unsigned char)*p)) {
      p++;
    }
    if (*p == '%') {
      p += strcspn(p, "\n");
    } else if (strncmp(p, "/*", 2) == 0) {
      const char *end = strstr(p + 2, "*/");
      require(end != NULL, "unfinished comment");
      p = end + 2;
    } else {
      return;
    }
  }
}

static int take(const char *s) {
  skip();
  size_t k = strlen(s);
  if (strncmp(p, s, k) != 0) {
    return 0;
  }
  p += k;
  return 1;
}

static void need(const char *s) {
  require(take(s), s);
}

static Word word(void) {
  skip();
  const char *start = p;
  if (*p == '\'') {
    p++;
    while (*p && *p != '\'') {
      if (*p == '\\' && p[1]) {
        p++;
      }
      p++;
    }
    require(*p == '\'', "unfinished quote");
    p++;
  } else {
    while (isalnum((unsigned char)*p) || *p == '_' || *p == '$') {
      p++;
    }
    require(p != start, "expected name");
  }
  return (Word){start, (size_t)(p - start)};
}

static int same(Word a, Word b) {
  return a.len == b.len && memcmp(a.s, b.s, a.len) == 0;
}

static int element(void) {
  need("'fmb_$i_");
  require(*p >= '1' && *p <= '9', "expected domain element");
  int i = 0;
  while (isdigit((unsigned char)*p)) {
    i = 10 * i + *p++ - '0';
    require(i <= n, "element out of range");
  }
  need("'");
  return i - 1;
}

static void finish(void) {
  need(")");
  need(".");
}

static void read_domain(void) {
  while (n < MAX_N) {
    char name[64];
    snprintf(name, sizeof name, "tff('declare_$i%d',type,", n + 1);
    if (!take(name)) {
      break;
    }
    n++;
    require(element() == n - 1, "domain declaration out of order");
    need(":$i");
    finish();
  }
  require(n > 0, "empty domain");
  need("tff('finite_domain_$i',axiom,");
  need("! [X:$i] : (");
  for (int i = 0; i < n; i++) {
    if (i) {
      need("|");
    }
    need("X");
    need("=");
    require(element() == i, "domain closure");
  }
  need(")");
  finish();
  if (n > 1) {
    need("tff('distinct_domain_$i',axiom,");
    for (int i = 0; i < n; i++) {
      for (int j = i + 1; j < n; j++) {
        if (i || j != 1) {
          need("&");
        }
        require(element() == i, "distinct pair");
        need("!=");
        require(element() == j, "distinct pair");
      }
    }
    finish();
  }
}

static void record(const char *role) {
  need("tff(");
  word();
  need(",");
  need(role);
  need(",");
}

static int lookup(Word name) {
  for (int i = 0; i < nf; i++) {
    if (same(symbols[i].name, name)) {
      return i;
    }
  }
  return -1;
}

static void read_model(char *s) {
  const char *start = "% SZS output start FiniteModel";
  const char *end = "% SZS output end FiniteModel";
  const char *a = strstr(s, start);
  char *b = strstr(s, end);
  require(a && b && a < b && !strstr(a + 1, start) && !strstr(b + 1, end), "expected one model");
  *b = '\0';
  p = strchr(a, '\n');
  require(p != NULL, "missing model body");
  read_domain();
  skip();
  while (*p) {
    record("type");
    Word name = word();
    require(lookup(name) < 0 && nf < MAX_FUN, "duplicate or excessive symbols");
    need(":");
    int arity = 0, cells = 1;
    if (take("(")) {
      do {
        need("$i");
        require(++arity <= 32 && cells <= 10000000 / n, "large table");
        cells *= n;
      } while (take("*"));
      need(")");
      need(">");
    }
    need("$i");
    finish();
    record("axiom");
    unsigned char *table = malloc((size_t)cells);
    require(table != NULL, "allocation failed");
    Word bound[32] = {0};
    int rows = cells;
    int quantified = take("!");
    if (quantified) {
      need("[");
      int next = 0;
      do {
        Word x = word();
        for (;;) {
          require(next < arity, "unexpected variable in table quantifier");
          char buf[12];
          int len = snprintf(buf, sizeof buf, "X%d", next + 1);
          next++;
          if (same(x, (Word){buf, (size_t)len})) {
            break;
          }
        }
        bound[next - 1] = x;
        need(":");
        need("$i");
        rows /= n;
      } while (take(","));
      need("]");
      need(":");
      need("(");
    }
    for (int row = 0; row < rows; row++) {
      if (row) {
        need("&");
      }
      require(same(word(), name), "wrong definition");
      if (arity) {
        need("(");
        int tuple = 0;
        for (int i = 0; i < arity; i++) {
          if (i) {
            need(",");
          }
          if (bound[i].s) {
            require(same(word(), bound[i]), "wrong table variable");
          } else {
            tuple = tuple * n + element();
          }
        }
        require(tuple == row, "missing or repeated row");
        need(")");
      }
      need("=");
      table[row] = (unsigned char)element();
    }
    if (quantified) {
      need(")");
      // Dropping base-n digits cannot increase an index. Expanding
      // backwards preserves the compressed prefix until its last use.
      for (int row = cells - 1; row >= 0; row--) {
        int tuple = 0, stride = 1, rem = row;
        for (int i = arity - 1; i >= 0; i--) {
          if (!bound[i].s) {
            tuple += (rem % n) * stride;
            stride *= n;
          }
          rem /= n;
        }
        table[row] = table[tuple];
      }
    }
    finish();
    symbols[nf++] = (Symbol){name, arity, table};
    skip();
  }
}

static void term(int depth) {
  require(depth <= 256, "term nesting limit");
  Word t = word();
  int op;
  if (isupper((unsigned char)t.s[0]) || t.s[0] == '_') {
    int i = 0;
    while (i < nv && !same(vars[i], t)) {
      i++;
    }
    if (i == nv) {
      require(nv < MAX_VAR && t.s[0] != '_', "unsupported variable");
      vars[nv++] = t;
    }
    op = -1 - i;
  } else {
    op = lookup(t);
    require(op >= 0, "missing interpretation");
    if (symbols[op].arity) {
      need("(");
      for (int i = 0; i < symbols[op].arity; i++) {
        if (i) {
          need(",");
        }
        term(depth + 1);
      }
      need(")");
    }
  }
  require(len < MAX_TERM, "term size limit");
  code[len++] = op;
}

static int eval(int begin, int end) {
  int top = 0;
  for (int i = begin; i < end; i++) {
    int op = code[i];
    if (op < 0) {
      stack[top++] = values[-op - 1];
    } else {
      const Symbol *f = &symbols[op];
      top -= f->arity;
      int ix = 0;
      for (int j = 0; j < f->arity; j++) {
        ix = ix * n + stack[top + j];
      }
      stack[top++] = f->table[ix];
    }
  }
  return stack[0];
}

static void check_clause(void) {
  clause = word();
  need(",");
  Word role = word();
  require(!same(role, (Word){"conjecture", 10}), "positive conjecture");
  need(",");
  int neg = 0, parens = 0;
  while (take("(") || take("~")) {
    if (p[-1] == '(') {
      parens++;
    } else {
      neg ^= 1;
    }
  }
  nv = len = 0;
  term(0);
  int mid = len;
  if (take("!=")) {
    neg ^= 1;
  } else {
    need("=");
  }
  term(0);
  while (parens-- > 0) {
    need(")");
  }
  finish();
  nc++;
  memset(values, 0, (size_t)nv * sizeof(int));
  for (;;) {
    require(++instances <= 100000000ull, "instance limit");
    int left = eval(0, mid);
    int right = eval(mid, len);
    if ((left == right) == neg) {
      fprintf(stderr, "violated %.*s\n", (int)clause.len, clause.s);
      exit(1);
    }
    int j = 0;
    while (j < nv && ++values[j] == n) {
      values[j++] = 0;
    }
    if (j == nv) {
      break;
    }
  }
}

static void check_file(const char *file, int depth) {
  require(depth < 16, "include nesting limit");
  const char *saved = p;
  char *text = read_text(file, 64L << 20);
  p = text;
  skip();
  while (*p) {
    if (take("include")) {
      need("(");
      Word path = word();
      require(path.len > 2 && path.len < 2048 && path.s[0] == '\'', "bad include");
      finish();
      char other[4096];
      const char *dir = getenv("TPTP");
      const char *slash = strrchr(file, '/');
      const char *base = dir ? dir : slash ? file : ".";
      int size = dir ? (int)strlen(dir) : slash ? (int)(slash - file) : 1;
      int k = snprintf(other, sizeof other, "%.*s/%.*s", size, base, (int)path.len - 2, path.s + 1);
      require(k > 0 && k < (int)sizeof other, "long include path");
      check_file(other, depth + 1);
    } else {
      need("cnf");
      need("(");
      check_clause();
    }
    skip();
  }
  p = saved;
  free(text);
}

int main(int argc, char **argv) {
  require(argc == 3, "usage: check_fmb_ueq PROBLEM OUTPUT");
  // NLP024-10 has over a million rows for a single ten-argument function.
  char *model = read_text(argv[2], 256L << 20);
  read_model(model);
  check_file(argv[1], 0);
  require(nc > 0, "empty input");
  printf("checked %d clauses, %llu instances, size %d\n", nc, instances, n);
  for (int i = 0; i < nf; i++) {
    free(symbols[i].table);
  }
  free(model);
  return 0;
}
