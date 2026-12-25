// Apply random passes to random parts of a growing set of proofs. Most
// passes only return smaller proofs, so --vary supplies the other laws.
// Every proof remembers how it was made, and the route to the result is
// printed as passes that can be repeated one by one.
#include <time.h>
enum { EXPLORE_STATES = 1 << 16, EXPLORE_TEXTS = 1 << 22, EXPLORE_SETS = 1 << 20 };
enum { EXPLORE_ABOVE = 4, EXPLORE_SECONDS = 20, EXPLORE_TOURNAMENT = 24 };

// Where each proof came from. Dropped proofs stay here as ancestors.
typedef struct {
  int      from, with, score, area, line;
  int      pass, cut, behind;
  uint32_t seed, mark;
  double   seconds;
} ExploreStep;

typedef struct {
  char  *text;
  size_t size;
  int    score, area, rows, set, step;
  double cost;
} ExploreState;

typedef struct {
  pid_t       id;
  FILE       *out;
  ExploreStep step;
} ExploreTask;

static ExploreState explore_state[EXPLORE_STATES];
static ExploreStep *explore_step;
static uint64_t     explore_text[EXPLORE_TEXTS], explore_key[EXPLORE_SETS];
static uint32_t     explore_visits[EXPLORE_SETS], explore_seed = 1, explore_mark;
static int          explore_n, explore_steps, explore_room, explore_best = -1;

static uint32_t explore_draw(uint32_t n) {
  uint32_t x = explore_seed;
  x ^= x << 13;
  x ^= x >> 17;
  x ^= x << 5;
  explore_seed = x;
  return x % n;
}

static double explore_time(void) {
  struct timespec t;
  require(!clock_gettime(CLOCK_MONOTONIC, &t));
  return t.tv_sec + 1e-9 * t.tv_nsec;
}

static uint64_t explore_mix(uint64_t hash, uint64_t x) {
  hash = (hash ^ x) * UINT64_C(1099511628211);
  return hash ^ hash >> 29;
}

// The place of a key, or a free place. Zero marks a free one.
static int explore_find(const uint64_t *key, int room, uint64_t x) {
  int at = (int)(x % (uint64_t)room);
  for (int k = 0; key[at] && key[at] != x; k++) {
    require(k < room);
    at = (at + 1) % room;
  }
  return at;
}

static uint64_t explore_law(const Chain *c) {
  uint64_t key = UINT64_MAX;
  for (int end = 0; end < 2; end++) {
    Byte     name[FRESH] = {0}, vars = 0;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (int side = 0; side < 2; side++) {
      const Term *t = c->t + (side == end ? 0 : c->n);
      for (int i = 0; i < t->n; i++) {
        Byte x = t->s[i];
        if (x && !name[x]) {
          name[x] = ++vars;
        }
        hash = explore_mix(hash, name[x] + 1);
      }
    }
    key = hash < key ? hash : key;
  }
  return key;
}

// The laws of a proof up to names, direction and order.
static int explore_set(void) {
  uint64_t sum = 1;
  for (int h = 2; h < count; h++) {
    sum += explore_mix(explore_law(proof + h), 7);
  }
  sum += !sum;
  int at = explore_find(explore_key, EXPLORE_SETS, sum);
  explore_key[at] = sum;
  return at;
}

static int explore_new(const char *text, size_t size) {
  uint64_t hash = UINT64_C(14695981039346656037);
  for (size_t i = 0; i < size; i++) {
    hash = explore_mix(hash, (Byte)text[i]);
  }
  hash += !hash;
  int at = explore_find(explore_text, EXPLORE_TEXTS, hash), fresh = !explore_text[at];
  explore_text[at] = hash;
  return fresh;
}

// Processor time of every pass that leads to a proof.
static double explore_sum(int i) {
  if (i < 0 || explore_step[i].mark == explore_mark) {
    return 0;
  }
  ExploreStep *s = explore_step + i;
  s->mark = explore_mark;
  return s->seconds + explore_sum(s->from) + explore_sum(s->with);
}

// Print the passes that lead to a proof in the form that order_trail uses.
// Pass 0 is the first proof of the input.
static int explore_trail(int i, int *lines) {
  ExploreStep *s = explore_step + i;
  if (s->mark == explore_mark) {
    return s->line;
  }
  s->mark = explore_mark;
  if (s->from < 0) {
    return s->line = -i;
  }
  int from = explore_trail(s->from, lines), with = s->with < 0 ? 0 : explore_trail(s->with, lines);
  const char *const *pass = order_passes[s->pass];
  fprintf(stderr, "%d. ", *lines + 1);
  if (s->with < 0) {
    fprintf(stderr, "--part=%d,%d,%u %s%s%s", s->cut, s->behind, s->seed, pass[0], pass[1] ? " " : "",
            pass[1] ? pass[1] : "");
  } else {
    fprintf(stderr, "%s %d", pass[0], with);
  }
  if (from != *lines) {
    fprintf(stderr, " of %d", from);
  }
  fprintf(stderr, " %d/%d %.2f s\n", s->score, s->area, s->seconds);
  return s->line = ++*lines;
}

static int explore_before(const ExploreState *a, const ExploreState *b) {
  return a->score != b->score ? a->score < b->score : a->area < b->area;
}

// Replace a long proof when all places are taken, never the best one.
static int explore_place(void) {
  if (explore_n < EXPLORE_STATES) {
    return explore_n++;
  }
  int at = -1;
  for (int k = 0; k < EXPLORE_TOURNAMENT || at < 0; k++) {
    int i = explore_draw(EXPLORE_STATES);
    if (i != explore_best && (at < 0 || explore_before(explore_state + at, explore_state + i))) {
      at = i;
    }
  }
  free(explore_state[at].text);
  return at;
}

// Add a proof unless it is known, too slow to reach or much too long.
static void explore_add(char *text, size_t size, ExploreStep step) {
  if (!explore_new(text, size)) {
    free(text);
    return;
  }
  OrderState o = {.text = text, .size = size};
  order_input(&o);
  read_proof();
  check_problem();
  ExploreState s = {.text = text, .size = size, .area = area(), .rows = count, .set = explore_set()};
  for (int h = 2; h < count; h++) {
    s.score += proof[h].n;
  }
  step.score = s.score;
  step.area = s.area;
  if (explore_steps == explore_room) {
    explore_room = explore_room ? 2 * explore_room : 1 << 12;
    explore_step = realloc(explore_step, (size_t)explore_room * sizeof(*explore_step));
    require(explore_step != NULL);
  }
  s.step = explore_steps;
  explore_step[explore_steps++] = step;
  explore_mark++;
  s.cost = explore_sum(s.step);
  explore_visits[s.set]++;
  const ExploreState *b = explore_state + (explore_best < 0 ? 0 : explore_best);
  if (s.cost > order_limit || (explore_best >= 0 && s.score > b->score + EXPLORE_ABOVE)) {
    explore_steps -= s.cost > order_limit;
    free(text);
    return;
  }
  int better = explore_best < 0 || explore_before(&s, b), at = explore_place();
  explore_state[at] = s;
  if (better) {
    explore_best = at;
    fprintf(stderr, "%d/%d after %.1f s of passes, %d proofs\n", s.score, s.area, s.cost, explore_steps);
  }
}

// Prefer short proofs whose laws were expanded less often. With a limit
// on the time prefer proofs that leave some of it.
static int explore_pick(void) {
  int    best = 0;
  double low = INFINITY;
  for (int k = 0; k < EXPLORE_TOURNAMENT; k++) {
    int                 i = explore_draw(explore_n);
    const ExploreState *s = explore_state + i;
    double              v = s->score + 0.15 * sqrt(explore_visits[s->set]) + 1e-3 * explore_draw(1000);
    v += 1.5 * s->cost / order_limit;
    if (v < low) {
      low = v;
      best = i;
    }
  }
  return best;
}

// One step in ten joins two proofs. Of the others two in five vary the
// laws, and nearly all work on a part. Escapes are slow, so try them less.
static ExploreStep explore_choose(const ExploreState *s) {
  ExploreStep t = {.from = s->step, .with = -1, .pass = ORDER_JOIN};
  int         kind = explore_draw(100);
  if (kind < 10) {
    return t;
  }
  do {
    t.pass = explore_draw(5) < 2 ? ORDER_VARY : (int)explore_draw(ORDER_JOIN);
  } while (!strcmp(order_passes[t.pass][0], "--boolean") ||
           (!strcmp(order_passes[t.pass][0], "--escape") && explore_draw(6)));
  t.seed = 1 + explore_draw(1 << 30);
  if (kind >= 15 && s->rows > 4) {
    t.cut = 2 + explore_draw(s->rows - 3);
    t.behind = explore_draw(2);
  }
  return t;
}

// Standard input holds one or more proofs, each from its title line on.
static void explore_read(void) {
  static const char title[] = "\n# ";
  size_t size;
  char  *all = order_slurp(stdin, &size), *at = all;
  all = realloc(all, size + 1);
  require(all && size);
  at = all;
  all[size] = 0;
  while (*at) {
    char  *next = strstr(at, title);
    size_t n = next ? (size_t)(next + 1 - at) : strlen(at);
    char  *text = malloc(n);
    require(text != NULL);
    memcpy(text, at, n);
    explore_add(text, n, (ExploreStep){.from = -1, .with = -1});
    at += n;
  }
  free(all);
  require(explore_n > 0);
}

// The parent prints the best proof and exits. A child returns the index
// of its pass and continues in main, as in order_search.
static int explore_search(int limit, int jobs) {
  ExploreTask *task = calloc(jobs, sizeof(*task));
  double       start = explore_time();
  int          running = 0, status;
  require(task != NULL);
  explore_read();
  while (running || explore_time() - start < limit) {
    while (running < jobs && explore_time() - start < limit) {
      ExploreTask *t = task;
      while (t->id) {
        t++;
      }
      const ExploreState *s = explore_state + explore_pick(), *mate = s;
      t->step = explore_choose(s);
      if (t->step.pass == ORDER_JOIN) {
        mate = explore_state + explore_pick();
        t->step.with = mate->step;
      }
      explore_visits[s->set]++;
      t->out = tmpfile();
      require(t->out != NULL);
      fflush(stderr);
      require((t->id = fork()) >= 0);
      if (!t->id) {
        require(dup2(fileno(t->out), STDOUT_FILENO) >= 0 && freopen("/dev/null", "w", stderr));
        alarm(EXPLORE_SECONDS);
        OrderState o = {.text = s->text, .size = s->size}, m = {.text = mate->text, .size = mate->size};
        order_input(&o);
        if (t->step.with >= 0) {
          order_second(&m);
        }
        part_cut = t->step.cut;
        part_behind = t->step.behind;
        part_seed = t->step.seed;
        return t->step.pass;
      }
      running++;
    }
    double       before = order_seconds();
    pid_t        id = wait(&status);
    ExploreTask *t = task;
    require(id > 0);
    while (t->id != id) {
      require(++t < task + jobs);
    }
    if (WIFEXITED(status) && !WEXITSTATUS(status)) {
      size_t size;
      rewind(t->out);
      char *text = order_slurp(t->out, &size);
      t->step.seconds = order_seconds() - before;
      explore_add(text, size, t->step);
    }
    fclose(t->out);
    t->id = 0;
    running--;
  }
  const ExploreState *b = explore_state + explore_best;
  int                 lines = 0;
  require(explore_best >= 0);
  explore_mark++;
  explore_trail(b->step, &lines);
  fprintf(stderr, "rewrites %d area %d from %d proofs\n", b->score, b->area, explore_steps);
  OrderState o = {.text = b->text, .size = b->size};
  order_input(&o);
  read_proof();
  check_problem();
  emit();
  exit(0);
}
