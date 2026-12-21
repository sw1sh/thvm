// Standalone TPTP drivers only. Workers inherit the parsed problem
// and run slices on private heaps. Only the counter and optional lemma
// log use shared memory.
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdatomic.h>
#include <sys/wait.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif

typedef char *(*TptpPoolEntry)(void *arg, double seconds, size_t *len);

typedef struct {
  TptpSlice             *list;
  u32                    count;
  _Atomic u32           *next;
  double                 start, end;
  int                    cores, share;
  volatile sig_atomic_t *pids;
  // Workers save their own slot and most recent ticket. Only the
  // parent reads the result and length after the workers have stopped.
  int                    slot, fd;
  FILE                  *file;
  u32                    ticket;
  int                    launched;
  char                  *result;
  size_t                 len;
} TptpPool;

typedef struct {
  int    slot;
  u32    ticket;
  size_t len;
  u8     model_attempted;
} TptpPoolReply;

typedef struct {
  pid_t pid;
  FILE *out;
} TptpWorker;

static int tptp_pool_decided(char *out, size_t len) {
  char *end = out != NULL ? memchr(out, '\n', len) : NULL;
  if (end == NULL) {
    return 0;
  }
  *end = '\0';
  int decided = tptp_status_decided(out);
  *end = '\n';
  return decided;
}

static void tptp_pool_trace(const TptpPool *pool, int decided) {
  if (g_tptp_trace && pool->ticket != UINT32_MAX) {
    fprintf(stderr, "cores slice %-20s %7.3f exit %d\n",
            pool->list[pool->ticket % pool->count].name, cli_wall_now() - pool->start, !decided);
  }
}

static const TptpSlice *tptp_pool_take(void *arg, double *limit) {
  TptpPool *pool = arg;
  tptp_pool_trace(pool, 0);
  double now = cli_wall_now();
  if (now >= pool->end) {
    pool->ticket = UINT32_MAX;
    return NULL;
  }
  u32 ticket = atomic_fetch_add_explicit(pool->next, 1u, memory_order_relaxed);
  u32 cycle = ticket / pool->count;
  TptpSlice *slice = &pool->list[ticket % pool->count];
  // The list is private after fork. Derive a repeat's seed from its
  // ticket so the order does not depend on which worker got it.
  slice->shuffle = cycle && (slice->cfg || slice->lane) ? (ticket + 1u) * 0x9e3779b9u : 0u;
  *limit = pool->end - now;
  if (slice->sec > 0.0 && cycle < 32u) {
    *limit = fmin(*limit, ldexp(slice->sec, (int)cycle));
  }
  pool->ticket = ticket;
  g_lemma_producer = ticket + 1u;
  if (g_tptp_trace) {
    fprintf(stderr, "cores slice %-20s %7.3f limit %.3f lane %u shuffle %u\n",
            slice->name, now - pool->start, *limit, g_lemma_producer, slice->shuffle);
  }
  return slice;
}

static void tptp_pool_publish(TptpPool *pool, char *out, size_t len) {
  int decided = tptp_pool_decided(out, len);
  tptp_pool_trace(pool, decided);
  // A worker advertises its answer only after writing the entire proof.
  // The small pipe message is atomic even when two workers finish at once.
  if (decided && pool->ticket != UINT32_MAX &&
      fwrite(out, 1u, len, pool->file) == len && fflush(pool->file) == 0) {
    TptpPoolReply reply = {pool->slot, pool->ticket, len, g_tptp_load.model_attempted};
    ssize_t n;
    do {
      n = write(pool->fd, &reply, sizeof reply);
    } while (n < 0 && errno == EINTR);
  }
}

static int tptp_pool_wait(int fd, double deadline, TptpPoolReply *reply) {
  struct pollfd watch = {.fd = fd, .events = POLLIN};
  for (;;) {
    double left = deadline - cli_wall_now();
    if (left <= 0.0) {
      return 0;
    }
    int events = poll(&watch, 1u, (int)fmin(2147483647.0, ceil(left * 1000.0)));
    if (events < 0 && errno == EINTR) {
      continue;
    }
    if (events <= 0 || !(watch.revents & POLLIN)) {
      return 0;
    }
    ssize_t n = read(fd, reply, sizeof *reply);
    if (n >= 0 || errno != EINTR) {
      return n == (ssize_t)sizeof *reply;
    }
  }
}

static void tptp_pool_stats(u32 serial) {
  if (g_tptp_trace && g_lemma_log != NULL) {
    u64  cur = 0u, steps = 0u;
    u32  n   = 0u;
    u32 *by  = (u32 *)calloc((size_t)serial + 1u, sizeof *by);
    for (const LemmaEntry *e; (e = lemma_share_next(&cur)) != NULL; n++) {
      steps += strlen(lemma_entry_steps(e));
      if (by != NULL && e->producer <= serial) {
        by[e->producer]++;
      }
    }
    fprintf(stderr, "cores shared %u lemmas, %llu bytes of steps\n", n, (unsigned long long)steps);
    for (u32 i = 1u; by != NULL && i <= serial; i++) {
      if (by[i] != 0u) {
        fprintf(stderr, "cores shared lane %u: %u\n", i, by[i]);
      }
    }
    free(by);
  }
}

// The fork happens inside the standalone entry after parsing. Return
// 1 in a worker, 0 in the parent and -1 for serial fallback.
static int tptp_pool_start(void *arg) {
  TptpPool *pool = arg;
  TptpSlice *list = pool->list;
  volatile sig_atomic_t *pids = pool->pids;
  double end = pool->end;
  int cores = pool->cores;
  int n = g_tptp_nslices;
  g_tptp_slices = NULL;
  g_tptp_slices_max = g_tptp_nslices = 0;
  // Vampire's runSchedule gives half the workers to unbounded
  // champions. The other workers share the timed slices in order.
  int champions = 0;
  while (champions < n && list[champions].sec == 0.0) {
    champions++;
  }
  int keep = champions < cores / 2 ? champions : cores / 2;
  memmove(list + keep, list + champions, (size_t)(n - champions) * sizeof list[0]);
  n -= champions - keep;
  int notify[2];
  TptpWorker *workers = calloc((size_t)cores, sizeof *workers);
  _Atomic u32 *next = mmap(NULL, sizeof *next, PROT_READ | PROT_WRITE,
                           MAP_ANONYMOUS | MAP_SHARED, -1, 0);
  if (n <= 0 || workers == NULL || next == MAP_FAILED || pipe(notify) != 0) {
    if (next != MAP_FAILED) {
      munmap(next, sizeof *next);
    }
    free(workers);
    return -1;
  }
  atomic_init(next, 0u);
  pool->count = (u32)n;
  pool->next = next;
  if (pool->share) {
    lemma_share_open(64ull << 20);
  }
  sigset_t stop, prev;
  sigemptyset(&stop);
  sigaddset(&stop, SIGTERM);
  sigaddset(&stop, SIGINT);
  sigaddset(&stop, SIGALRM);
#if defined(__linux__)
  pid_t parent = getpid();
#endif
  int running = 0;
  fflush(NULL);
  for (; running < cores && cli_wall_now() < end; running++) {
    FILE *f = tmpfile();
    if (f == NULL) {
      break;
    }
    // A schedule signal must see either the entire fork or none of it.
    sigprocmask(SIG_BLOCK, &stop, &prev);
    pid_t pid = fork();
    if (pid == 0) {
      signal(SIGTERM, SIG_DFL);
      signal(SIGINT, SIG_DFL);
      signal(SIGALRM, SIG_DFL);
#if defined(__linux__)
      prctl(PR_SET_PDEATHSIG, SIGKILL);
      if (getppid() != parent) {
        _exit(1);
      }
#endif
      if (pids != NULL) {
        setpgid(0, 0);
      }
      sigprocmask(SIG_SETMASK, &prev, NULL);
      close(notify[0]);
      for (int j = 0; j < running; j++) {
        fclose(workers[j].out);
      }
#if defined(__linux__)
      // A perf event inherited at fork still counts the parent's work.
      if (g_atp_work_fd >= 0) {
        close(g_atp_work_fd);
        g_atp_work_fd = -1;
        g_atp_work_mode = -1;
      }
#endif
      pool->slot = running;
      pool->file = f;
      pool->fd = notify[1];
      free(workers);
      return 1;
    }
    if (pid > 0) {
      workers[running] = (TptpWorker){pid, f};
      if (pids != NULL) {
        pids[running] = pid;
        setpgid(pid, pid);
      }
    }
    sigprocmask(SIG_SETMASK, &prev, NULL);
    if (pid < 0) {
      fclose(f);
      break;
    }
  }
  close(notify[1]);
  if (g_tptp_trace) {
    fprintf(stderr, "cores workers %d\n", running);
  }
  char *out = NULL;
  TptpPoolReply reply = {0};
  int won = tptp_pool_wait(notify[0], end, &reply);
  close(notify[0]);
  for (int i = 0; i < running; i++) {
    kill(workers[i].pid, SIGKILL);
  }
  for (int i = 0; i < running; i++) {
    pid_t pid = workers[i].pid;
    if (pids != NULL) {
      pids[i] = -1;
    }
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
    }
    FILE *f = workers[i].out;
    if (won && i == reply.slot) {
      rewind(f);
      out = malloc(reply.len + 1u);
      if (out != NULL && fread(out, 1u, reply.len, f) == reply.len) {
        out[reply.len] = '\0';
        pool->len = reply.len;
        snprintf(g_tptp_winner, sizeof g_tptp_winner, "%s", list[reply.ticket % pool->count].name);
        g_tptp_load.model_attempted = reply.model_attempted;
      } else {
        free(out);
        out = NULL;
      }
    }
    fclose(f);
  }
  tptp_pool_stats(atomic_load_explicit(next, memory_order_relaxed));
  lemma_share_close();
  munmap(next, sizeof *next);
  free(workers);
  if (out == NULL && end > cli_wall_now()) {
    return -1;
  }
  if (out == NULL) {
    out = tptp_sys_strdup("Timeout\n");
    pool->len = out != NULL ? strlen(out) : 0u;
  }
  pool->launched = 1;
  pool->result = out;
  return 0;
}

static char *tptp_pool(TptpPoolEntry entry, void *arg, double seconds, int cores, int share,
                       volatile sig_atomic_t *pids, size_t *len) {
  if (cores <= 1 || seconds <= 0.0 || g_tptp_ueq_lane != NULL) {
    return entry(arg, seconds, len);
  }
  double start = cli_wall_now();
  TptpSlice list[256];
  TptpPool pool = {.list = list, .start = start, .end = start + seconds,
                   .cores = cores, .share = share, .pids = pids, .slot = -1,
                   .ticket = UINT32_MAX};
  g_tptp_dispatch = (TptpDispatch){&pool, tptp_pool_start, tptp_pool_take};
  g_tptp_slices = list;
  g_tptp_slices_max = (int)(sizeof list / sizeof list[0]);
  g_tptp_nslices = 0;
  char *out = entry(arg, seconds, len);
  if (pool.slot >= 0) {
    tptp_pool_publish(&pool, out, *len);
    _exit(0);
  }
  g_tptp_slices = NULL;
  g_tptp_slices_max = g_tptp_nslices = 0;
  g_tptp_dispatch = (TptpDispatch){0};
  if (pool.launched) {
    free(out);
    *len = pool.len;
    return pool.result;
  }
  return out;
}
