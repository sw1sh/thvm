// Search one part of a proof at a time. A cut splits the rows. The part
// behind the cut may use every law in front of it at no cost. The part in
// front has to prove the laws that the other part cites. The rows left out
// stay as laws taken as given, one step each, which only the row itself can
// quote. Any pass can then work on the smaller proof.
static Chain    part_saved[MAX];
static int      part_rows, part_cut;
static uint32_t part_seed;

static void part_options(const char *arg) {
  int used = 0;
  require(sscanf(arg, "--part=%d,%d,%u%n", &part_cut, &part_behind, &part_seed, &used) == 3 &&
          !arg[used] && part_cut >= 0 && (part_behind == 0 || part_behind == 1));
}

// Keep the statement of a row and quote it as its own proof. Rare letters
// keep it apart from the terms of every other row.
static void part_quote(Chain *c, int rare) {
  c->t[1] = c->t[c->n];
  c->n = c->rule[1] = 1;
  for (int j = 0; j < 2; j++) {
    for (int i = 0; rare && i < c->t[j].n; i++) {
      Byte v = c->t[j].s[i];
      c->t[j].s[i] = v ? FRESH - v : 0;
    }
    given[givens][j] = c->t[j];
  }
  givens++;
}

// Laws in front of the cut become G rows, or U rows if the part behind it
// cites them. Neither can be dropped or inlined, just like the targets.
static void part_split(void) {
  uint64_t used = 0;
  require(part_cut > 1 && part_cut < count - 1);
  copy_walk(part_saved, proof, count);
  part_rows = count;
  part_on = 1;
  if (part_behind) {
    for (int h = 2; h <= part_cut; h++) {
      int lemma = *proof[h].name == 'L';
      if (lemma) {
        snprintf(proof[h].name, sizeof(proof[h].name), "G%u", (unsigned)h);
      }
      part_quote(proof + h, lemma);
    }
    return;
  }
  int n = part_cut + 1;
  for (int h = n; h < count; h++) {
    for (int j = 1; j <= proof[h].n; j++) {
      used |= UINT64_C(1) << abs(proof[h].rule[j]);
    }
  }
  for (int h = 2; h <= part_cut; h++) {
    if (*proof[h].name == 'L' && used >> h & 1) {
      snprintf(proof[h].name, sizeof(proof[h].name), "U%u", (unsigned)h);
    }
  }
  for (int h = part_cut + 1; h < count; h++) {
    if (*proof[h].name == 'T') {
      if (n != h) {
        copy_chain(proof + n, proof + h);
      }
      part_quote(proof + n++, 0);
    }
  }
  count = n;
}

// Append a row and look up its citations again.
static void part_append(const Chain *r, const int *map) {
  Chain *c = proof + count;
  require(count + 1 < MAX);
  copy_chain(c, r);
  for (int j = 1; j <= r->n; j++) {
    const Term *a = r->t + j - 1, *b = r->t + j;
    int         s = map[abs(r->rule[j])];
    s = s && valid(a, b, s) ? s : s && valid(a, b, -s) ? -s : face(a, b, count);
    require(s);
    c->rule[j] = s;
  }
  count++;
}

// Put the rows that were left out back around the new ones.
static void part_restore(void) {
  static Chain now[MAX];
  int          n = count, map[MAX] = {0, 1}, where[MAX] = {0, 1};
  part_on = givens = 0;
  copy_walk(now, proof, n);
  count = 2;
  if (part_behind) {
    copy_walk(proof, part_saved, part_cut + 1);
    count = part_cut + 1;
  }
  for (int i = 2; i < n; i++) {
    const Chain *r = now + i;
    int          old = 0;
    if (*r->name == 'G' || *r->name == 'U') {
      old = atoi(r->name + 1);
    } else if (*r->name == 'T') {
      for (old = 2; strcmp(part_saved[old].name, r->name); old++) {
      }
    }
    if (old && (old <= part_cut) == part_behind) {
      map[i] = part_behind ? old : 0;
      continue;
    }
    map[i] = where[old] = count;
    part_append(r, map);
  }
  where[0] = 0;
  for (int h = part_cut + 1; !part_behind && h < part_rows; h++) {
    where[h] = count;
    part_append(part_saved + h, where);
  }
  for (int i = 2; i < count; i++) {
    if (*proof[i].name != 'T') {
      snprintf(proof[i].name, sizeof(proof[i].name), "L%u", (unsigned)i);
    }
  }
  check_chains();
  compact(0);
  erase_loops();
  check_problem();
}

// Put the rows in a random order that keeps every law in front of its
// citations and the targets in sequence. Then a cut can fall anywhere.
static void part_shuffle(void) {
  static Chain old[MAX];
  uint32_t     x = part_seed * 2654435761u | 1u;
  int          map[MAX] = {0, 1}, n = 2;
  uint64_t     done = 3;
  copy_walk(old, proof, count);
  while (n < count) {
    int ready[MAX], m = 0, target = 0;
    for (int h = 2; h < count; h++) {
      if (done >> h & 1) {
        continue;
      }
      int ok = 1, goal = *old[h].name == 'T';
      for (int j = 1; j <= old[h].n; j++) {
        ok &= done >> abs(old[h].rule[j]) & 1;
      }
      if (ok && !(goal && target)) {
        ready[m++] = h;
      }
      target |= goal;
    }
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    int h = ready[x % m];
    done |= UINT64_C(1) << h;
    map[h] = n;
    copy_chain(proof + n, old + h);
    for (int j = 1; j <= old[h].n; j++) {
      int r = old[h].rule[j];
      proof[n].rule[j] = r < 0 ? -map[-r] : map[r];
    }
    n++;
  }
  check_chains();
}

static void part_begin(void) {
  if (part_seed) {
    part_shuffle();
  }
  if (part_cut) {
    part_split();
  }
}
