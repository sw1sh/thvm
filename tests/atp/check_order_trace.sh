#!/usr/bin/env bash
set -euo pipefail
# Every generated equality must lead to the final contradiction.
awk '
  /^cnf\(lo/ {
    id = $1
    sub(/^cnf\(/, "", id)
    sub(/,$/, "", id)
    if (id != "lo_end") {
      formula = $0
      sub(/^cnf\(lo[0-9]+, plain, /, "", formula)
      sub(/, inference\(.*/, "", formula)
      if (formula in seen) { print "Repeated equality", id, seen[formula]; exit 1 }
      seen[formula] = id
    }
    deps = $0
    sub(/^.*\[/, "", deps)
    sub(/\].*$/, "", deps)
    count = split(deps, parent, /, */)
    if ($0 ~ /inference\(instantiate,/) { instance[id] = 1 }
    if ($0 ~ /inference\(rw,/ && (parent[2] in instance)) {
      print "Redundant rule instance", parent[2]
      exit 1
    }
    for (j = 1; j <= count; j++) {
      if (parent[j] ~ /^lo[0-9]+$/) {
        if (!(parent[j] in emitted)) { exit 1 }
        delete pending[parent[j]]
      }
    }
    if (id == "lo_end") { done = 1 } else {
      emitted[id] = 1
      pending[id] = 1
    }
  }
  END {
    if (!done) { exit 1 }
    for (id in pending) { print "Unused proof row", id; exit 1 }
  }
' "$1"
