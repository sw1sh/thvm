fof(wide,axiom,(p(a) | q(a) | r(a))).
fof(narrow,axiom,![X]: (p(X) | q(X))).
fof(deny_r,axiom,~r(a)).
fof(pair,axiom,(s(a) | t(a))).
fof(single,axiom,s(a)).
fof(deny_t,axiom,~t(a)).
fof(deny_q,axiom,~q(a)).
fof(goal,conjecture,p(a)).
