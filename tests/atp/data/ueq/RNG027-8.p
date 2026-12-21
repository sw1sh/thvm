%--------------------------------------------------------------------------
% File     : RNG027-8 : TPTP v10.0.0. Released v1.0.0.
% Domain   : Ring Theory (Alternative)
% Problem  : Right Moufang identity
% Version  : [Ste87] (equality) axioms.
% Refs     : [Ste87] Stevens (1987), Some Experiments in Nonassociative Rin
%          : [Ste88] Stevens (1988), Challenge Problems from Nonassociative
% Source   : [Ste87]
% Status   : Unsatisfiable
% SPC      : CNF_UNS_RFO_PEQ_UEQ
% Comments : The axioms of Axioms/RNG003-0.ax are inlined.
%--------------------------------------------------------------------------
cnf(left_additive_identity,axiom,
    add(additive_identity,X) = X ).
cnf(right_additive_identity,axiom,
    add(X,additive_identity) = X ).
cnf(left_multiplicative_zero,axiom,
    multiply(additive_identity,X) = additive_identity ).
cnf(right_multiplicative_zero,axiom,
    multiply(X,additive_identity) = additive_identity ).
cnf(left_additive_inverse,axiom,
    add(additive_inverse(X),X) = additive_identity ).
cnf(right_additive_inverse,axiom,
    add(X,additive_inverse(X)) = additive_identity ).
cnf(additive_inverse_additive_inverse,axiom,
    additive_inverse(additive_inverse(X)) = X ).
cnf(distribute1,axiom,
    multiply(X,add(Y,Z)) = add(multiply(X,Y),multiply(X,Z)) ).
cnf(distribute2,axiom,
    multiply(add(X,Y),Z) = add(multiply(X,Z),multiply(Y,Z)) ).
cnf(commutativity_for_addition,axiom,
    add(X,Y) = add(Y,X) ).
cnf(associativity_for_addition,axiom,
    add(X,add(Y,Z)) = add(add(X,Y),Z) ).
cnf(right_alternative,axiom,
    multiply(multiply(X,Y),Y) = multiply(X,multiply(Y,Y)) ).
cnf(left_alternative,axiom,
    multiply(multiply(X,X),Y) = multiply(X,multiply(X,Y)) ).
cnf(associator,axiom,
    associator(X,Y,Z) = add(multiply(multiply(X,Y),Z),additive_inverse(multiply(X,multiply(Y,Z)))) ).
cnf(commutator,axiom,
    commutator(X,Y) = add(multiply(Y,X),additive_inverse(multiply(X,Y))) ).
cnf(prove_right_moufang,negated_conjecture,
    associator(x,multiply(x,y),z) != multiply(associator(x,y,z),x) ).
%--------------------------------------------------------------------------
