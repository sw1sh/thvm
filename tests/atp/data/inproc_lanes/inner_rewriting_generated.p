fof(rule,axiom,![X]:(f(X)!=X | r(h(h(h(X)))))).
fof(step,axiom,![Y]:(~r(h(h(h(Y)))) | p(f(Y)))).
fof(link,axiom,f(a)=a).
fof(goal,conjecture,p(a)).
