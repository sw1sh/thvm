#include "../../src/thvm.h"

static size_t alloc_count;
static size_t fault_at;
static int inject_fault;

static int allocation_fails(void) {
  return inject_fault && alloc_count++ == fault_at;
}

static void *fault_malloc(size_t size) {
  return allocation_fails() ? NULL : malloc(size);
}

static void *fault_calloc(size_t count, size_t size) {
  return allocation_fails() ? NULL : calloc(count, size);
}

static void *fault_realloc(void *ptr, size_t size) {
  return allocation_fails() ? NULL : realloc(ptr, size);
}

#define malloc fault_malloc
#define calloc fault_calloc
#define realloc fault_realloc
#include "../../src/thvm.c"
#undef malloc
#undef calloc
#undef realloc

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
#ifdef THVM_ATPFT_RULES
  test_growth("atp recover/flatterm scratch growth", grow_scratch);
  test_growth("atp recover/flatterm block growth", grow_blocks);
#endif
  TEST_REPORT();
}
