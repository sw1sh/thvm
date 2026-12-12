static int pc_thf_type_instance(const PcStep *step) {
  if (step->rule != R_INPUT || step->role != PC_ROLE_AXIOM || step->open_fof ||
      step->thf_info == NULL || strlen(step->thf_info) > TH_ORIGINAL_MAX_BYTES) {
    return 0;
  }
  const char *text = step->thf_info;
  PcGt *info = pc_gt_parse(&text, 0);
  int valid = info != NULL && *pc_gt_ws(text) == '\0' && info->is_list && !info->lossy &&
              info->nkid == 1 && pc_gt_thf_atom(info->kid[0], "type_instantiation");
  pc_gt_free(info);
  return valid;
}

static int pc_thf_rankone_proof(void) {
  if (pc_nstep > PC_THF_HELPER_STEPS || pc_nskipped) {
    return 0;
  }
  for (int i = 0; i < pc_nstep; i++) {
    if (pc_thf_type_instance(&pc_steps[i])) {
      return 1;
    }
  }
  return 0;
}

// Index the schema cited by each source record. This check grants no
// leaf authentication before the instance and its erasure are checked.
static int pc_thf_rankone_citations(const ThOriginalIndex *index) {
  int leaves = 0, instances = 0, conjectures = 0;
  for (int i = 0; i < pc_nstep; i++) {
    const PcStep *step = &pc_steps[i];
    if (step->rule != R_INPUT || step->src_file[0] == '\0') {
      continue;
    }
    int instance = pc_thf_type_instance(step);
    int conjecture = step->role == PC_ROLE_CONJ;
    const char *role = conjecture ? "conjecture" : step->erased_hypothesis ? "hypothesis" : "axiom";
    const char *name = step->erased_long_name != NULL ? step->erased_long_name : step->src_name;
    const ThOriginal *source = NULL;
    for (int j = 0; j < index->count; j++) {
      if (!strcmp(index->records[j].tag, name)) {
        source = &index->records[j];
        break;
      }
    }
    if ((!step->exact_fof_file && !instance && step->erased_long_name == NULL) || (step->thf_info != NULL && !instance) ||
        (step->role != PC_ROLE_AXIOM && !conjecture && !step->erased_hypothesis) ||
        step->open_fof || strcmp(step->src_file, pc_prob_directive) || source == NULL ||
        source->formula == NULL || strcmp(source->role, role) ||
        (!conjecture && (source->formula->k == THK_TYPE_ALL) != instance)) {
      pc_thf_trace("PCDBG TH1 original citation refused: %s\n", step->name);
      return 0;
    }
    leaves++;
    conjectures += conjecture;
    instances += instance;
  }
  if (conjectures != 1 || instances == 0) {
    return 0;
  }
  pc_thf_trace("PCDBG TH1 source citations indexed: %d leaves, %d type instantiation%s\n",
               leaves, instances, instances == 1 ? "" : "s");
  return 1;
}
