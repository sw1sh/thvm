%------------------------------------------------------------------------------
% File     : LAT147-1 : TPTP v10.0.0. Released v3.1.0.
% Domain   : Lattice Theory
% Problem  : Huntington equation H34 implies H45
% Version  : [McC05] (equality) axioms : Especial.
% Refs     : [McC05] McCune (2005), Email to Geoff Sutcliffe
% Source   : [McC05]
% Status   : Unsatisfiable
% SPC      : CNF_UNS_RFO_PEQ_UEQ
% Comments : The lattice axioms of Axioms/LAT001-0.ax are inlined.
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

cnf(equation_H34,axiom,
    meet(X,join(Y,meet(Z,U))) = meet(X,join(Y,meet(Z,join(Y,meet(U,join(Y,Z)))))) ).

cnf(prove_H45,negated_conjecture,
    meet(a,meet(b,join(c,meet(a,d)))) != meet(a,meet(b,join(c,meet(d,join(a,meet(b,c)))))) ).
%------------------------------------------------------------------------------
