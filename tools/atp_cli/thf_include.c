// The typed proof and finite-model readers must see the complete
// source. Restrict this path to a small list of whole-file includes.
enum { THF_FLAT_INCLUDES = 4 };

static int thf_include_piece(const char *text) {
  for (const char *p = text; *p != '\0'; p++) {
    if (isspace((unsigned char)*p)) {
      continue;
    }
    if (*p == '%') {
      p = strchr(p, '\n');
      if (p == NULL) {
        return 1;
      }
      continue;
    }
    if (p[0] == '/' && p[1] == '*') {
      p = strstr(p + 2, "*/");
      if (p == NULL) {
        return 0;
      }
      p++;
      continue;
    }
    if (strncmp(p, "thf", 3u) != 0 || *tp_skip_blank(p + 3) != '(' ||
        (p = tp_record_end(p)) == NULL) {
      return 0;
    }
  }
  return 1;
}

// Only a leading list of whole includes followed by THF records is in
// this profile. The indexed reader rejects any nested or mixed record.
static int thf_include_text(const char *text, const char *path, char *out, size_t limit,
                            int *recognized, int allow_empty) {
  TpInclude includes[THF_FLAT_INCLUDES];
  int count = 0;
  int whole = 1;
  const char *body = tp_skip_blank(text);
  while (tp_is_include(body)) {
    if (count == THF_FLAT_INCLUDES) {
      return 0;
    }
    TpInclude *inc = &includes[count++];
    const char *end = tp_include_parse(body, inc);
    if (end == NULL) {
      return 0;
    }
    whole &= !inc->sel;
    tp_include_free(inc);
    if (*end != '.') {
      return 0;
    }
    body = tp_skip_blank(end + 1);
  }
  if (count == 0 || ((!allow_empty || *body) &&
      (strncmp(body, "thf", 3u) != 0 || *tp_skip_blank(body + 3) != '('))) {
    return 0;
  }
  *recognized = 1;
  if (!whole) {
    return 0;
  }
  size_t used = 0u;
  for (int i = 0; i < count; i++) {
    if (used == limit) {
      return 0;
    }
    size_t length = 0u;
    char *file = tp_resolve_include_limited(path, includes[i].file, &length,
                                          limit - used - 1u);
    if (file == NULL || memchr(file, '\0', length) != NULL || !thf_include_piece(file)) {
      free(file);
      return 0;
    }
    memcpy(out + used, file, length);
    free(file);
    used += length;
    out[used++] = '\n';
  }
  size_t length = strlen(body);
  if (length > limit - used || !thf_include_piece(body)) {
    return 0;
  }
  memcpy(out + used, body, length + 1u);
  return 1;
}

static const char *thf_flat_source(char *text, const char *path, char *out, size_t limit) {
  tp_blank_comments(text);
  const char *body = tp_skip_blank(text);
  if (!tp_is_include(body)) {
    return body;
  }
  int included = 0;
  return thf_include_text(body, path, out, limit, &included, 1) ? out : NULL;
}
