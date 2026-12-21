%--------------------------------------------------------------------------
% File     : GRP196-1 : TPTP v10.0.0. Released v2.2.0.
% Domain   : Group Theory (Semigroups)
% Problem  : In semigroups, xyyy=yyyx implies (ab)^9 = a^9 b^9.
% Version  : [MP96] (equality) axioms.
% Refs     : [McC98] McCune (1998), Email to G. Sutcliffe
%          : [MP96]  McCune & Padmanabhan (1996), Automated Deduction in Eq
%          : [McC95] McCune (1995), Four Challenge Problems in Equational L
% Source   : [McC98]
% Status   : Unsatisfiable
% SPC      : CNF_UNS_RFO_PEQ_UEQ
% Comments : The axioms of Axioms/GRP008-0.ax are inlined.
%--------------------------------------------------------------------------
cnf(associativity_of_multiply,axiom,
    multiply(multiply(X,Y),Z) = multiply(X,multiply(Y,Z)) ).
cnf(condition,hypothesis,
    multiply(X,multiply(Y,multiply(Y,Y))) = multiply(Y,multiply(Y,multiply(Y,X))) ).
cnf(prove_this,negated_conjecture,
    multiply(a,multiply(b,multiply(a,multiply(b,multiply(a,multiply(b,multiply(a,multiply(b,multiply(a,multiply(b,multiply(a,multiply(b,multiply(a,multiply(b,multiply(a,multiply(b,multiply(a,b))))))))))))))))) != multiply(a,multiply(a,multiply(a,multiply(a,multiply(a,multiply(a,multiply(a,multiply(a,multiply(a,multiply(b,multiply(b,multiply(b,multiply(b,multiply(b,multiply(b,multiply(b,multiply(b,b))))))))))))))))) ).
%--------------------------------------------------------------------------
