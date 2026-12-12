%------------------------------------------------------------------------------
% File     : release_leaf.p
% Domain   : Typed first-order (TF0)
% Problem  : A relation compatible with m on the left
% English  : If r(X,Y) implies r(m(X,Z),m(Y,Z)), then r(A,B) implies
%            r(m(A,C),m(B,C)).
% Status   : Theorem
% Comments : The Horn release derives r(m(sk0,V0),m(sk1,V0)) = true from
%            the conjecture's hypothesis, so the proof cites a unit that
%            holds Skolem constants and a variable.
%------------------------------------------------------------------------------
tff(s_type, type, s: $tType).
tff(r_decl, type, r: (s * s) > $o).
tff(m_decl, type, m: (s * s) > s).
tff(compat, axiom, ![X: s, Y: s, Z: s]: (r(X,Y) => r(m(X,Z),m(Y,Z)))).
tff(goal, conjecture, ![A: s, B: s, C: s]: (r(A,B) => r(m(A,C),m(B,C)))).
%------------------------------------------------------------------------------
