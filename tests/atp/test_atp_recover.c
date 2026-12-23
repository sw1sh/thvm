#include "../../src/thvm.h"

static size_t alloc_count;
static size_t fault_at;
static int inject_fault;
static size_t live_allocs;
static int track_allocs;

static int allocation_fails(void) {
  return inject_fault && alloc_count++ == fault_at;
}

static void *fault_malloc(size_t size) {
  void *p = allocation_fails() ? NULL : malloc(size);
  live_allocs += track_allocs && p != NULL;
  return p;
}

static void *fault_calloc(size_t count, size_t size) {
  void *p = allocation_fails() ? NULL : calloc(count, size);
  live_allocs += track_allocs && p != NULL;
  return p;
}

static void *fault_realloc(void *ptr, size_t size) {
  int fresh = ptr == NULL;
  void *p = allocation_fails() ? NULL : realloc(ptr, size);
  live_allocs += track_allocs && fresh && p != NULL;
  return p;
}

static void fault_free(void *ptr) {
  live_allocs -= track_allocs && ptr != NULL;
  free(ptr);
}

#define malloc fault_malloc
#define calloc fault_calloc
#define realloc fault_realloc
#define free fault_free
#include "../../src/thvm.c"
#undef malloc
#undef calloc
#undef realloc
#undef free

#include "../test.h"

static const u32 weights[] = {0, 1, 1, 1, 1};
static const u32 precedence[] = {0, 1, 2, 3, 4};
static const KboConfig ordering = {weights, precedence, 5u, 1u};

static Term f(Term arg) {
  return term_new_ctr(4u, &arg, 1u);
}

static void prove_after_failure(void) {
  AtpState *s = thvm_atp_init(&ordering, 100u);
  CHECK(s != NULL);
  if (s == NULL) {
    return;
  }
  Term x = term_new_fvr(0u);
  Term a = term_new_ctr(3u, NULL, 0u);
  thvm_atp_add_equation(s, f(x), x);
  thvm_atp_set_goal(s, f(f(a)), a);
  CHECK_EQ(thvm_atp_run(s), ATP_PROVED);
  thvm_atp_free(s);
}

static void start_fault(size_t fail) {
  alloc_count = 0;
  fault_at = fail;
  inject_fault = 1;
  thvm_heap_exhausted = 0;
}

static size_t stop_fault(void) {
  inject_fault = 0;
  thvm_heap_exhaust_jmp = NULL;
  thvm_heap_exhausted = 0;
  return alloc_count;
}

static size_t init_attempt(size_t cap) {
  jmp_buf recovery;
  thvm_heap_exhaust_jmp = &recovery;
  start_fault(cap);
  if (setjmp(recovery) == 0) {
    AtpState *s = thvm_atp_init(&ordering, 100u);
    CHECK((s != NULL) == (cap == SIZE_MAX));
    CHECK(thvm_heap_exhaust_jmp == &recovery);
    thvm_atp_free(s);
  } else {
    CHECK(cap != SIZE_MAX && cap != 0u);
    CHECK(thvm_heap_exhausted);
    CHECK(thvm_heap_exhaust_jmp == &recovery);
  }
  return stop_fault();
}

static void grow_rules(AtpState *s) {
  atp_ensure_rule_cap(s, s->r_cap + 1u);
}

static void grow_queue(AtpState *s) {
  atp_ensure_cp_cap(s, s->cp_cap + 1u);
}

static void replace_pair(AtpState *s) {
  Term a = term_new_ctr(3u, NULL, 0u);
  thvm_atp_cp_set(s, 0u, f(f(a)), a);
}

#ifdef THVM_ATPFT_RULES
static void grow_scratch(AtpState *s) {
  ft_scratch_grow((AtpFt *)s->ft_arena_ptr, 1u);
}

static void grow_blocks(AtpState *s) {
  ft_alloc_persistent((AtpFt *)s->ft_arena_ptr);
}
#endif

static size_t growth_attempt(void (*grow)(AtpState *), size_t cap) {
  AtpState *s = thvm_atp_init(&ordering, 100u);
  CHECK(s != NULL);
  if (s == NULL) {
    return 0;
  }
  if (grow == grow_queue || grow == replace_pair) {
    Term a = term_new_ctr(3u, NULL, 0u);
    thvm_atp_cp_set(s, 0u, f(a), a);
  }
  if (grow == grow_queue) {
    s->cp_peak = calloc(s->cp_cap, sizeof(*s->cp_peak));
    s->cp_raw = calloc(s->cp_cap, sizeof(*s->cp_raw));
    s->cp_implicit = calloc(s->cp_cap, sizeof(*s->cp_implicit));
    s->cp_is_implicit = calloc((s->cp_cap + 7u) / 8u, 1u);
    s->use_initial_ultimate = 1u;
    s->use_orphan_murder = 1u;
  }
#ifdef THVM_ATPFT_RULES
  if (grow == grow_scratch) {
    grow_scratch(s);
  }
#endif
  u32 rules = s->r_cap;
  u32 queue = s->cp_cap;
  jmp_buf recovery;
  thvm_heap_exhaust_jmp = &recovery;
  start_fault(cap);
  if (setjmp(recovery) == 0) {
    grow(s);
    CHECK_EQ(cap, SIZE_MAX);
  } else {
    CHECK(cap != SIZE_MAX);
    CHECK(thvm_heap_exhausted);
    CHECK_EQ(s->r_cap, rules);
    CHECK_EQ(s->cp_cap, queue);
  }
  size_t count = stop_fault();
  thvm_atp_free(s);
  return count;
}

static void test_growth(const char *name, void (*grow)(AtpState *)) {
  TEST_BEGIN(name);
  size_t total = growth_attempt(grow, SIZE_MAX);
  CHECK(total > 0);
  for (size_t i = 0; i < total; i++) {
    CHECK_EQ(growth_attempt(grow, i), i + 1);
    prove_after_failure();
  }
}

static void test_goal_storage(void) {
  TEST_BEGIN("atp recover/goal storage");
  AtpState *s = thvm_atp_init(&ordering, 100u);
  CHECK(s != NULL);
  if (s == NULL) {
    return;
  }
  Term x = term_new_fvr(0u);
  Term a = term_new_ctr(3u, NULL, 0u);
  Term goal = f(f(a));
  thvm_atp_add_equation(s, f(x), x);
  start_fault(SIZE_MAX);
  CHECK(thvm_atp_set_goal(s, goal, a));
  size_t total = stop_fault();
  CHECK(total > 0);
  for (size_t i = 0; i < total; i++) {
    start_fault(i);
    CHECK(!thvm_atp_set_goal(s, goal, a));
    stop_fault();
    CHECK(s->n_goals == 0u && s->goal_lhs == 0);
  }
  CHECK(thvm_atp_set_goal(s, goal, a));
  CHECK_EQ(thvm_atp_run(s), ATP_PROVED);
  thvm_atp_free(s);
}

static void test_packed_trace_and_reset(void) {
  TEST_BEGIN("atp recover/packed trace and handoff reset");
  g_vcp_emit.armed = 1u;
  g_trace_eq_nv = 1u;
  g_cp_push_fused = 1u;
  g_rdesc_push.armed = 1u;
  g_rdesc_store.armed = 1u;
  AtpState *s = thvm_atp_init(&ordering, 100u);
  CHECK(s != NULL);
  if (s == NULL) {
    return;
  }
  CHECK_EQ(g_vcp_emit.armed, 0u);
  CHECK_EQ(g_trace_eq_nv, 0u);
  CHECK_EQ(g_cp_push_fused, 0u);
  CHECK_EQ(g_rdesc_push.armed, 0u);
  CHECK_EQ(g_rdesc_store.armed, 0u);
  s->trace_pack = 1u;
  Term x = term_new_fvr(0u);
  Term a = term_new_ctr(3u, NULL, 0u);
  thvm_atp_add_equation(s, f(x), x);
  CHECK(thvm_atp_set_goal(s, f(f(a)), a));
  CHECK_EQ(thvm_atp_run(s), ATP_PROVED);
  CHECK(s->trace_eq_off != NULL);
  CHECK(s->trace_eq_buf != NULL);
  thvm_atp_free(s);
}

static void test_vgen_capacity(void) {
  TEST_BEGIN("atp recover/VGen buffer capacity");
  void *buf = NULL;
  u32 cap = 0u;
  CHECK(vt_grow(&buf, &cap, 1u, sizeof(u32)));
  CHECK_EQ(cap, 4u);
  CHECK(buf != NULL);
  if (buf == NULL) {
    return;
  }
  ((u32 *)buf)[0] = 17u;
  void *old = buf;
  start_fault(0u);
  CHECK(!vt_grow(&buf, &cap, 5u, sizeof(u32)));
  CHECK_EQ(stop_fault(), 1u);
  start_fault(SIZE_MAX);
  CHECK(!vt_grow(&buf, &cap, 5u, SIZE_MAX / 4u));
  CHECK(!vt_grow(&buf, &cap, UINT32_MAX, sizeof(u32)));
  CHECK_EQ(stop_fault(), 0u);
  CHECK(buf == old);
  CHECK_EQ(cap, 4u);
  CHECK_EQ(((u32 *)buf)[0], 17u);
  CHECK(vt_grow(&buf, &cap, 5u, sizeof(u32)));
  CHECK_EQ(cap, 8u);
  CHECK_EQ(((u32 *)buf)[0], 17u);
  free(buf);
}

static void test_vgen_startup(void) {
  TEST_BEGIN("atp recover/VGen partial startup");
  CnfState *s = cnf_init(10u);
  CHECK(s != NULL);
  if (s == NULL) {
    return;
  }
  FolLoss saved_loss = g_fol_loss;
  u32 saved_eq = g_fol_eq_sym;
  track_allocs = 1;
  start_fault(SIZE_MAX);
  cnf_set_vgen(s, 1u);
  size_t total = stop_fault();
  CHECK(s->vgen != NULL);
  // State, substitution tree, code tree and eight per-clause arrays.
  CHECK_EQ(total, 11u);
  CHECK_EQ(live_allocs, total);
  cnf_set_vgen(s, 0u);
  CHECK_EQ(live_allocs, 0u);
  for (size_t i = 0u; i < total; i++) {
    g_fol_loss = saved_loss;
    start_fault(i);
    cnf_set_vgen(s, 1u);
    CHECK_EQ(stop_fault(), i + 1u);
    CHECK(s->vgen == NULL);
    CHECK_EQ(g_fol_eq_sym, saved_eq);
    CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_ALLOC], saved_loss.by_reason[FOL_LOST_ALLOC] + 1u);
    CHECK_EQ(live_allocs, 0u);
  }
  cnf_set_vgen(s, 1u);
  CHECK(s->vgen != NULL);
  cnf_set_vgen(s, 0u);
  CHECK_EQ(live_allocs, 0u);
  track_allocs = 0;
  g_fol_loss = saved_loss;
  cnf_free(s);
}

static void test_fd_record_refusal(void) {
  TEST_BEGIN("atp recover/forward rewrite prefix and attachment refusal");
  FolLoss saved_loss = g_fol_loss;
  for (u32 stage = 0u; stage < 3u; stage++) {
    for (size_t fault = 0u; fault < (stage ? 2u : 1u); fault++) {
      track_allocs = 1;
      CnfState *s = cnf_init(10u);
      cnf_set_retain_dead(s);
      FolClause *input = fol_clause_new(1u);
      input->lits[0].atom = f(term_new_fvr(0u));
      CHECK_EQ(cnf_add_clause_traced(s, input, FOL_INF_INPUT, FOL_NO_PARENT, FOL_NO_PARENT), 0);
      if (stage) {
        cnf_fd_pend_push(s, fol_clause_new(1u), 0u);
      }
      FolClause *next = fol_clause_new(1u);
      next->lits[0].atom = f(term_new_fvr(1u));
      if (stage == 2u) {
        s->fd_pend_final = next;
        start_fault(fault);
        i32 id = cnf_add_clause_traced(s, next, FOL_INF_DEMOD, 0u, 0u);
        stop_fault();
        CHECK_EQ(id, -1);
        CHECK_EQ(s->n, 1u);
        if (id < 0) {
          fol_clause_free(next);
        }
      } else {
        start_fault(fault);
        cnf_fd_pend_push(s, next, 0u);
        stop_fault();
      }
      CHECK_EQ(s->status, ATP_ABORTED);
      CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_ALLOC], saved_loss.by_reason[FOL_LOST_ALLOC] + 1u);
      CHECK(s->fd_pend_final == NULL && s->fd_pend.n == 0u && cnf_fdrec_at(s, 1u) == NULL);
      cnf_free(s);
      CHECK_EQ(live_allocs, 0u);
      track_allocs = 0;
      g_fol_loss = saved_loss;
    }
  }
}

static void test_fd_record_growth(void) {
  TEST_BEGIN("atp recover/amortized rewrite chain growth");
  CnfState *s = cnf_init(10u);
  cnf_set_retain_dead(s);
  size_t growth = 0u;
  for (u32 i = 0u; i < 385u; i++) {
    FolClause *c = fol_clause_new(1u);
    c->lits[0].atom = term_new_fvr(i % 32u);
    start_fault(SIZE_MAX);
    cnf_fd_pend_push(s, c, i);
    growth += stop_fault();
  }
  CHECK(growth <= 24u);
  CHECK_EQ(s->fd_pend.n, 385u);
  CHECK_EQ(s->status, ATP_RUNNING);
  for (u32 i = 0u; i < s->fd_pend.n; i++) {
    FolClause *c = i ? s->fd_pend.mid[i - 1u] : s->fd_pend.pre;
    CHECK_EQ(s->fd_pend.rule[i], i);
    CHECK_EQ(c->lits[0].atom, term_new_fvr(i % 32u));
  }
  cnf_free(s);
}

static void test_vgen_tid_refusal(void) {
  TEST_BEGIN("atp recover/VGen term ids across failed creation and growth");
  for (u32 warm = 0u; warm <= 2048u; warm += 2048u) {
    for (size_t fault = 0u; fault < 3u; fault++) {
      track_allocs = 1;
      CnfVgen *vg = fault_calloc(1u, sizeof(CnfVgen));
      for (u32 i = 0; i < warm; i++) {
        CHECK_EQ(cnf_term_ids_put(&vg->ids, i, 0u), i + 1u);
      }
      start_fault(fault);
      u32 id = cnf_term_ids_put(&vg->ids, 0u, 1u);
      stop_fault();
      CHECK_EQ(id, ~0u);
      CHECK_EQ(vg->ids.n, warm);
      start_fault(0u);
      for (u32 i = 0; i < warm; i++) {
        CHECK_EQ(cnf_term_ids_put(&vg->ids, i, 0u), i + 1u);
      }
      CHECK_EQ(stop_fault(), 0u);
      CHECK_EQ(cnf_term_ids_put(&vg->ids, 0u, 1u), warm + 1u);
      CHECK_EQ(cnf_term_ids_put(&vg->ids, 0u, 1u), warm + 1u);
      cnf_vg_free(vg);
      CHECK_EQ(live_allocs, 0u);
      track_allocs = 0;
    }
  }
}

static void test_vgen_rewrite_refusal(void) {
  TEST_BEGIN("atp recover/VGen complete rewrite ancestry or abort");
  FolLoss saved_loss = g_fol_loss;
  for (size_t fault = 0u; fault < 6u; fault++) {
    CnfState *s = cnf_init(10u);
    cnf_set_retain_dead(s);
    cnf_set_vgen(s, 1u);
    CnfVgen *vg = s->vgen;
    FolLit lit = {.atom = f(term_new_fvr(0u))};
    FolClause c = {.lits = &lit, .n_lits = 1u};
    vg->fdl = malloc(2u * sizeof(CnfVgFd));
    vg->n_fdl = vg->cap_fdl = 2u;
    u32 at = cnf_vg_pack_clause(vg, &c);
    vg->fdl[0] = (CnfVgFd){.at = at, .n_lits = 1u, .prev = CNF_VG_NO_FD};
    vg->fdl[1] = (CnfVgFd){.at = at, .n_lits = 1u, .prev = 0u};
    vg->cur_e.fd = 1u;
    vg->fd_for = &c;
    track_allocs = 1;
    start_fault(fault);
    cnf_vgen_fd_restore(s, &c);
    stop_fault();
    track_allocs = 0;
    CHECK_EQ(s->status, ATP_ABORTED);
    CHECK(s->fd_pend_final == NULL && s->fd_pend.n == 0u);
    CHECK_EQ(live_allocs, 0u);
    cnf_free(s);
    g_fol_loss = saved_loss;
  }
}

static void test_vgen_pack_refusal(void) {
  TEST_BEGIN("atp recover/VGen packed page refusal and retry");
  Term atom = f(term_new_fvr(0u));
  FolLit lit = {.atom = atom};
  FolClause c = {.lits = &lit, .n_lits = 1u};
  for (size_t fault = 0u; fault < 2u; fault++) {
    track_allocs = 1;
    CnfVgen *vg = fault_calloc(1u, sizeof(CnfVgen));
    start_fault(fault);
    CHECK_EQ(cnf_vg_pack_clause(vg, &c), CNF_VG_UNPACKED);
    CHECK_EQ(stop_fault(), fault + 1u);
    CHECK_EQ(vg->n_pk_pages, 0u);
    CHECK_EQ(vg->n_pk, 0u);
    CHECK_EQ(cnf_vg_pack_clause(vg, &c), 0u);
    vg->n_pk = CNF_VG_PK_WORDS - 1u;
    start_fault(0u);
    CHECK_EQ(cnf_vg_pack_clause(vg, &c), CNF_VG_UNPACKED);
    CHECK_EQ(stop_fault(), 1u);
    CHECK_EQ(vg->n_pk, CNF_VG_PK_WORDS - 1u);
    CHECK_EQ(vg->n_pk_pages, 1u);
    u32 t = cnf_vg_pack_clause(vg, &c);
    CHECK_EQ(t, CNF_VG_PK_WORDS - 1u);
    CHECK_EQ(vg->n_pk_pages, 2u);
    u32 first = 0u;
    CHECK(kbo_eq(cnf_vg_unpack(vg, &first), atom));
    CHECK(kbo_eq(cnf_vg_unpack(vg, &t), atom));
    CHECK_EQ(t, vg->n_pk);
    cnf_vg_free(vg);
    CHECK_EQ(live_allocs, 0u);
    track_allocs = 0;
  }
}

static void test_vgen_scratch(void) {
  TEST_BEGIN("atp recover/VGen scratch refusal and retry");
  CnfState *s = cnf_init(10u);
  CHECK(s != NULL);
  if (s == NULL) {
    return;
  }
  cnf_set_vgen(s, 1u);
  CnfVgen *vg = s->vgen;
  CHECK(vg != NULL);
  if (vg == NULL) {
    cnf_free(s);
    return;
  }
  FolLoss saved_loss = g_fol_loss;
  Term a = term_new_ctr(3u, NULL, 0u);
  Term atom = f(f(f(f(f(f(a))))));
  CHECK(cnf_vg_tpush(vg, a));
  for (size_t fault = 0u; fault < 2u; fault++) {
    g_fol_loss = saved_loss;
    track_allocs = 1;
    start_fault(fault);
    CHECK_EQ(cnf_vg_subterms(s, vg, atom), 0u);
    CHECK_EQ(stop_fault(), fault + 1u);
    track_allocs = 0;
    CHECK_EQ(live_allocs, 0u);
    CHECK_EQ(vg->n_tbuf, 1u);
    CHECK_EQ(vg->tbuf[0], a);
    CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_ALLOC], saved_loss.by_reason[FOL_LOST_ALLOC] + 1u);
  }
  CHECK_EQ(cnf_vg_subterms(s, vg, atom), 6u);
  g_fol_loss = saved_loss;
  VtEnt entry = {.id = 7u};
  u32 nh = 0u;
  start_fault(0u);
  cnf_vg_hit(vg, &entry);
  cnf_vg_hit(vg, &entry);
  VtEnt *hits = cnf_vg_snap(vg, &nh);
  CHECK_EQ(stop_fault(), 1u);
  CHECK(hits == NULL && nh == 0u);
  free(hits);
  CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_ALLOC], saved_loss.by_reason[FOL_LOST_ALLOC] + 1u);
  vg->n_hit = 0u;
  cnf_vg_hit(vg, &entry);
  start_fault(0u);
  hits = cnf_vg_snap(vg, &nh);
  CHECK_EQ(stop_fault(), 1u);
  CHECK(hits == NULL && nh == 0u);
  free(hits);
  CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_ALLOC], saved_loss.by_reason[FOL_LOST_ALLOC] + 2u);
  hits = cnf_vg_snap(vg, &nh);
  CHECK(hits != NULL && nh == 1u && hits[0].id == 7u);
  free(hits);
  u32 vars[] = {0u};
  FolSubst sub = {{atom}};
  // Isolate failure of the flat buffer from the term age index.
  CHECK(cnf_vg_tid(vg, atom) != ~0u);
  cnf_vg_ren_reset(vg);
  start_fault(0u);
  CHECK(!cnf_vg_tuple(vg, vars, 1u, 0u, &sub));
  CHECK_EQ(stop_fault(), 1u);
  CHECK_EQ(vg->n_flat, 0u);
  cnf_vg_ren_reset(vg);
  CHECK(cnf_vg_tuple(vg, vars, 1u, 0u, &sub));
  CHECK(vg->n_flat > 4u);
  g_fol_loss = saved_loss;
  cnf_free(s);
}

static void count_vgen_hit(void *ctx, const VtEnt *entry) {
  u32 *count = ctx;
  CHECK_EQ(entry->id, 7u);
  (*count)++;
}

static size_t vgen_tree_attempt(size_t fault, u8 term, u8 siblings) {
  void (*insert)(FolVt *, VtTree *, Term, VtEnt) = term ? fol_vt_insert_term : fol_vt_insert_lit;
  void (*unify)(FolVt *, VtTree *, Term, VtHit, void *) = term ? fol_vt_unify_term : fol_vt_unify_lit;
  void (*erase)(FolVt *, VtTree *, Term, u64, u32, u32, u32) = term ? fol_vt_remove_term : fol_vt_remove_lit;
  FolLoss saved_loss = g_fol_loss;
  Term atom = f(term_new_ctr(3u, NULL, 0u));
  VtTree tree = {VT_NONE, 0u};
  track_allocs = 1;
  FolVt *vt = fault_calloc(1u, sizeof(FolVt));
  CHECK(vt != NULL);
  if (vt == NULL) {
    track_allocs = 0;
    return 0u;
  }
  for (u32 i = 0u; i < siblings; i++) {
    Term sibling = f(term_new_ctr(4u + i, NULL, 0u));
    insert(vt, &tree, sibling, (VtEnt){.num = i + 1u, .id = i});
  }
  start_fault(fault);
  insert(vt, &tree, atom, (VtEnt){.id = 7u});
  size_t total = stop_fault();
  u32 hits = 0u;
  if (fault == SIZE_MAX) {
    CHECK(!vt->mutation_failed);
    unify(vt, &tree, atom, count_vgen_hit, &hits);
    CHECK_EQ(hits, 1u);
    CHECK_EQ(g_fol_loss.total, saved_loss.total);
  } else {
    CHECK(vt->mutation_failed);
    CHECK_EQ(g_fol_loss.by_reason[FOL_LOST_ALLOC], saved_loss.by_reason[FOL_LOST_ALLOC] + 1u);
    start_fault(SIZE_MAX);
    unify(vt, &tree, atom, count_vgen_hit, &hits);
    insert(vt, &tree, atom, (VtEnt){.id = 7u});
    erase(vt, &tree, atom, 0u, 7u, 0u, 0u);
    CHECK_EQ(stop_fault(), 0u);
    CHECK_EQ(hits, 0u);
  }
  fol_vt_free(vt);
  CHECK_EQ(live_allocs, 0u);
  track_allocs = 0;
  g_fol_loss = saved_loss;
  return total;
}

static void test_vgen_tree_refusal(void) {
  TEST_BEGIN("atp recover/VGen tree mutation refusal and cleanup");
  // The fourth distinct top moves the inline children to a sorted array.
  for (u8 siblings = 0u; siblings <= 3u; siblings += 3u) {
    for (u8 term = 0u; term < 2u; term++) {
      size_t total = vgen_tree_attempt(SIZE_MAX, term, siblings);
      CHECK(total > 1u);
      for (size_t i = 0u; i < total; i++) {
        CHECK_EQ(vgen_tree_attempt(i, term, siblings), i + 1u);
      }
      CHECK_EQ(vgen_tree_attempt(SIZE_MAX, term, siblings), total);
      printf("VGen %s tree with %u siblings checked %zu insertion refusal points\n",
             term ? "term" : "literal", siblings, total);
    }
  }
}

static size_t split_forecast_attempt(size_t fault) {
  CnfState *s = cnf_init(16u);
  CHECK(s != NULL);
  if (s == NULL) {
    return 0u;
  }
  cnf_set_vq(s, 2u);
  cnf_set_lrs(s, 1u);
  s->lrs_joint = 2u;
  CnfSqCfg sl = {.on = 1u, .layered = 1u};
  CHECK(cnf_set_split_queues(s, NULL, &sl, NULL));
  for (u32 i = 0u; i < 6u; i++) {
    cnf_set_queue_sine(s, (u8)(i & 1u));
    FolClause *c = fol_clause_new(1u);
    c->lits[0].atom = f(term_new_ctr(20u + i, NULL, 0u));
    c->lits[0].sign = 0u;
    CHECK_EQ(cnf_add_clause(s, c), i);
  }
  CHECK(cnf_sq_flush(s));
  track_allocs = 1;
  start_fault(fault);
  cnf_lrs_tick(s, 1u);
  size_t total = stop_fault();
  CHECK(cnf_lrs_limited(s) == (fault == SIZE_MAX));
  if (fault != SIZE_MAX) {
    CHECK(s->sq->sim.leaf == NULL);
    CHECK(s->sq->leaf[0].a.order == NULL);
    CHECK(s->sq->leaf[1].w.order == NULL);
    cnf_lrs_tick(s, 1u);
    CHECK(cnf_lrs_limited(s));
  }
  CHECK_EQ(s->lrs_dropped, 0u);
  cnf_set_lrs(s, 0u);
  fault_free(s->lrs_marks);
  s->lrs_marks = NULL;
  s->lrs_marks_cap = 0u;
  CHECK_EQ(live_allocs, 0u);
  track_allocs = 0;
  CHECK_EQ(cnf_pop_passive(s), 0u);
  cnf_free(s);
  return total;
}

static void test_split_forecast_refusal(void) {
  TEST_BEGIN("atp recover/split forecast leaves the queues usable");
  size_t total = split_forecast_attempt(SIZE_MAX);
  CHECK(total > 2u);
  for (size_t i = 0u; i < total; i++) {
    CHECK_EQ(split_forecast_attempt(i), i + 1u);
  }
}

int main(void) {
  thvm_init();
  prove_after_failure();
  TEST_BEGIN("atp recover/initialization");
  size_t total = init_attempt(SIZE_MAX);
  CHECK(total > 1);
  for (size_t i = 0; i < total; i++) {
    CHECK_EQ(init_attempt(i), i + 1);
    prove_after_failure();
  }
  test_growth("atp recover/rule growth", grow_rules);
  test_growth("atp recover/queue growth", grow_queue);
  test_growth("atp recover/queue payload replacement", replace_pair);
  test_goal_storage();
  test_packed_trace_and_reset();
  test_vgen_capacity();
  test_vgen_startup();
  test_vgen_scratch();
  test_vgen_pack_refusal();
  test_fd_record_refusal();
  test_fd_record_growth();
  test_vgen_tid_refusal();
  test_vgen_rewrite_refusal();
  test_vgen_tree_refusal();
  test_split_forecast_refusal();
#ifdef THVM_ATPFT_RULES
  test_growth("atp recover/flatterm scratch growth", grow_scratch);
  test_growth("atp recover/flatterm block growth", grow_blocks);
#endif
  TEST_REPORT();
}
