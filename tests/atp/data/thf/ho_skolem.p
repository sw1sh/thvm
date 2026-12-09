%------------------------------------------------------------------------------
% File     : ho_skolem.p
% Domain   : Higher-order (TH0)
% Problem  : A total relation has a choice function (SYN996^1)
% Status   : Theorem
% Comments : The witness of F is the Skolem function of the antecedent.  The
%            clausal Skolemization of the plain encoding makes it a
%            first-order symbol, no value of F's sort, so the plain encoding
%            gives up; the higher-order Skolemization
%            (THVM_ATP_THF_PARTIAL) makes it a term F can take.
%------------------------------------------------------------------------------
thf(r_type, type, r: $i > $i > $o).
thf(goal, conjecture,
    (! [X: $i] : ? [Y: $i] : (r @ X @ Y))
 => (? [F: $i > $i] : ! [X: $i] : (r @ X @ (F @ X)))).
%------------------------------------------------------------------------------
