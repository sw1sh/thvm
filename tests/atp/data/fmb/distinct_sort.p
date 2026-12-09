% Satisfiable, smallest model of size 70: lt is a strict order (irreflexive,
% transitive) along the chain c1 < c2 < ... < c70, so the constants are distinct.
% No equation occurs, so their sort is fixed at 70 with constant i at
% element i.  One domain climbing a size at a time stops at 64 elements.
fof(irreflexive, axiom, ! [X] : ~ lt(X, X)).
fof(transitive, axiom, ! [X, Y, Z] : ((lt(X, Y) & lt(Y, Z)) => lt(X, Z))).
fof(chain, axiom, (
    lt(c1, c2) & lt(c2, c3) & lt(c3, c4) & lt(c4, c5) & lt(c5, c6) & lt(c6, c7)
  & lt(c7, c8) & lt(c8, c9) & lt(c9, c10) & lt(c10, c11) & lt(c11, c12) & lt(c12, c13)
  & lt(c13, c14) & lt(c14, c15) & lt(c15, c16) & lt(c16, c17) & lt(c17, c18) & lt(c18, c19)
  & lt(c19, c20) & lt(c20, c21) & lt(c21, c22) & lt(c22, c23) & lt(c23, c24) & lt(c24, c25)
  & lt(c25, c26) & lt(c26, c27) & lt(c27, c28) & lt(c28, c29) & lt(c29, c30) & lt(c30, c31)
  & lt(c31, c32) & lt(c32, c33) & lt(c33, c34) & lt(c34, c35) & lt(c35, c36) & lt(c36, c37)
  & lt(c37, c38) & lt(c38, c39) & lt(c39, c40) & lt(c40, c41) & lt(c41, c42) & lt(c42, c43)
  & lt(c43, c44) & lt(c44, c45) & lt(c45, c46) & lt(c46, c47) & lt(c47, c48) & lt(c48, c49)
  & lt(c49, c50) & lt(c50, c51) & lt(c51, c52) & lt(c52, c53) & lt(c53, c54) & lt(c54, c55)
  & lt(c55, c56) & lt(c56, c57) & lt(c57, c58) & lt(c58, c59) & lt(c59, c60) & lt(c60, c61)
  & lt(c61, c62) & lt(c62, c63) & lt(c63, c64) & lt(c64, c65) & lt(c65, c66) & lt(c66, c67)
  & lt(c67, c68) & lt(c68, c69) & lt(c69, c70) )).
