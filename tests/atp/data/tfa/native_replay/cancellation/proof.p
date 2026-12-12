tff(f0,axiom,(p | $less($sum(c,x),$sum(y,c)) | $product(5,x) != $product(7,x)),file('input',guarded)).
tff(d,plain,(p | $less(x,y) | 0 != $product(2,x)),inference(cancellation,[status(thm)],[f0,theory(arithmetic)])).
tff(f1,axiom,~p,file('input',no_p)).
tff(d1,plain,($less(x,y) | 0 != $product(2,x)),inference(resolution,[status(thm)],[d,f1])).
tff(f2,axiom,~$less(x,y),file('input',no_bound)).
tff(d2,plain,0 != $product(2,x),inference(resolution,[status(thm)],[d1,f2])).
tff(f3,axiom,0 = $product(2,x),file('input',eq)).
tff(close,plain,$false,inference(resolution,[status(thm)],[d2,f3])).
