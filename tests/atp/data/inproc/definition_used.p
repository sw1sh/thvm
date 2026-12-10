% A definition the goal uses: tp_fof_load's unused definition pass reads it
% (fof_drop_unused_defs_ueq) and keeps it.  Its variable tables outlive the
% call; one process solving this twice (tests/atp/inproc_repeat.sh) writes
% them again after the first solve's allocator was reset.
fof(def, axiom, ![X]: (p(X) <=> q(X))).
fof(fact, axiom, q(a)).
fof(goal, conjecture, p(a)).
