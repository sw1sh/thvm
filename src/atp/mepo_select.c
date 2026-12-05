typedef struct {
  u32    frequency;
  double match;
  double miss;
  double relevance;
} AtpMepoSymbol;

typedef struct {
  double score;
  u32    unit;
} AtpMepoRank;

static int atp_mepo_compare(const void *pa, const void *pb) {
  const AtpMepoRank *a = pa;
  const AtpMepoRank *b = pb;
  if (a->score != b->score) {
    return a->score > b->score ? -1 : 1;
  }
  return (a->unit > b->unit) - (a->unit < b->unit);
}

// A bounded, first-order variant of Isabelle's MePo relevance filter.
fn int atp_mepo_select(const AtpSineInput *in, u32 limit, u8 *selected,
                       int (*stop)(void *), void *context) {
  AtpMepoSymbol *symbols = calloc(in->symbol_count, sizeof(*symbols));
  AtpMepoRank *rank = malloc((size_t)in->count * sizeof(*rank));
  int ok = 0;
  if ((symbols == NULL && in->symbol_count != 0) || (rank == NULL && in->count != 0)) {
    goto done;
  }

  memset(selected, 0, in->count);
  u32 visits = 0;
  for (u32 unit = 0; unit < in->count; unit++) {
    u32 start = in->offsets[unit];
    u32 end = in->offsets[unit + 1u];
    selected[unit] = in->seeds[unit] || start == end;
    for (u32 p = start; p < end; p++) {
      if ((visits++ & 255u) == 0 && stop && stop(context)) {
        goto done;
      }
      AtpMepoSymbol *s = &symbols[in->symbols[p]];
      s->frequency++;
      if (in->seeds[unit]) {
        s->relevance = 1.0;
      }
    }
  }
  const double penalty_scale = log(101.0);
  for (u32 i = 0; i < in->symbol_count; i++) {
    if ((i & 255u) == 0 && stop && stop(context)) {
      goto done;
    }
    AtpMepoSymbol *s = &symbols[i];
    if (s->frequency == 0) {
      continue;
    }
    double weight = log1p((double)s->frequency);
    s->match = 1.0 + 2.0 / weight;
    s->miss = s->frequency <= 100 ? weight / penalty_scale : 1.0;
  }

  for (u32 kept = 0; kept < limit;) {
    u32 n = 0;
    for (u32 unit = 0; unit < in->count; unit++) {
      if ((visits++ & 255u) == 0 && stop && stop(context)) {
        goto done;
      }
      if (selected[unit]) {
        continue;
      }
      double match = 0.0, miss = 0.0;
      for (u32 p = in->offsets[unit]; p < in->offsets[unit + 1u]; p++) {
        if ((visits++ & 255u) == 0 && stop && stop(context)) {
          goto done;
        }
        const AtpMepoSymbol *s = &symbols[in->symbols[p]];
        match += s->relevance * s->match;
        miss += (1.0 - s->relevance) * s->miss;
      }
      if (match > 0.0) {
        rank[n++] = (AtpMepoRank){match / (1.0 + match + miss), unit};
      }
    }
    if (n == 0) {
      break;
    }
    qsort(rank, n, sizeof(*rank), atp_mepo_compare);
    u32 batch = limit - kept < 8u ? limit - kept : 8u;
    if (batch > n) {
      batch = n;
    }
    for (u32 i = 0; i < batch; i++) {
      u32 unit = rank[i].unit;
      selected[unit] = 1u;
      for (u32 p = in->offsets[unit]; p < in->offsets[unit + 1u]; p++) {
        if ((visits++ & 255u) == 0 && stop && stop(context)) {
          goto done;
        }
        AtpMepoSymbol *s = &symbols[in->symbols[p]];
        if (s->relevance == 0.0) {
          s->relevance = 0.5;
        }
      }
    }
    kept += batch;
  }
  ok = 1;
done:
  free(rank);
  free(symbols);
  return ok;
}
