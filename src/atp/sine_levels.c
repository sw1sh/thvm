// Vampire's SInE levels (Shell/SineUtils.cpp, SineSelector with
// justForSineLevels, which Shell/Preprocess.cpp:180-190 runs over every
// unit for sine_to_age and sine_level_split_queue, with no depth limit):
// a seed, or a unit without symbols, is level 0; a unit the D-relation
// reaches while the units of level k are processed is level k + 1, up to
// 255; an unreached one keeps 255, Inference's unsigned char default.
// A symbol takes the level of the first frontier that processes it
// (1 for seed symbols, 0 if unseen). On success, bound is Vampire's
// maxSineLevel, which advances once even when the queue starts empty.
// Each output is optional. Tolerance -1 admits every symbol as a trigger.
fn int atp_sine_levels_with_symbols(const AtpSineInput *in, float tolerance, u32 generality,
                                    u8 *level, u8 *symbol_levels, u8 *bound,
                                    int (*stop)(void *), void *context) {
  u8  *selected = malloc(in->count ? in->count : 1u);
  u32 *depth    = level == NULL ? NULL : calloc(in->count ? in->count : 1u, sizeof(u32));
  AtpSineOptions opts = {.tolerance = tolerance, .generality = generality};
  int ok = selected != NULL && (level == NULL || depth != NULL) &&
           atp_sine_select_depths(in, opts, selected, depth, symbol_levels, bound, stop, context);
  for (u32 u = 0; ok && level != NULL && u < in->count; u++) {
    level[u] = !selected[u] ? 255u : depth[u] > 255u ? 255u : (u8)depth[u];
  }
  free(selected);
  free(depth);
  return ok;
}

fn int atp_sine_levels(const AtpSineInput *in, float tolerance, u32 generality, u8 *level,
                       int (*stop)(void *), void *context) {
  return atp_sine_levels_with_symbols(in, tolerance, generality, level, NULL, NULL, stop, context);
}
