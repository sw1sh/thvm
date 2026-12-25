// Search over the order of the passes. A pass can lengthen terms, or
// return the same count, and still open a shorter proof to a later one.
// Each round applies every pass to the best proofs of the previous one.
// It also joins each of them with the best proofs so far.
#ifndef ORDER_JOINS
#define ORDER_JOINS 4
#endif
enum { ORDER_STATES = 1 << 16, ORDER_PASSES = 18, ORDER_JOIN = ORDER_PASSES - 1, ORDER_VARY = ORDER_JOIN - 1 };

// Where a child finds the second proof.
static char order_mate[24];

static const char *const order_passes[ORDER_PASSES][2] = {
  {"--exchange", "--bounded"}, {"--swaps", "--joint"},  {"--swaps", "--paths"},
  {"--swaps", "--pivot"},      {"--lift", "--joint"},   {"--lift", NULL},
  {"--auto", NULL},            {"--auto-peak", NULL},   {"--exchange", NULL},
  {"--swaps", NULL},           {"--swaps", "--windows"}, {"--choose", NULL},
  {"--escape", "--paths"},     {"--escape", "--bounded"}, {"--escape", NULL},
  {"--boolean", NULL},         {"--vary", NULL},         {"--choose", order_mate},
};

typedef struct {
  char  *text;
  size_t size;
  int    score, area, from, with, pass, round, done;
  double cost, seconds;
} OrderState;

// What the limit applies to: the processor time of all passes on the way
// to a proof, its largest term, or its largest reversible Boolean score.
typedef enum { ORDER_SECONDS, ORDER_NAND, ORDER_BOOLEAN } OrderCost;

static OrderState order_state[ORDER_STATES];
static OrderCost  order_cost;
static double     order_limit = INFINITY;

static void order_bound(const char *arg) {
  static const char *const unit[] = {"s", "nand", "bool"};
  char *end;
  order_limit = strtod(arg, &end);
  require(end != arg && order_limit > 0);
  while (strcmp(end, unit[order_cost])) {
    require(++order_cost <= ORDER_BOOLEAN);
  }
}

// Escapes take up to minutes from the original axiom. The Boolean pass
// only pays off when the Boolean score matters.
static int order_uses(int pass) {
  const char *name = order_passes[pass][0];
  if (pass == ORDER_JOIN || pass == ORDER_VARY) {
    return 0;
  }
  if (!strcmp(name, "--boolean")) {
    return order_cost == ORDER_BOOLEAN;
  }
  return !wolfram || strcmp(name, "--escape");
}

static int order_fits(const OrderState *s) {
  return s->cost <= order_limit;
}

static char *order_slurp(FILE *in, size_t *size) {
  size_t room = 1 << 14, n = 0, got;
  char  *text = malloc(room);
  require(text != NULL);
  while ((got = fread(text + n, 1, room - n, in))) {
    n += got;
    if (n == room) {
      text = realloc(text, room *= 2);
      require(text != NULL);
    }
  }
  require(!ferror(in));
  *size = n;
  return text;
}

// Leave standard input at the start of the given proof.
static void order_input(const OrderState *s) {
  FILE *in = tmpfile();
  require(in && fwrite(s->text, 1, s->size, in) == s->size && !fflush(in));
  require(dup2(fileno(in), STDIN_FILENO) >= 0);
  fclose(in);
  rewind(stdin);
  memset(proof, 0, sizeof(proof));
  count = 0;
}

// Leave the second proof of a join in a file that stays open.
static void order_second(const OrderState *s) {
  FILE *in = tmpfile();
  require(in && fwrite(s->text, 1, s->size, in) == s->size && !fflush(in));
  rewind(in);
  snprintf(order_mate, sizeof(order_mate), "/dev/fd/%d", fileno(in));
}

// Time of every pass that leads to a proof. Joined proofs can share some.
static double order_sum(Byte *seen, int i) {
  if (i < 0 || seen[i]) {
    return 0;
  }
  const OrderState *s = order_state + i;
  seen[i] = 1;
  return s->seconds + order_sum(seen, s->from) + order_sum(seen, s->with);
}

static double order_spent(int a, int b) {
  static Byte seen[ORDER_STATES];
  memset(seen, 0, sizeof(seen));
  double sum = order_sum(seen, a);
  return sum + order_sum(seen, b);
}

static int order_add(int n, char *text, size_t size, int from, int with, int pass, int round,
                     double seconds) {
  double cost = order_spent(from, with) + seconds;
  for (int i = 0; i < n; i++) {
    OrderState *s = order_state + i;
    if (s->size == size && !memcmp(s->text, text, size)) {
      free(text);
      if (order_cost == ORDER_SECONDS && order_limit < INFINITY && cost < order_spent(i, -1)) {
        s->from = from;
        s->with = with;
        s->pass = pass;
        s->cost = cost;
        s->seconds = seconds;
      }
      return n;
    }
  }
  require(n < ORDER_STATES);
  OrderState *s = order_state + n;
  *s = (OrderState){.text = text, .size = size, .from = from, .with = with, .pass = pass,
                    .round = round, .cost = cost, .seconds = seconds};
  order_input(s);
  read_proof();
  check_problem();
  int peak = 0;
  for (int i = 1; i < count; i++) {
    s->score += i > 1 ? proof[i].n : 0;
    if (order_cost == ORDER_BOOLEAN) {
      int row = boolean_peak(proof + i);
      peak = row > peak ? row : peak;
    }
  }
  s->area = area();
  if (order_cost != ORDER_SECONDS) {
    s->cost = order_cost == ORDER_NAND ? peak_rank() / (MAX * TERMS) / 2 : peak;
  }
  return n + 1;
}

static int order_top(int n) {
  int best = -1;
  for (int i = 0; i < n; i++) {
    const OrderState *s = order_state + i, *b = order_state + (best < 0 ? 0 : best);
    if (order_fits(s) && (best < 0 || s->score < b->score || (s->score == b->score && s->area < b->area))) {
      best = i;
    }
  }
  return best;
}

static int order_best(int n) {
  int best = order_top(n);
  if (best < 0) {
    fputs("no proof within the limit\n", stderr);
  }
  require(best >= 0);
  return best;
}

static int order_before(const OrderState *a, const OrderState *b) {
  if (a->round != b->round) {
    return a->round > b->round;
  }
  return a->score != b->score ? a->score < b->score : a->area < b->area;
}

// Choose up to width proofs to expand, the newest round first. Proofs
// with the same count and size are often variants, so take one of them.
// Time only adds up. A peak can still fall, so with a limit on the peak
// every other place is open to proofs above it.
static int order_pick(int n, int width, int *pick) {
  int m = 0;
  while (m < width) {
    int best = -1, low = order_cost != ORDER_SECONDS && m % 2 == 0;
    for (int i = 0; i < n; i++) {
      const OrderState *s = order_state + i, *b = order_state + (best < 0 ? 0 : best);
      int skip = s->done || (order_cost == ORDER_SECONDS && !order_fits(s));
      for (int k = 0; k < m && !skip; k++) {
        const OrderState *p = order_state + pick[k];
        skip = p->score == s->score && p->area == s->area;
      }
      if (!skip && (best < 0 || (low && order_fits(s) != order_fits(b) ? order_fits(s) : order_before(s, b)))) {
        best = i;
      }
    }
    if (best < 0) {
      break;
    }
    pick[m++] = best;
  }
  return m;
}

// Print the passes that lead to a proof and return its number. Name the
// input of a pass if it is not the proof just before.
static int order_trail(int i) {
  static int line[ORDER_STATES], lines;
  const OrderState *s = order_state + i;
  if (s->from < 0 || line[i]) {
    return line[i];
  }
  int from = order_trail(s->from), with = s->with < 0 ? -1 : order_trail(s->with);
  const char *const *pass = order_passes[s->pass];
  fprintf(stderr, "%d. %s", lines + 1, pass[0]);
  if (with >= 0) {
    fprintf(stderr, " %d", with);
  } else if (pass[1]) {
    fprintf(stderr, " %s", pass[1]);
  }
  if (from != lines) {
    fprintf(stderr, " of %d", from);
  }
  fprintf(stderr, " %d/%d", s->score, s->area);
  if (order_limit < INFINITY) {
    fprintf(stderr, order_cost == ORDER_SECONDS ? " %.1f s" : " peak %.0f", s->cost);
  }
  fputc('\n', stderr);
  return line[i] = ++lines;
}

// Processor time of all children waited for so far.
static double order_seconds(void) {
  struct rusage used;
  require(!getrusage(RUSAGE_CHILDREN, &used));
  return used.ru_utime.tv_sec + used.ru_stime.tv_sec +
         1e-6 * (used.ru_utime.tv_usec + used.ru_stime.tv_usec);
}

// The parent prints the best proof and exits. A child returns the index
// of its pass, with the proof on standard input, and continues in main.
static int order_search(int rounds, int jobs, int width) {
  typedef struct {
    pid_t  id;
    int    from, with, pass;
    FILE  *out;
    char  *text;
    size_t size;
    double seconds;
  } Task;
  int    use[ORDER_PASSES], passes = 0, status;
  for (int pass = 0; pass < ORDER_PASSES; pass++) {
    if (order_uses(pass)) {
      use[passes++] = pass;
    }
  }
  int   *pick = malloc(width * sizeof(*pick));
  Task  *task = malloc((size_t)width * (passes + ORDER_JOINS) * sizeof(*task));
  size_t size;
  char  *text = order_slurp(stdin, &size);
  require(pick && task);
  int n = order_add(0, text, size, -1, -1, -1, 0, 0);
  for (int round = 1; round <= rounds; round++) {
    int m = order_pick(n, width, pick), best = order_top(n), total = 0;
    for (int i = 0; i < m; i++) {
      for (int k = 0; k < passes; k++) {
        task[total++] = (Task){.from = pick[i], .with = -1, .pass = use[k]};
      }
      for (int k = -1; k < i && k < ORDER_JOINS - 1; k++) {
        int with = k < 0 ? best : pick[k];
        if (with >= 0 && with != pick[i] && (k < 0 || with != best)) {
          task[total++] = (Task){.from = pick[i], .with = with, .pass = ORDER_JOIN};
        }
      }
    }
    for (int k = 0, running = 0; k < total || running; ) {
      if (k < total && running < jobs) {
        Task *t = task + k;
        t->out = tmpfile();
        require(t->out != NULL);
        fflush(stderr);
        require((t->id = fork()) >= 0);
        if (!t->id) {
          require(dup2(fileno(t->out), STDOUT_FILENO) >= 0 && freopen("/dev/null", "w", stderr));
          order_input(order_state + t->from);
          if (t->with >= 0) {
            order_second(order_state + t->with);
          }
          return t->pass;
        }
        k++;
        running++;
        continue;
      }
      double before = order_seconds();
      pid_t  id = wait(&status);
      Task  *t = task;
      require(id > 0);
      while (!t->out || t->id != id) {
        require(++t < task + k);
      }
      if (WIFEXITED(status) && !WEXITSTATUS(status)) {
        rewind(t->out);
        t->text = order_slurp(t->out, &t->size);
        t->seconds = order_seconds() - before;
      }
      fclose(t->out);
      t->out = NULL;
      running--;
    }
    // Add the results in a fixed order, whichever pass finished first.
    for (int k = 0; k < total; k++) {
      if (task[k].text) {
        const Task *t = task + k;
        n = order_add(n, t->text, t->size, t->from, t->with, t->pass, round, t->seconds);
      }
    }
    for (int i = 0; i < m; i++) {
      order_state[pick[i]].done = 1;
    }
  }
  int best = order_best(n);
  order_trail(best);
  fprintf(stderr, "rewrites %d area %d from %d states\n", order_state[best].score, order_state[best].area, n);
  order_input(order_state + best);
  read_proof();
  check_problem();
  emit();
  exit(0);
}
