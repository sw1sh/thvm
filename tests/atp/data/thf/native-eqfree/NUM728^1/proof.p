% SZS output start Proof for input
fof(f1, axiom, (! [Xx1] : (! [Xn] : eq(Xx1,fr(ts(c1x(Xx1),Xn),ts(c2x(Xx1),Xn))))), file('input', satz40)).
fof(f1_nnf, plain, ! [Xx1,Xn] : (eq(Xx1,fr(ts(c1x(Xx1),Xn),ts(c2x(Xx1),Xn)))), inference(nnf_transformation, [status(thm)], [f1])).
fof(f1_sk, plain, ! [Xx1,Xn] : (eq(Xx1,fr(ts(c1x(Xx1),Xn),ts(c2x(Xx1),Xn)))), inference(skolemisation, [status(esa)], [f1_nnf])).
cnf(c1, plain, eq(X0,fr(ts(c1x(X0),X1),ts(c2x(X0),X1))), inference(cnf_transformation, [status(esa)], [f1_sk])).
fof(f0, axiom, (! [Xx] : (! [Xy] : (eq(Xx,Xy) => eq(Xy,Xx)))), file('input', satz38)).
fof(f0_nnf, plain, ! [Xx,Xy] : ((~(eq(Xx,Xy)) | eq(Xy,Xx))), inference(nnf_transformation, [status(thm)], [f0])).
fof(f0_sk, plain, ! [Xx,Xy] : ((~(eq(Xx,Xy)) | eq(Xy,Xx))), inference(skolemisation, [status(esa)], [f0_nnf])).
cnf(c0, plain, ~eq(X0,X1) | eq(X1,X0), inference(cnf_transformation, [status(esa)], [f0_sk])).
fof(f2, conjecture, eq(fr(ts(c1x(x),n),ts(c2x(x),n)),x), file('input', satz40a)).
fof(f2_neg, negated_conjecture, ~(eq(fr(ts(c1x(x),n),ts(c2x(x),n)),x)), inference(negated_conjecture, [status(cth)], [f2])).
fof(f2_nnf, plain, ~(eq(fr(ts(c1x(x),n),ts(c2x(x),n)),x)), inference(nnf_transformation, [status(thm)], [f2_neg])).
fof(f2_sk, plain, ~(eq(fr(ts(c1x(x),n),ts(c2x(x),n)),x)), inference(skolemisation, [status(esa)], [f2_nnf])).
cnf(c2, plain, ~eq(fr(ts(c1x(x),n),ts(c2x(x),n)),x), inference(cnf_transformation, [status(esa)], [f2_sk])).
cnf(p3, plain, ~eq(x,fr(ts(c1x(x),n),ts(c2x(x),n))), inference(resolution, [status(thm)], [c0, c2])).
cnf(p4, plain, $false, inference(resolution, [status(thm)], [c1, p3])).
% SZS output end Proof for input
