% An axiom equivalent to $false: its clause ~ok(triple(U,V,bad)) | $false
% says ~ok(triple(U,V,bad)).  The clausal lanes read $false as an atom, so
% before they dropped the false literal they saturated without a proof
% (SWV397+1 of TPTP, which Vampire proves in 8 activations).
fof(a40, axiom, ![U,V]: (ok(triple(U,V,bad)) <=> $false)).
fof(a31, axiom, ![U,V,W,X]: (~contains_slb(V,X) => remove_cpq(triple(U,V,W),X) = triple(U,V,bad))).
fof(goal, conjecture, ![U,V,W,X]: (ok(remove_cpq(triple(U,V,W),X)) => contains_slb(V,X))).
