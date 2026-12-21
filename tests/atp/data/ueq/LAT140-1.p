%------------------------------------------------------------------------------
% File     : LAT140-1 : TPTP v10.0.0. Released v3.1.0.
% Domain   : Lattice Theory
% Problem  : Huntington equation H21 implies H2
% Version  : [McC05] (equality) axioms : Especial.
% Refs     : [McC05] McCune (2005), Email to Geoff Sutcliffe
% Source   : [McC05]
% Status   : Unsatisfiable
% SPC      : CNF_UNS_RFO_PEQ_UEQ
% Comments : The axioms of Axioms/LAT001-0.ax are inlined.
%------------------------------------------------------------------------------
cnf(idempotence_of_meet,axiom,
    meet(X,X) = X ).
cnf(idempotence_of_join,axiom,
    join(X,X) = X ).
cnf(absorption1,axiom,
    meet(X,join(X,Y)) = X ).
cnf(absorption2,axiom,
    join(X,meet(X,Y)) = X ).
cnf(commutativity_of_meet,axiom,
    meet(X,Y) = meet(Y,X) ).
cnf(commutativity_of_join,axiom,
    join(X,Y) = join(Y,X) ).
cnf(associativity_of_meet,axiom,
    meet(meet(X,Y),Z) = meet(X,meet(Y,Z)) ).
cnf(associativity_of_join,axiom,
    join(join(X,Y),Z) = join(X,join(Y,Z)) ).
cnf(equation_H21,axiom,
    join(meet(X,Y),meet(X,Z)) = meet(X,join(meet(Y,join(X,meet(Y,Z))),meet(Z,join(X,Y)))) ).
cnf(prove_H2,negated_conjecture,
    meet(a,join(b,meet(a,c))) != meet(a,join(b,meet(c,join(meet(a,join(b,c)),meet(b,c))))) ).
%------------------------------------------------------------------------------
