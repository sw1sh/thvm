% Satisfiable at size 2, where the check of the record below as written
% binds 2^24 tuples for a conjunction of 32 parts, past FMB_EVAL_BUDGET;
% miniscoped (fmb_eval_mini), each part binds only its own two variables.
fof(two, axiom, a != b).
fof(wide, axiom, ! [X1, X2, X3, X4, X5, X6, X7, X8, X9, X10, X11, X12, X13, X14, X15, X16] : ! [Y1, Y2, Y3, Y4, Y5, Y6, Y7, Y8] : (q(X1, Y2) & q(X1, Y5) & q(X2, Y3) & q(X2, Y6) & q(X3, Y4) & q(X3, Y7) & q(X4, Y5) & q(X4, Y8) & q(X5, Y6) & q(X5, Y1) & q(X6, Y7) & q(X6, Y2) & q(X7, Y8) & q(X7, Y3) & q(X8, Y1) & q(X8, Y4) & q(X9, Y2) & q(X9, Y5) & q(X10, Y3) & q(X10, Y6) & q(X11, Y4) & q(X11, Y7) & q(X12, Y5) & q(X12, Y8) & q(X13, Y6) & q(X13, Y1) & q(X14, Y7) & q(X14, Y2) & q(X15, Y8) & q(X15, Y3) & q(X16, Y1) & q(X16, Y4))).
