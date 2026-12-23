// Fits a schedule of (lane, slot) pairs to runs of each lane alone.
//
//   cc -O2 -o fit_slots tools/casc/fit_slots.c -lm
//   fit_slots BUDGET FOLDS MARGIN PROBLEMS RUNS...
//
// PROBLEMS holds "name seconds weight" lines, the seconds of the schedule to
// beat or -1 where it fails; RUNS "name lane status seconds setup" lines. A
// slot holds a proof when MARGIN times its seconds fit. The greedy fit takes
// the pair with the most new problems per second until BUDGET is spent, a
// lane costing LANE_OVERHEAD seconds beside its slot, then
// orders the pairs by gain per second. With FOLDS > 1 it also reports the
// problems solved outside the part of each fold's fit; the versions of one
// problem share a fold. OPENING=FILE names "lane slot" lines that run first,
// outside the budget, and SHOW=1 prints the schedule.
//
// SETUP=SEC is for inputs whose clauses take a while to make: a slot then
// counts the search alone, a lane that needs more than SEC to make its clauses
// fails, and each lane costs its mean setup up to SEC beside its slot. RUNS
// must hold the lanes that failed too.

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PROBLEMS 6000
#define MAX_LANES 600
#define LANE_OVERHEAD 0.01

static const double SLOTS[] = {0.03, 0.05, 0.08, 0.12, 0.18, 0.25, 0.35, 0.5, 0.7, 1.0, 1.4, 2.0};
#define N_SLOTS (int)(sizeof SLOTS / sizeof SLOTS[0])

typedef struct {
  int    lane;
  double slot;
} Pick;

static char   g_problem[MAX_PROBLEMS][24], g_lane[MAX_LANES][64];
static double g_base[MAX_PROBLEMS], g_weight[MAX_PROBLEMS], g_margin;
static float  g_sec[MAX_PROBLEMS][MAX_LANES];  // of the proof, or -1
static float  g_setup[MAX_PROBLEMS][MAX_LANES], g_overhead[MAX_LANES];
static double g_setup_max;
static int    g_nproblem, g_nlane, g_nopening;
static Pick   g_opening[64];

static int lane_index(const char *name) {
  for (int i = 0; i < g_nlane; i++) {
    if (!strcmp(g_lane[i], name)) {
      return i;
    }
  }
  if (g_nlane == MAX_LANES) {
    fprintf(stderr, "too many lanes\n");
    exit(2);
  }
  snprintf(g_lane[g_nlane], sizeof g_lane[0], "%s", name);
  return g_nlane++;
}

static int problem_index(const char *name) {
  for (int i = 0; i < g_nproblem; i++) {
    if (!strcmp(g_problem[i], name)) {
      return i;
    }
  }
  return -1;
}

static int fold_of(int problem, int folds) {
  unsigned hash = 7u;
  for (const char *c = g_problem[problem]; *c && !strchr("+-^_", *c); c++) {
    hash = hash * 131u + (unsigned char)*c;
  }
  return (int)((hash * 2654435761u >> 8) % (unsigned)folds);
}

static int solves(int problem, int lane, double slot) {
  double sec = g_sec[problem][lane];
  if (g_setup_max > 0.0) {
    double setup = g_setup[problem][lane];
    return sec >= 0.0 && setup <= g_setup_max && (sec - setup) * g_margin <= slot;
  }
  return sec >= 0.0 && sec * g_margin <= slot;
}

// The mean time a lane takes beside its slot.
static void set_overhead(void) {
  for (int l = 0; l < g_nlane; l++) {
    double sum = 0.0;
    for (int p = 0; p < g_nproblem; p++) {
      sum += fmin(g_setup[p][l], g_setup_max);
    }
    g_overhead[l] = (float)(LANE_OVERHEAD + (g_setup_max > 0.0 ? sum / g_nproblem : 0.0));
  }
}

// A problem counts less once other pairs solve it already.
static double gain(const unsigned char *use, const int *covered, int lane, double got, double slot) {
  static const double worth[] = {1.0, 0.08, 0.02, 0.003};
  double sum = 0.0;
  for (int p = 0; p < g_nproblem; p++) {
    if (use[p] && solves(p, lane, slot) && !(got > 0.0 && solves(p, lane, got))) {
      sum += g_weight[p] * worth[covered[p] < 3 ? covered[p] : 3];
    }
  }
  return sum;
}

static void cover(const unsigned char *use, int *covered, int lane, double got, double slot) {
  for (int p = 0; p < g_nproblem; p++) {
    covered[p] += use[p] && solves(p, lane, slot) && !(got > 0.0 && solves(p, lane, got));
  }
}

static int fit(const unsigned char *use, double budget, Pick *out) {
  static int    covered[MAX_PROBLEMS];
  static double got[MAX_LANES];
  memset(covered, 0, sizeof covered);
  memset(got, 0, sizeof got);
  int n = 0;
  for (; n < g_nopening; n++) {
    out[n] = g_opening[n];
    cover(use, covered, out[n].lane, 0.0, out[n].slot);
    got[out[n].lane] = out[n].slot;
  }
  for (double spent = 0.0; spent < budget;) {
    double best = 0.0, slot = 0.0;
    int lane = -1;
    for (int l = 0; l < g_nlane; l++) {
      for (int s = 0; s < N_SLOTS; s++) {
        double add = SLOTS[s] - got[l] + (got[l] > 0.0 ? 0.0 : g_overhead[l]);
        if (SLOTS[s] - got[l] <= 1e-9 || spent + add > budget + 1e-9) {
          continue;
        }
        double rate = gain(use, covered, l, got[l], SLOTS[s]) / add;
        if (rate > best) {
          best = rate;
          lane = l;
          slot = SLOTS[s];
        }
      }
    }
    if (lane < 0) {
      break;
    }
    cover(use, covered, lane, got[lane], slot);
    spent += slot - got[lane] + (got[lane] > 0.0 ? 0.0 : g_overhead[lane]);
    got[lane] = slot;
    int at = g_nopening;
    while (at < n && out[at].lane != lane) {
      at++;
    }
    out[at] = (Pick){lane, slot};
    n += at == n;
  }
  memset(covered, 0, sizeof covered);
  for (int i = 0; i < n; i++) {
    int best = i;
    double top = -1.0;
    for (int j = i; j < (i < g_nopening ? i + 1 : n); j++) {
      double rate = gain(use, covered, out[j].lane, 0.0, out[j].slot) /
                    (out[j].slot + g_overhead[out[j].lane]);
      if (rate > top) {
        top = rate;
        best = j;
      }
    }
    Pick pick = out[best];
    out[best] = out[i];
    out[i] = pick;
    cover(use, covered, pick.lane, 0.0, pick.slot);
  }
  return n;
}

static double score(const unsigned char *use, const Pick *picks, int n, double *seconds) {
  double solved = 0.0;
  for (int p = 0; p < g_nproblem; p++) {
    double at = 0.0;
    for (int i = 0; use[p] && i < n; i++) {
      if (solves(p, picks[i].lane, picks[i].slot)) {
        solved += g_weight[p];
        *seconds += at + g_sec[p][picks[i].lane];
        break;
      }
      at += picks[i].slot + LANE_OVERHEAD + fmin(g_setup[p][picks[i].lane], g_setup_max);
    }
  }
  return solved;
}

static FILE *open_or_die(const char *path) {
  FILE *f = fopen(path, "r");
  if (f == NULL) {
    perror(path);
    exit(2);
  }
  return f;
}

static void read_runs(const char *path) {
  FILE *f = open_or_die(path);
  char name[64], lane[64], status[64];
  double sec, setup;
  while (fscanf(f, "%63s %63s %63s %lf %lf", name, lane, status, &sec, &setup) == 5) {
    int p = problem_index(name), l = lane_index(lane);
    if (p >= 0) {
      g_setup[p][l] = (float)setup;
    }
    if (p >= 0 && (!strcmp(status, "Theorem") || !strcmp(status, "Unsatisfiable") ||
                   !strcmp(status, "ContradictoryAxioms"))) {
      g_sec[p][l] = (float)fmax(sec, 0.001);
    }
  }
  fclose(f);
}

int main(int argc, char **argv) {
  if (argc < 6) {
    fprintf(stderr, "usage: fit_slots BUDGET FOLDS MARGIN PROBLEMS RUNS...\n");
    return 2;
  }
  double budget = atof(argv[1]);
  int folds = atoi(argv[2]);
  g_margin = atof(argv[3]);
  g_setup_max = getenv("SETUP") != NULL ? atof(getenv("SETUP")) : 0.0;
  FILE *f = open_or_die(argv[4]);
  while (g_nproblem < MAX_PROBLEMS && fscanf(f, "%23s %lf %lf%*[^\n]", g_problem[g_nproblem],
                                             &g_base[g_nproblem], &g_weight[g_nproblem]) == 3) {
    g_nproblem++;
  }
  fclose(f);
  for (int p = 0; p < MAX_PROBLEMS; p++) {
    for (int l = 0; l < MAX_LANES; l++) {
      g_sec[p][l] = -1.0f;
    }
  }
  for (int i = 5; i < argc; i++) {
    read_runs(argv[i]);
  }
  set_overhead();
  if (getenv("OPENING") != NULL) {
    f = open_or_die(getenv("OPENING"));
    char lane[64];
    double slot;
    while (g_nopening < 64 && fscanf(f, "%63s %lf", lane, &slot) == 2) {
      g_opening[g_nopening++] = (Pick){lane_index(lane), slot};
    }
    fclose(f);
  }

  static unsigned char use[MAX_PROBLEMS], held[MAX_PROBLEMS];
  static Pick picks[MAX_LANES + 64];
  double base = 0.0, all = 0.0, out = 0.0, seconds = 0.0;
  for (int p = 0; p < g_nproblem; p++) {
    all += g_weight[p];
    base += g_base[p] >= 0.0 ? g_weight[p] : 0.0;
  }
  for (int k = 0; folds > 1 && k < folds; k++) {
    for (int p = 0; p < g_nproblem; p++) {
      held[p] = fold_of(p, folds) == k;
      use[p] = !held[p];
    }
    out += score(held, picks, fit(use, budget, picks), &seconds);
  }
  if (folds > 1) {
    printf("held out: %.0f of %.0f, to beat %.0f\n", out, all, base);
  }
  memset(use, 1, sizeof use);
  int n = fit(use, budget, picks);
  seconds = 0.0;
  double solved = score(use, picks, n, &seconds);
  printf("fitted: %.0f of %.0f, to beat %.0f, mean %.2f s\n", solved, all, base,
         seconds / fmax(solved, 1.0));
  for (int i = 0; getenv("SHOW") != NULL && i < n; i++) {
    printf("%s %.2f\n", g_lane[picks[i].lane], picks[i].slot);
  }
  return 0;
}
