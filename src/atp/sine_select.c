typedef struct {
  const u32 *offsets;
  const u32 *symbols;
  const u8  *seeds;
  u32        count;
  u32        symbol_count;
} AtpSineInput;

typedef struct {
  float tolerance;
  u32   depth;
  u32   generality;
  u8    included_only;
  u8    goal_guess;   // Vampire's gtg: 0 off, 1 all, 2 exists_top, 3 exists_all, 4 exists_sym, 5 position
} AtpSineOptions;

typedef struct {
  u32 unit;
  u32 next;
} AtpSineEdge;

// Each unit lists each symbol once. The generality threshold and the
// tolerance both admit triggers, as in Vampire 5.0.1 Shell/SineUtils.cpp.
// depth, when given, receives the round that selected each unit (0 for
// the seeds and the units without symbols). Symbol levels start at one
// when a frontier first scans them. The bound includes the final round marker.
static int atp_sine_select_depths(const AtpSineInput *in, AtpSineOptions opts, u8 *selected,
                                 u32 *depth_of, u8 *symbol_levels, u8 *bound,
                                 int (*stop)(void *), void *context) {
  u32 *generality   = calloc(in->symbol_count, sizeof(u32));
  u32 *heads        = calloc(in->symbol_count, sizeof(u32));
  u32 *queue        = malloc((size_t)in->count * sizeof(u32));
  AtpSineEdge *edge = malloc((size_t)in->offsets[in->count] * sizeof(AtpSineEdge));
  int ok = 0;
  if ((!generality || !heads) && in->symbol_count != 0) {
    goto done;
  }
  if ((!queue && in->count != 0) || (!edge && in->offsets[in->count] != 0)) {
    goto done;
  }
  memset(selected, 0, in->count);
  if (symbol_levels != NULL && in->symbol_count != 0u) {
    memset(symbol_levels, 0, in->symbol_count);
  }
  for (u32 p = 0; p < in->offsets[in->count]; p++) {
    if ((p & 255u) == 0 && stop && stop(context)) {
      goto done;
    }
    generality[in->symbols[p]]++;
  }
  u32 tail = 0;
  for (u32 unit = 0; unit < in->count; unit++) {
    if ((unit & 255u) == 0 && stop && stop(context)) {
      goto done;
    }
    u32 start = in->offsets[unit];
    u32 end   = in->offsets[unit + 1];
    if (in->seeds[unit] || start == end) {
      selected[unit] = 1u;
      queue[tail++] = unit;
      if (depth_of != NULL) {
        depth_of[unit] = 0u;
      }
      continue;
    }
    u32 rarest = UINT32_MAX;
    for (u32 p = start; p < end; p++) {
      u32 count = generality[in->symbols[p]];
      if (count < rarest) {
        rarest = count;
      }
    }
    float limit = (float)rarest * opts.tolerance;
    for (u32 p = start; p < end; p++) {
      u32 symbol = in->symbols[p];
      u32 count  = generality[symbol];
      if (opts.tolerance < 0.0f || count <= opts.generality || (float)count <= limit) {
        edge[p] = (AtpSineEdge){unit, heads[symbol]};
        heads[symbol] = p + 1u;
      }
    }
  }
  u32 head = 0;
  u32 visits = 0;
  u32 depth = 0;
  for (; head < tail && (opts.depth == 0 || depth < opts.depth); depth++) {
    u8 raw_level = depth < UINT8_MAX ? (u8)(depth + 1u) : UINT8_MAX;
    u32 frontier = tail;
    while (head < frontier) {
      u32 unit = queue[head++];
      for (u32 p = in->offsets[unit]; p < in->offsets[unit + 1]; p++) {
        u32 symbol = in->symbols[p];
        if (symbol_levels != NULL && symbol_levels[symbol] == 0u) {
          symbol_levels[symbol] = raw_level;
        }
        u32 next = heads[symbol];
        heads[symbol] = 0;
        while (next != 0) {
          if ((visits++ & 255u) == 0 && stop && stop(context)) {
            goto done;
          }
          AtpSineEdge e = edge[next - 1u];
          if (!selected[e.unit]) {
            selected[e.unit] = 1u;
            queue[tail++] = e.unit;
            if (depth_of != NULL) {
              depth_of[e.unit] = depth + 1u;
            }
          }
          next = e.next;
        }
      }
    }
  }
  if (bound != NULL) {
    *bound = depth == 0u ? 2u : depth < UINT8_MAX ? (u8)(depth + 1u) : UINT8_MAX;
  }
  ok = 1;
done:
  free(edge);
  free(queue);
  free(heads);
  free(generality);
  return ok;
}

fn int atp_sine_select(const AtpSineInput *in, AtpSineOptions opts, u8 *selected,
                       int (*stop)(void *), void *context) {
  return atp_sine_select_depths(in, opts, selected, NULL, NULL, NULL, stop, context);
}
