% SZS output start Proof for input
tff(proof_witness_0,type,sk0:($int*$int*$int)>$int).
tff(proof_witness_1,type,sk1:($int*$int*$int)>$int).
tff(proof_witness_2,type,sk2:($int*$int*$int)>$int).
tff(proof_witness_3,type,sk3:$int).
tff(proof_witness_4,type,sk4:$int).
tff(proof_witness_5,type,sk5:$int).
tff(proof_guard_1,type,spl65:$o).
tff(proof_guard_8,type,spl20:$o).
tff(proof_guard_12,type,spl36:$o).
tff(proof_guard_17,type,spl66:$o).
tff(proof_guard_20,type,spl62:$o).
tff(proof_guard_33,type,spl7:$o).
tff(proof_guard_36,type,spl64:$o).
tff(proof_guard_39,type,spl63:$o).
tff(proof_guard_44,type,spl67:$o).
tff(proof_guard_48,type,spl68:$o).
tff(proof_guard_53,type,spl237:$o).
tff(proof_guard_55,type,spl238:$o).
tff(proof_guard_60,type,spl279:$o).
tff(proof_guard_63,type,spl239:$o).
tff(proof_guard_67,type,spl82:$o).
tff(proof_guard_73,type,spl180:$o).
tff(proof_guard_86,type,spl2:$o).
tff(proof_guard_94,type,spl84:$o).
tff(proof_guard_99,type,spl176:$o).
tff(proof_guard_103,type,spl140:$o).
tff(proof_guard_109,type,spl321:$o).
tff(proof_guard_111,type,spl322:$o).
tff(proof_guard_116,type,spl33:$o).
tff(proof_guard_122,type,spl24:$o).
tff(proof_guard_126,type,spl22:$o).
tff(proof_guard_135,type,spl0:$o).
tff(proof_guard_139,type,spl34:$o).
tff(proof_guard_147,type,spl357:$o).
tff(proof_guard_150,type,spl86:$o).
tff(proof_guard_160,type,spl1:$o).
tff(proof_guard_164,type,spl3:$o).
tff(proof_guard_168,type,spl6:$o).
tff(proof_guard_173,type,spl18:$o).
tff(proof_guard_180,type,spl32:$o).
tff(proof_guard_193,type,spl38:$o).
tff(proof_guard_195,type,spl60:$o).
tff(proof_guard_197,type,spl61:$o).
tff(proof_guard_210,type,spl78:$o).
tff(proof_guard_215,type,spl80:$o).
tff(proof_guard_233,type,spl146:$o).
tff(proof_guard_248,type,spl178:$o).
tff(proof_guard_252,type,spl112:$o).
tff(proof_guard_265,type,spl358:$o).
tff(proof_guard_273,type,spl360:$o).
tff(f5, axiom, (! [X:$int,Y:$int,N:$int] : (model_ub(X,Y,N) <=> (? [Z:$int] : (ub(X,Y,Z) & ~ ($less(N,summation(Z))))))), file('input', model_ub_3)).
tff(f5_nnf, plain, (! [X:$int,Y:$int,N:$int] : ((~ (model_ub(X,Y,N)) | (? [Z:$int] : (ub(X,Y,Z) & ~ ($less(N,summation(Z)))))) & (model_ub(X,Y,N) | (! [Z:$int] : (~ (ub(X,Y,Z)) | $less(N,summation(Z))))))), inference(nnf_transformation, [status(thm)], [f5])).
tff(f5_sk, plain, (! [X:$int,Y:$int,N:$int,X4:$int] : ((~ (model_ub(X,Y,N)) | (ub(X,Y,sk0(X,Y,N)) & ~ ($less(N,summation(sk0(X,Y,N)))))) & (model_ub(X,Y,N) | (~ (ub(X,Y,X4)) | $less(N,summation(X4)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk0]), bind(Z,sk0(X,Y,N))], [f5_nnf])).
tff(f7, axiom, (! [X:$int,Y:$int,N:$int] : (minsol_model_ub(X,Y,N) <=> (model_ub(X,Y,N) & (! [Z:$int] : (model_ub(X,Y,Z) => ~ ($less(Z,N))))))), file('input', minsol_model_ub)).
tff(f7_nnf, plain, (! [X:$int,Y:$int,N:$int] : ((~ (minsol_model_ub(X,Y,N)) | (model_ub(X,Y,N) & (! [Z:$int] : (~ (model_ub(X,Y,Z)) | ~ ($less(Z,N)))))) & (minsol_model_ub(X,Y,N) | (~ (model_ub(X,Y,N)) | (? [Z:$int] : (model_ub(X,Y,Z) & $less(Z,N))))))), inference(nnf_transformation, [status(thm)], [f7])).
tff(f7_sk, plain, (! [X:$int,Y:$int,N:$int,Z:$int] : ((~ (minsol_model_ub(X,Y,N)) | (model_ub(X,Y,N) & (~ (model_ub(X,Y,Z)) | ~ ($less(Z,N))))) & (minsol_model_ub(X,Y,N) | (~ (model_ub(X,Y,N)) | (model_ub(X,Y,sk2(X,Y,N)) & $less(sk2(X,Y,N),N)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk2]), bind(Z,sk2(X,Y,N))], [f7_nnf])).
tff(f8, conjecture, (! [X:$int,Y:$int,Z:$int] : (minsol_model_ub(X,Y,Z) <=> minsol_model_max(X,Y,Z))), file('input', max_is_ub_1)).
tff(f8_neg, negated_conjecture, ~ ((! [X:$int,Y:$int,Z:$int] : (minsol_model_ub(X,Y,Z) <=> minsol_model_max(X,Y,Z)))), inference(negated_conjecture, [status(cth)], [f8])).
tff(f8_sk, plain, ((minsol_model_ub(sk3,sk4,sk5) & ~ (minsol_model_max(sk3,sk4,sk5))) | (~ (minsol_model_ub(sk3,sk4,sk5)) & minsol_model_max(sk3,sk4,sk5))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk3,sk4,sk5]), bind(X,sk3), bind(Y,sk4), bind(Z,sk5)], [f8_neg])).
tff(p229, plain, (~ ($less(sk5,summation(sk3))) | ($less(summation(sk0(sk3,sk4,sk5)),summation(sk3)) | summation(sk0(sk3,sk4,sk5)) != sk5)), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef65, definition, (spl65 <=> $less(sk5,summation(sk3))), introduced(definition, [new_symbols(naming, [spl65])], [avatar_definition])).
tff(p194, plain, ($less(sk5,summation(sk3)) | ~ (spl65)), inference(avatar_component_clause, [status(thm)], [sdef65])).
tff(p230, plain, ($less(summation(sk0(sk3,sk4,sk5)),summation(sk3)) | (summation(sk0(sk3,sk4,sk5)) != sk5 | ~ (spl65))), inference(resolution, [status(thm)], [p229, p194])).
tff(f0, axiom, (! [X:$int,Y:$int] : (~ ($less(Y,X)) <=> ~ ($less(summation(Y),summation(X))))), file('input', summation_monotone)).
tff(c0, plain, (! [X1:$int,X0:$int] : ($less(X1,X0) | ~ ($less(summation(X1),summation(X0))))), inference(cnf_transformation, [status(thm)], [f0])).
tff(sdef20, definition, (spl20 <=> ~ ($less(sk0(sk3,sk4,sk5),sk3))), introduced(definition, [new_symbols(naming, [spl20])], [avatar_definition])).
tff(p85, plain, (~ ($less(sk0(sk3,sk4,sk5),sk3)) | ~ (spl20)), inference(avatar_component_clause, [status(thm)], [sdef20])).
tff(p143, plain, (~ ($less(summation(sk0(sk3,sk4,sk5)),summation(sk3))) | ~ (spl20)), inference(resolution, [status(thm)], [c0, p85])).
tff(p231, plain, (summation(sk0(sk3,sk4,sk5)) != sk5 | (~ (spl20) | ~ (spl65))), inference(resolution, [status(thm)], [p230, p143])).
tff(sdef36, definition, (spl36 <=> summation(sk0(sk3,sk4,sk5)) = sk5), introduced(definition, [new_symbols(naming, [spl36])], [avatar_definition])).
tff(p129, plain, (summation(sk0(sk3,sk4,sk5)) = sk5 | ~ (spl36)), inference(avatar_component_clause, [status(thm)], [sdef36])).
tff(p232, plain, (~ (spl20) | (~ (spl36) | ~ (spl65))), inference(resolution, [status(thm)], [p231, p129])).
tff(sct38, plain, (~ (spl20) | (~ (spl36) | ~ (spl65))), inference(avatar_contradiction_clause, [status(thm)], [p232])).
tff(p373, plain, (~ ($less(sk4,sk3)) | ~ ($less(sk3,sk4))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef66, definition, (spl66 <=> $less(sk4,sk3)), introduced(definition, [new_symbols(naming, [spl66])], [avatar_definition])).
tff(p204, plain, ($less(sk4,sk3) | ~ (spl66)), inference(avatar_component_clause, [status(thm)], [sdef66])).
tff(p374, plain, (~ ($less(sk3,sk4)) | ~ (spl66)), inference(resolution, [status(thm)], [p373, p204])).
tff(sdef62, definition, (spl62 <=> $less(sk3,sk4)), introduced(definition, [new_symbols(naming, [spl62])], [avatar_definition])).
tff(p197, plain, ($less(sk3,sk4) | ~ (spl62)), inference(avatar_component_clause, [status(thm)], [sdef62])).
tff(p375, plain, (~ (spl62) | ~ (spl66)), inference(resolution, [status(thm)], [p374, p197])).
tff(sct66, plain, (~ (spl62) | ~ (spl66)), inference(avatar_contradiction_clause, [status(thm)], [p375])).
tff(c11, plain, (! [X0:$int,X1:$int,X2:$int,X4:$int] : (model_ub(X0,X1,X2) | (~ (ub(X0,X1,X4)) | $less(X2,summation(X4))))), inference(cnf_transformation, [status(esa)], [f5_sk])).
tff(f3, axiom, (! [X:$int,Y:$int,Z:$int] : (ub(X,Y,Z) <=> (~ ($less(Z,X)) & ~ ($less(Z,Y))))), file('input', ub)).
tff(c6, plain, (! [X0:$int,X1:$int,X2:$int] : (ub(X0,X1,X2) | ($less(X2,X0) | $less(X2,X1)))), inference(cnf_transformation, [status(thm)], [f3])).
tff(p91, plain, (! [X0:$int,X1:$int,X2:$int,X3:$int] : (model_ub(X0,X1,X2) | ($less(X2,summation(X3)) | ($less(X3,X0) | $less(X3,X1))))), inference(resolution, [status(thm)], [c11, c6])).
tff(sdef7, definition, (spl7 <=> ~ (model_ub(sk3,sk4,sk5))), introduced(definition, [new_symbols(naming, [spl7])], [avatar_definition])).
tff(p35, plain, (~ (model_ub(sk3,sk4,sk5)) | ~ (spl7)), inference(avatar_component_clause, [status(thm)], [sdef7])).
tff(p489, plain, (! [X0:$int] : ($less(sk5,summation(X0)) | ($less(X0,sk3) | ($less(X0,sk4) | ~ (spl7))))), inference(resolution, [status(thm)], [p91, p35])).
tff(sdef64, definition, (spl64 <=> ~ ($less(sk5,summation(sk3)))), introduced(definition, [new_symbols(naming, [spl64])], [avatar_definition])).
tff(p195, plain, (~ ($less(sk5,summation(sk3))) | ~ (spl64)), inference(avatar_component_clause, [status(thm)], [sdef64])).
tff(p490, plain, ($less(sk3,sk3) | ($less(sk3,sk4) | (~ (spl7) | ~ (spl64)))), inference(resolution, [status(thm)], [p489, p195])).
tff(sdef63, definition, (spl63 <=> ~ ($less(sk3,sk4))), introduced(definition, [new_symbols(naming, [spl63])], [avatar_definition])).
tff(p196, plain, (~ ($less(sk3,sk4)) | ~ (spl63)), inference(avatar_component_clause, [status(thm)], [sdef63])).
tff(p491, plain, ($less(sk3,sk3) | (~ (spl7) | (~ (spl63) | ~ (spl64)))), inference(resolution, [status(thm)], [p490, p196])).
tff(p492, plain, (~ (spl7) | (~ (spl63) | ~ (spl64))), inference(evaluation, [status(thm)], [p491, theory(arithmetic)])).
tff(sct85, plain, (~ (spl7) | (~ (spl63) | ~ (spl64))), inference(avatar_contradiction_clause, [status(thm)], [p492])).
tff(sdef67, definition, (spl67 <=> ~ ($less(sk4,sk3))), introduced(definition, [new_symbols(naming, [spl67])], [avatar_definition])).
tff(p203, plain, (~ ($less(sk4,sk3)) | ~ (spl67)), inference(avatar_component_clause, [status(thm)], [sdef67])).
tff(p537, plain, (! [X0:$int,X1:$int] : (model_ub(sk3,X0,X1) | ($less(X1,summation(sk4)) | ($less(sk4,X0) | ~ (spl67))))), inference(resolution, [status(thm)], [p91, p203])).
tff(p538, plain, ($less(sk5,summation(sk4)) | ($less(sk4,sk4) | (~ (spl7) | ~ (spl67)))), inference(resolution, [status(thm)], [p537, p35])).
tff(sdef68, definition, (spl68 <=> ~ ($less(sk5,summation(sk4)))), introduced(definition, [new_symbols(naming, [spl68])], [avatar_definition])).
tff(p202, plain, (~ ($less(sk5,summation(sk4))) | ~ (spl68)), inference(avatar_component_clause, [status(thm)], [sdef68])).
tff(p539, plain, ($less(sk4,sk4) | (~ (spl7) | (~ (spl67) | ~ (spl68)))), inference(resolution, [status(thm)], [p538, p202])).
tff(p540, plain, (~ (spl7) | (~ (spl67) | ~ (spl68))), inference(evaluation, [status(thm)], [p539, theory(arithmetic)])).
tff(sct90, plain, (~ (spl7) | (~ (spl67) | ~ (spl68))), inference(avatar_contradiction_clause, [status(thm)], [p540])).
tff(sdef237, definition, (spl237 <=> $less(sk3,sk3)), introduced(definition, [new_symbols(naming, [spl237])], [avatar_definition])).
tff(p840, plain, ($less(sk3,sk3) | ~ (spl237)), inference(avatar_component_clause, [status(thm)], [sdef237])).
tff(sdef238, definition, (spl238 <=> ~ ($less(sk3,sk3))), introduced(definition, [new_symbols(naming, [spl238])], [avatar_definition])).
tff(p839, plain, (~ ($less(sk3,sk3)) | ~ (spl238)), inference(avatar_component_clause, [status(thm)], [sdef238])).
tff(p841, plain, (~ (spl237) | ~ (spl238)), inference(resolution, [status(thm)], [p840, p839])).
tff(sct133, plain, (~ (spl237) | ~ (spl238)), inference(avatar_contradiction_clause, [status(thm)], [p841])).
tff(p1005, plain, ($less(summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))),summation(sk3)) | (~ ($less(sk2(sk3,sk4,sk5),summation(sk3))) | $less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5)))))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef279, definition, (spl279 <=> ~ ($less(summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))),summation(sk3)))), introduced(definition, [new_symbols(naming, [spl279])], [avatar_definition])).
tff(p982, plain, (~ ($less(summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))),summation(sk3))) | ~ (spl279)), inference(avatar_component_clause, [status(thm)], [sdef279])).
tff(p1006, plain, (~ ($less(sk2(sk3,sk4,sk5),summation(sk3))) | ($less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5)))) | ~ (spl279))), inference(resolution, [status(thm)], [p1005, p982])).
tff(sdef239, definition, (spl239 <=> $less(sk2(sk3,sk4,sk5),summation(sk3))), introduced(definition, [new_symbols(naming, [spl239])], [avatar_definition])).
tff(p844, plain, ($less(sk2(sk3,sk4,sk5),summation(sk3)) | ~ (spl239)), inference(avatar_component_clause, [status(thm)], [sdef239])).
tff(p1007, plain, ($less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5)))) | (~ (spl239) | ~ (spl279))), inference(resolution, [status(thm)], [p1006, p844])).
tff(c10, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (model_ub(X0,X1,X2)) | ~ ($less(X2,summation(sk0(X0,X1,X2)))))), inference(cnf_transformation, [status(esa)], [f5_sk])).
tff(sdef82, definition, (spl82 <=> model_ub(sk3,sk4,sk2(sk3,sk4,sk5))), introduced(definition, [new_symbols(naming, [spl82])], [avatar_definition])).
tff(p253, plain, (model_ub(sk3,sk4,sk2(sk3,sk4,sk5)) | ~ (spl82)), inference(avatar_component_clause, [status(thm)], [sdef82])).
tff(p619, plain, (~ ($less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))))) | ~ (spl82)), inference(resolution, [status(thm)], [c10, p253])).
tff(p1008, plain, (~ (spl82) | (~ (spl239) | ~ (spl279))), inference(resolution, [status(thm)], [p1007, p619])).
tff(sct161, plain, (~ (spl82) | (~ (spl239) | ~ (spl279))), inference(avatar_contradiction_clause, [status(thm)], [p1008])).
tff(p1050, plain, ($less(summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))),summation(sk4)) | (~ ($less(sk2(sk3,sk4,sk5),summation(sk4))) | $less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5)))))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef180, definition, (spl180 <=> ~ ($less(sk0(sk3,sk4,sk2(sk3,sk4,sk5)),sk4))), introduced(definition, [new_symbols(naming, [spl180])], [avatar_definition])).
tff(p631, plain, (~ ($less(sk0(sk3,sk4,sk2(sk3,sk4,sk5)),sk4)) | ~ (spl180)), inference(avatar_component_clause, [status(thm)], [sdef180])).
tff(p1009, plain, (~ ($less(summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))),summation(sk4))) | ~ (spl180)), inference(resolution, [status(thm)], [c0, p631])).
tff(p1051, plain, (~ ($less(sk2(sk3,sk4,sk5),summation(sk4))) | ($less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5)))) | ~ (spl180))), inference(resolution, [status(thm)], [p1050, p1009])).
tff(f2, axiom, (! [X:$int,Y:$int] : (max(X,Y) = Y | ~ (~ ($less(Y,X))))), file('input', max_2)).
tff(c3, plain, (! [X0:$int,X1:$int] : (max(X0,X1) = X1 | $less(X1,X0))), inference(cnf_transformation, [status(thm)], [f2])).
tff(f4, axiom, (! [X:$int,Y:$int,N:$int] : (model_max(X,Y,N) <=> ~ ($less(N,summation(max(X,Y)))))), file('input', model_max_3)).
tff(c8, plain, (! [X0:$int,X1:$int,X2:$int] : (model_max(X0,X1,X2) | $less(X2,summation(max(X0,X1))))), inference(cnf_transformation, [status(thm)], [f4])).
tff(p61, plain, (! [X0:$int,X1:$int,X2:$int] : ($less(X0,X1) | (model_max(X1,X0,X2) | $less(X2,summation(X0))))), inference(superposition, [status(thm)], [c3, c8])).
tff(sdef2, definition, (spl2 <=> minsol_model_max(sk3,sk4,sk5)), introduced(definition, [new_symbols(naming, [spl2])], [avatar_definition])).
tff(p22, plain, (minsol_model_max(sk3,sk4,sk5) | ~ (spl2)), inference(avatar_component_clause, [status(thm)], [sdef2])).
tff(f6, axiom, (! [X:$int,Y:$int,N:$int] : (minsol_model_max(X,Y,N) <=> (model_max(X,Y,N) & (! [Z:$int] : (model_max(X,Y,Z) => ~ ($less(Z,N))))))), file('input', minsol_model_max)).
tff(f6_nnf, plain, (! [X:$int,Y:$int,N:$int] : ((~ (minsol_model_max(X,Y,N)) | (model_max(X,Y,N) & (! [Z:$int] : (~ (model_max(X,Y,Z)) | ~ ($less(Z,N)))))) & (minsol_model_max(X,Y,N) | (~ (model_max(X,Y,N)) | (? [Z:$int] : (model_max(X,Y,Z) & $less(Z,N))))))), inference(nnf_transformation, [status(thm)], [f6])).
tff(f6_sk, plain, (! [X:$int,Y:$int,N:$int,Z:$int] : ((~ (minsol_model_max(X,Y,N)) | (model_max(X,Y,N) & (~ (model_max(X,Y,Z)) | ~ ($less(Z,N))))) & (minsol_model_max(X,Y,N) | (~ (model_max(X,Y,N)) | (model_max(X,Y,sk1(X,Y,N)) & $less(sk1(X,Y,N),N)))))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk1]), bind(Z,sk1(X,Y,N))], [f6_nnf])).
tff(c13, plain, (! [X0:$int,X1:$int,X2:$int,X3:$int] : (~ (minsol_model_max(X0,X1,X2)) | (~ (model_max(X0,X1,X3)) | ~ ($less(X3,X2))))), inference(cnf_transformation, [status(esa)], [f6_sk])).
tff(p119, plain, (! [X0:$int] : (~ (model_max(sk3,sk4,X0)) | (~ ($less(X0,sk5)) | ~ (spl2)))), inference(resolution, [status(thm)], [p22, c13])).
tff(p478, plain, (! [X0:$int] : ($less(sk4,sk3) | ($less(X0,summation(sk4)) | (~ ($less(X0,sk5)) | ~ (spl2))))), inference(resolution, [status(thm)], [p61, p119])).
tff(sdef84, definition, (spl84 <=> $less(sk2(sk3,sk4,sk5),sk5)), introduced(definition, [new_symbols(naming, [spl84])], [avatar_definition])).
tff(p258, plain, ($less(sk2(sk3,sk4,sk5),sk5) | ~ (spl84)), inference(avatar_component_clause, [status(thm)], [sdef84])).
tff(p577, plain, ($less(sk4,sk3) | ($less(sk2(sk3,sk4,sk5),summation(sk4)) | (~ (spl2) | ~ (spl84)))), inference(resolution, [status(thm)], [p478, p258])).
tff(p578, plain, ($less(sk2(sk3,sk4,sk5),summation(sk4)) | (~ (spl2) | (~ (spl67) | ~ (spl84)))), inference(resolution, [status(thm)], [p577, p203])).
tff(p1052, plain, ($less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5)))) | (~ (spl2) | (~ (spl67) | (~ (spl84) | ~ (spl180))))), inference(resolution, [status(thm)], [p1051, p578])).
tff(sdef176, definition, (spl176 <=> ~ ($less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5)))))), introduced(definition, [new_symbols(naming, [spl176])], [avatar_definition])).
tff(p621, plain, (~ ($less(sk2(sk3,sk4,sk5),summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))))) | ~ (spl176)), inference(avatar_component_clause, [status(thm)], [sdef176])).
tff(p1053, plain, (~ (spl2) | (~ (spl67) | (~ (spl84) | (~ (spl176) | ~ (spl180))))), inference(resolution, [status(thm)], [p1052, p621])).
tff(sct170, plain, (~ (spl2) | (~ (spl67) | (~ (spl84) | (~ (spl176) | ~ (spl180))))), inference(avatar_contradiction_clause, [status(thm)], [p1053])).
tff(sdef140, definition, (spl140 <=> ~ (ub(sk3,sk4,sk4))), introduced(definition, [new_symbols(naming, [spl140])], [avatar_definition])).
tff(p457, plain, (~ (ub(sk3,sk4,sk4)) | ~ (spl140)), inference(avatar_component_clause, [status(thm)], [sdef140])).
tff(p1095, plain, ($less(sk4,sk3) | ($less(sk4,sk4) | ~ (spl140))), inference(resolution, [status(thm)], [c6, p457])).
tff(p1096, plain, ($less(sk4,sk4) | (~ (spl67) | ~ (spl140))), inference(resolution, [status(thm)], [p1095, p203])).
tff(p1097, plain, (~ (spl67) | ~ (spl140)), inference(evaluation, [status(thm)], [p1096, theory(arithmetic)])).
tff(sct176, plain, (~ (spl67) | ~ (spl140)), inference(avatar_contradiction_clause, [status(thm)], [p1097])).
tff(sdef321, definition, (spl321 <=> ~ ($less(sk1(sk3,sk4,sk5),summation(max(sk3,sk4))))), introduced(definition, [new_symbols(naming, [spl321])], [avatar_definition])).
tff(p1139, plain, (~ ($less(sk1(sk3,sk4,sk5),summation(max(sk3,sk4)))) | ~ (spl321)), inference(avatar_component_clause, [status(thm)], [sdef321])).
tff(sdef322, definition, (spl322 <=> $less(sk1(sk3,sk4,sk5),summation(max(sk3,sk4)))), introduced(definition, [new_symbols(naming, [spl322])], [avatar_definition])).
tff(p1138, plain, ($less(sk1(sk3,sk4,sk5),summation(max(sk3,sk4))) | ~ (spl322)), inference(avatar_component_clause, [status(thm)], [sdef322])).
tff(p1140, plain, (~ (spl321) | ~ (spl322)), inference(resolution, [status(thm)], [p1139, p1138])).
tff(sct183, plain, (~ (spl321) | ~ (spl322)), inference(avatar_contradiction_clause, [status(thm)], [p1140])).
tff(p2575, plain, (~ ($less(sk5,summation(sk4))) | ($less(sk5,summation(sk0(sk3,sk4,sk5))) | $less(summation(sk0(sk3,sk4,sk5)),summation(sk4)))), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef33, definition, (spl33 <=> ~ (model_max(sk3,sk4,sk5))), introduced(definition, [new_symbols(naming, [spl33])], [avatar_definition])).
tff(p115, plain, (~ (model_max(sk3,sk4,sk5)) | ~ (spl33)), inference(avatar_component_clause, [status(thm)], [sdef33])).
tff(p2543, plain, ($less(sk4,sk3) | ($less(sk5,summation(sk4)) | ~ (spl33))), inference(resolution, [status(thm)], [p61, p115])).
tff(p2544, plain, ($less(sk5,summation(sk4)) | (~ (spl33) | ~ (spl67))), inference(resolution, [status(thm)], [p2543, p203])).
tff(p2576, plain, ($less(sk5,summation(sk0(sk3,sk4,sk5))) | ($less(summation(sk0(sk3,sk4,sk5)),summation(sk4)) | (~ (spl33) | ~ (spl67)))), inference(resolution, [status(thm)], [p2575, p2544])).
tff(c1, plain, (! [X1:$int,X0:$int] : (~ ($less(X1,X0)) | $less(summation(X1),summation(X0)))), inference(cnf_transformation, [status(thm)], [f0])).
tff(sdef24, definition, (spl24 <=> ~ ($less(summation(sk5),summation(summation(sk0(sk3,sk4,sk5)))))), introduced(definition, [new_symbols(naming, [spl24])], [avatar_definition])).
tff(p96, plain, (~ ($less(summation(sk5),summation(summation(sk0(sk3,sk4,sk5))))) | ~ (spl24)), inference(avatar_component_clause, [status(thm)], [sdef24])).
tff(p913, plain, (~ ($less(sk5,summation(sk0(sk3,sk4,sk5)))) | ~ (spl24)), inference(resolution, [status(thm)], [c1, p96])).
tff(p2577, plain, ($less(summation(sk0(sk3,sk4,sk5)),summation(sk4)) | (~ (spl24) | (~ (spl33) | ~ (spl67)))), inference(resolution, [status(thm)], [p2576, p913])).
tff(sdef22, definition, (spl22 <=> ~ ($less(sk0(sk3,sk4,sk5),sk4))), introduced(definition, [new_symbols(naming, [spl22])], [avatar_definition])).
tff(p89, plain, (~ ($less(sk0(sk3,sk4,sk5),sk4)) | ~ (spl22)), inference(avatar_component_clause, [status(thm)], [sdef22])).
tff(p634, plain, (~ ($less(summation(sk0(sk3,sk4,sk5)),summation(sk4))) | ~ (spl22)), inference(resolution, [status(thm)], [c0, p89])).
tff(p2578, plain, (~ (spl22) | (~ (spl24) | (~ (spl33) | ~ (spl67)))), inference(resolution, [status(thm)], [p2577, p634])).
tff(sct362, plain, (~ (spl22) | (~ (spl24) | (~ (spl33) | ~ (spl67)))), inference(avatar_contradiction_clause, [status(thm)], [p2578])).
tff(c17, plain, (! [X0:$int,X1:$int,X2:$int,X3:$int] : (~ (minsol_model_ub(X0,X1,X2)) | (~ (model_ub(X0,X1,X3)) | ~ ($less(X3,X2))))), inference(cnf_transformation, [status(esa)], [f7_sk])).
tff(sdef0, definition, (spl0 <=> minsol_model_ub(sk3,sk4,sk5)), introduced(definition, [new_symbols(naming, [spl0])], [avatar_definition])).
tff(p24, plain, (minsol_model_ub(sk3,sk4,sk5) | ~ (spl0)), inference(avatar_component_clause, [status(thm)], [sdef0])).
tff(p40, plain, (! [X0:$int] : (~ (model_ub(sk3,sk4,X0)) | (~ ($less(X0,sk5)) | ~ (spl0)))), inference(resolution, [status(thm)], [c17, p24])).
tff(p1068, plain, (! [X0:$int,X1:$int] : (~ ($less(X0,sk5)) | ($less(X0,summation(X1)) | ($less(X1,sk3) | ($less(X1,sk4) | ~ (spl0)))))), inference(resolution, [status(thm)], [p40, p91])).
tff(sdef34, definition, (spl34 <=> $less(summation(sk0(sk3,sk4,sk5)),sk5)), introduced(definition, [new_symbols(naming, [spl34])], [avatar_definition])).
tff(p131, plain, ($less(summation(sk0(sk3,sk4,sk5)),sk5) | ~ (spl34)), inference(avatar_component_clause, [status(thm)], [sdef34])).
tff(p2848, plain, (! [X0:$int] : ($less(summation(sk0(sk3,sk4,sk5)),summation(X0)) | ($less(X0,sk3) | ($less(X0,sk4) | (~ (spl0) | ~ (spl34)))))), inference(resolution, [status(thm)], [p1068, p131])).
tff(p2849, plain, ($less(summation(sk0(sk3,sk4,sk5)),summation(sk0(sk3,sk4,sk5))) | ($less(sk0(sk3,sk4,sk5),sk4) | (~ (spl0) | (~ (spl20) | ~ (spl34))))), inference(resolution, [status(thm)], [p2848, p85])).
tff(p2850, plain, ($less(summation(sk0(sk3,sk4,sk5)),summation(sk0(sk3,sk4,sk5))) | (~ (spl0) | (~ (spl20) | (~ (spl22) | ~ (spl34))))), inference(resolution, [status(thm)], [p2849, p89])).
tff(p2851, plain, (~ (spl0) | (~ (spl20) | (~ (spl22) | ~ (spl34)))), inference(evaluation, [status(thm)], [p2850, theory(arithmetic)])).
tff(sct388, plain, (~ (spl0) | (~ (spl20) | (~ (spl22) | ~ (spl34)))), inference(avatar_contradiction_clause, [status(thm)], [p2851])).
tff(p3807, plain, (~ ($less(max(sk3,sk4),sk3)) | max(sk3,sk4) != sk3), inference(arithmetic_tautology, [status(thm)], [theory(arithmetic)])).
tff(sdef357, definition, (spl357 <=> $less(max(sk3,sk4),sk3)), introduced(definition, [new_symbols(naming, [spl357])], [avatar_definition])).
tff(p1271, plain, ($less(max(sk3,sk4),sk3) | ~ (spl357)), inference(avatar_component_clause, [status(thm)], [sdef357])).
tff(p3808, plain, (max(sk3,sk4) != sk3 | ~ (spl357)), inference(resolution, [status(thm)], [p3807, p1271])).
tff(sdef86, definition, (spl86 <=> max(sk3,sk4) = sk3), introduced(definition, [new_symbols(naming, [spl86])], [avatar_definition])).
tff(p266, plain, (max(sk3,sk4) = sk3 | ~ (spl86)), inference(avatar_component_clause, [status(thm)], [sdef86])).
tff(p3809, plain, (~ (spl86) | ~ (spl357)), inference(resolution, [status(thm)], [p3808, p266])).
tff(sct500, plain, (~ (spl86) | ~ (spl357)), inference(avatar_contradiction_clause, [status(thm)], [p3809])).
tff(c21, plain, (minsol_model_ub(sk3,sk4,sk5) | minsol_model_max(sk3,sk4,sk5)), inference(cnf_transformation, [status(esa)], [f8_sk])).
tff(ssp0, plain, (spl0 | spl2), inference(avatar_split_clause, [status(thm)], [c21, sdef0, sdef2])).
tff(sdef1, definition, (spl1 <=> ~ (minsol_model_ub(sk3,sk4,sk5))), introduced(definition, [new_symbols(naming, [spl1])], [avatar_definition])).
tff(ssp1, plain, (spl0 | spl1), inference(avatar_split_clause, [status(thm)], [p24, sdef0, sdef1])).
tff(c22, plain, (~ (minsol_model_max(sk3,sk4,sk5)) | ~ (minsol_model_ub(sk3,sk4,sk5))), inference(cnf_transformation, [status(esa)], [f8_sk])).
tff(p33, plain, (~ (minsol_model_max(sk3,sk4,sk5)) | ~ (spl0)), inference(resolution, [status(thm)], [c22, p24])).
tff(sdef3, definition, (spl3 <=> ~ (minsol_model_max(sk3,sk4,sk5))), introduced(definition, [new_symbols(naming, [spl3])], [avatar_definition])).
tff(ssp7, plain, (~ (spl0) | spl3), inference(avatar_split_clause, [status(thm)], [p33, sdef3])).
tff(c16, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (minsol_model_ub(X0,X1,X2)) | model_ub(X0,X1,X2))), inference(cnf_transformation, [status(esa)], [f7_sk])).
tff(p34, plain, (model_ub(sk3,sk4,sk5) | ~ (spl0)), inference(resolution, [status(thm)], [c16, p24])).
tff(sdef6, definition, (spl6 <=> model_ub(sk3,sk4,sk5)), introduced(definition, [new_symbols(naming, [spl6])], [avatar_definition])).
tff(ssp8, plain, (~ (spl0) | spl6), inference(avatar_split_clause, [status(thm)], [p34, sdef6])).
tff(p36, plain, (model_ub(sk3,sk4,sk5) | ~ (spl6)), inference(avatar_component_clause, [status(thm)], [sdef6])).
tff(ssp9, plain, (spl6 | spl7), inference(avatar_split_clause, [status(thm)], [p36, sdef6, sdef7])).
tff(p78, plain, (~ ($less(sk5,summation(sk0(sk3,sk4,sk5)))) | ~ (spl6)), inference(resolution, [status(thm)], [c10, p36])).
tff(sdef18, definition, (spl18 <=> ~ ($less(sk5,summation(sk0(sk3,sk4,sk5))))), introduced(definition, [new_symbols(naming, [spl18])], [avatar_definition])).
tff(ssp20, plain, (~ (spl6) | spl18), inference(avatar_split_clause, [status(thm)], [p78, sdef18])).
tff(p80, plain, (~ ($less(sk5,summation(sk0(sk3,sk4,sk5)))) | ~ (spl18)), inference(avatar_component_clause, [status(thm)], [sdef18])).
tff(p94, plain, (~ ($less(summation(sk5),summation(summation(sk0(sk3,sk4,sk5))))) | ~ (spl18)), inference(resolution, [status(thm)], [c0, p80])).
tff(ssp26, plain, (~ (spl18) | spl24), inference(avatar_split_clause, [status(thm)], [p94, sdef24])).
tff(c12, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (minsol_model_max(X0,X1,X2)) | model_max(X0,X1,X2))), inference(cnf_transformation, [status(esa)], [f6_sk])).
tff(p114, plain, (model_max(sk3,sk4,sk5) | ~ (spl2)), inference(resolution, [status(thm)], [c12, p22])).
tff(sdef32, definition, (spl32 <=> model_max(sk3,sk4,sk5)), introduced(definition, [new_symbols(naming, [spl32])], [avatar_definition])).
tff(ssp35, plain, (~ (spl2) | spl32), inference(avatar_split_clause, [status(thm)], [p114, sdef32])).
tff(p116, plain, (model_max(sk3,sk4,sk5) | ~ (spl32)), inference(avatar_component_clause, [status(thm)], [sdef32])).
tff(ssp36, plain, (spl32 | spl33), inference(avatar_split_clause, [status(thm)], [p116, sdef32, sdef33])).
tff(f1, axiom, (! [X:$int,Y:$int] : (max(X,Y) = X | ~ (~ ($less(X,Y))))), file('input', max_1)).
tff(c2, plain, (! [X0:$int,X1:$int] : (max(X0,X1) = X0 | $less(X0,X1))), inference(cnf_transformation, [status(thm)], [f1])).
tff(p53, plain, (! [X0:$int,X1:$int] : ($less(X0,X1) | (X0 = X1 | $less(X1,X0)))), inference(superposition, [status(thm)], [c3, c2])).
tff(p127, plain, ($less(summation(sk0(sk3,sk4,sk5)),sk5) | (summation(sk0(sk3,sk4,sk5)) = sk5 | ~ (spl18))), inference(resolution, [status(thm)], [p53, p80])).
tff(ssp38, plain, (~ (spl18) | (spl34 | spl36)), inference(avatar_split_clause, [status(thm)], [p127, sdef34, sdef36])).
tff(c7, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (model_max(X0,X1,X2)) | ~ ($less(X2,summation(max(X0,X1)))))), inference(cnf_transformation, [status(thm)], [f4])).
tff(p138, plain, (~ ($less(sk5,summation(max(sk3,sk4)))) | ~ (spl32)), inference(resolution, [status(thm)], [c7, p116])).
tff(sdef38, definition, (spl38 <=> ~ ($less(sk5,summation(max(sk3,sk4))))), introduced(definition, [new_symbols(naming, [spl38])], [avatar_definition])).
tff(ssp44, plain, (~ (spl32) | spl38), inference(avatar_split_clause, [status(thm)], [p138, sdef38])).
tff(sdef60, definition, (spl60 <=> ~ (ub(sk3,sk4,max(sk3,sk4)))), introduced(definition, [new_symbols(naming, [spl60])], [avatar_definition])).
tff(p191, plain, (~ (ub(sk3,sk4,max(sk3,sk4))) | ~ (spl60)), inference(avatar_component_clause, [status(thm)], [sdef60])).
tff(sdef61, definition, (spl61 <=> ub(sk3,sk4,max(sk3,sk4))), introduced(definition, [new_symbols(naming, [spl61])], [avatar_definition])).
tff(ssp67, plain, (spl60 | spl61), inference(avatar_split_clause, [status(thm)], [p191, sdef60, sdef61])).
tff(p140, plain, (~ ($less(sk5,summation(max(sk3,sk4)))) | ~ (spl38)), inference(avatar_component_clause, [status(thm)], [sdef38])).
tff(p193, plain, ($less(sk3,sk4) | (~ ($less(sk5,summation(sk3))) | ~ (spl38))), inference(superposition, [status(thm)], [c2, p140])).
tff(ssp68, plain, (~ (spl38) | (spl62 | spl64)), inference(avatar_split_clause, [status(thm)], [p193, sdef62, sdef64])).
tff(ssp69, plain, (spl62 | spl63), inference(avatar_split_clause, [status(thm)], [p197, sdef62, sdef63])).
tff(ssp70, plain, (spl64 | spl65), inference(avatar_split_clause, [status(thm)], [p195, sdef64, sdef65])).
tff(p200, plain, ($less(sk4,sk3) | (~ ($less(sk5,summation(sk4))) | ~ (spl38))), inference(superposition, [status(thm)], [c3, p140])).
tff(ssp71, plain, (~ (spl38) | (spl66 | spl68)), inference(avatar_split_clause, [status(thm)], [p200, sdef66, sdef68])).
tff(c14, plain, (! [X0:$int,X1:$int,X2:$int] : (minsol_model_max(X0,X1,X2) | (~ (model_max(X0,X1,X2)) | model_max(X0,X1,sk1(X0,X1,X2))))), inference(cnf_transformation, [status(esa)], [f6_sk])).
tff(p239, plain, (minsol_model_max(sk3,sk4,sk5) | (model_max(sk3,sk4,sk1(sk3,sk4,sk5)) | ~ (spl32))), inference(resolution, [status(thm)], [c14, p116])).
tff(p21, plain, (~ (minsol_model_max(sk3,sk4,sk5)) | ~ (spl3)), inference(avatar_component_clause, [status(thm)], [sdef3])).
tff(p240, plain, (model_max(sk3,sk4,sk1(sk3,sk4,sk5)) | (~ (spl3) | ~ (spl32))), inference(resolution, [status(thm)], [p239, p21])).
tff(sdef78, definition, (spl78 <=> model_max(sk3,sk4,sk1(sk3,sk4,sk5))), introduced(definition, [new_symbols(naming, [spl78])], [avatar_definition])).
tff(ssp87, plain, (~ (spl3) | (~ (spl32) | spl78)), inference(avatar_split_clause, [status(thm)], [p240, sdef78])).
tff(c15, plain, (! [X0:$int,X1:$int,X2:$int] : (minsol_model_max(X0,X1,X2) | (~ (model_max(X0,X1,X2)) | $less(sk1(X0,X1,X2),X2)))), inference(cnf_transformation, [status(esa)], [f6_sk])).
tff(p244, plain, (minsol_model_max(sk3,sk4,sk5) | ($less(sk1(sk3,sk4,sk5),sk5) | ~ (spl32))), inference(resolution, [status(thm)], [c15, p116])).
tff(p245, plain, ($less(sk1(sk3,sk4,sk5),sk5) | (~ (spl3) | ~ (spl32))), inference(resolution, [status(thm)], [p244, p21])).
tff(sdef80, definition, (spl80 <=> $less(sk1(sk3,sk4,sk5),sk5)), introduced(definition, [new_symbols(naming, [spl80])], [avatar_definition])).
tff(ssp89, plain, (~ (spl3) | (~ (spl32) | spl80)), inference(avatar_split_clause, [status(thm)], [p245, sdef80])).
tff(c18, plain, (! [X0:$int,X1:$int,X2:$int] : (minsol_model_ub(X0,X1,X2) | (~ (model_ub(X0,X1,X2)) | model_ub(X0,X1,sk2(X0,X1,X2))))), inference(cnf_transformation, [status(esa)], [f7_sk])).
tff(p23, plain, (~ (minsol_model_ub(sk3,sk4,sk5)) | ~ (spl1)), inference(avatar_component_clause, [status(thm)], [sdef1])).
tff(p250, plain, (~ (model_ub(sk3,sk4,sk5)) | (model_ub(sk3,sk4,sk2(sk3,sk4,sk5)) | ~ (spl1))), inference(resolution, [status(thm)], [c18, p23])).
tff(p251, plain, (model_ub(sk3,sk4,sk2(sk3,sk4,sk5)) | (~ (spl1) | ~ (spl6))), inference(resolution, [status(thm)], [p250, p36])).
tff(ssp91, plain, (~ (spl1) | (~ (spl6) | spl82)), inference(avatar_split_clause, [status(thm)], [p251, sdef82])).
tff(c19, plain, (! [X0:$int,X1:$int,X2:$int] : (minsol_model_ub(X0,X1,X2) | (~ (model_ub(X0,X1,X2)) | $less(sk2(X0,X1,X2),X2)))), inference(cnf_transformation, [status(esa)], [f7_sk])).
tff(p255, plain, (~ (model_ub(sk3,sk4,sk5)) | ($less(sk2(sk3,sk4,sk5),sk5) | ~ (spl1))), inference(resolution, [status(thm)], [c19, p23])).
tff(p256, plain, ($less(sk2(sk3,sk4,sk5),sk5) | (~ (spl1) | ~ (spl6))), inference(resolution, [status(thm)], [p255, p36])).
tff(ssp93, plain, (~ (spl1) | (~ (spl6) | spl84)), inference(avatar_split_clause, [status(thm)], [p256, sdef84])).
tff(p264, plain, (max(sk3,sk4) = sk3 | ~ (spl63)), inference(resolution, [status(thm)], [c2, p196])).
tff(ssp96, plain, (~ (spl63) | spl86), inference(avatar_split_clause, [status(thm)], [p264, sdef86])).
tff(p60, plain, (! [X0:$int,X1:$int,X2:$int] : ($less(X0,X1) | (model_max(X0,X1,X2) | $less(X2,summation(X0))))), inference(superposition, [status(thm)], [c2, c8])).
tff(p466, plain, (! [X0:$int] : (model_max(sk3,sk4,X0) | ($less(X0,summation(sk3)) | ~ (spl63)))), inference(resolution, [status(thm)], [p60, p196])).
tff(p467, plain, (model_max(sk3,sk4,sk5) | (~ (spl63) | ~ (spl64))), inference(resolution, [status(thm)], [p466, p195])).
tff(ssp164, plain, (~ (spl63) | (~ (spl64) | spl32)), inference(avatar_split_clause, [status(thm)], [p467, sdef32])).
tff(p468, plain, (! [X0:$int] : ($less(sk3,sk4) | ($less(X0,summation(sk3)) | (~ ($less(X0,sk5)) | ~ (spl2))))), inference(resolution, [status(thm)], [p60, p119])).
tff(sdef146, definition, (spl146 <=> (! [X0:$int] : ($less(X0,summation(sk3)) | ~ ($less(X0,sk5))))), introduced(definition, [new_symbols(naming, [spl146])], [avatar_definition])).
tff(ssp165, plain, (~ (spl2) | (spl62 | spl146)), inference(avatar_split_clause, [status(thm)], [p468, sdef62, sdef146])).
tff(p510, plain, (~ ($less(sk4,sk3)) | ~ (spl62)), inference(resolution, [status(thm)], [p373, p197])).
tff(ssp173, plain, (~ (spl62) | spl67), inference(avatar_split_clause, [status(thm)], [p510, sdef67])).
tff(c9, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (model_ub(X0,X1,X2)) | ub(X0,X1,sk0(X0,X1,X2)))), inference(cnf_transformation, [status(esa)], [f5_sk])).
tff(c4, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (ub(X0,X1,X2)) | ~ ($less(X2,X0)))), inference(cnf_transformation, [status(thm)], [f3])).
tff(p76, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (model_ub(X0,X1,X2)) | ~ ($less(sk0(X0,X1,X2),X0)))), inference(resolution, [status(thm)], [c9, c4])).
tff(p558, plain, (~ ($less(sk0(sk3,sk4,sk5),sk3)) | ~ (spl6)), inference(resolution, [status(thm)], [p76, p36])).
tff(ssp188, plain, (~ (spl6) | spl20), inference(avatar_split_clause, [status(thm)], [p558, sdef20])).
tff(c5, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (ub(X0,X1,X2)) | ~ ($less(X2,X1)))), inference(cnf_transformation, [status(thm)], [f3])).
tff(p77, plain, (! [X0:$int,X1:$int,X2:$int] : (~ (model_ub(X0,X1,X2)) | ~ ($less(sk0(X0,X1,X2),X1)))), inference(resolution, [status(thm)], [c9, c5])).
tff(p559, plain, (~ ($less(sk0(sk3,sk4,sk5),sk4)) | ~ (spl6)), inference(resolution, [status(thm)], [p77, p36])).
tff(ssp189, plain, (~ (spl6) | spl22), inference(avatar_split_clause, [status(thm)], [p559, sdef22])).
tff(ssp209, plain, (~ (spl82) | spl176), inference(avatar_split_clause, [status(thm)], [p619, sdef176])).
tff(p625, plain, (~ ($less(sk0(sk3,sk4,sk2(sk3,sk4,sk5)),sk3)) | ~ (spl82)), inference(resolution, [status(thm)], [p76, p253])).
tff(sdef178, definition, (spl178 <=> ~ ($less(sk0(sk3,sk4,sk2(sk3,sk4,sk5)),sk3))), introduced(definition, [new_symbols(naming, [spl178])], [avatar_definition])).
tff(ssp212, plain, (~ (spl82) | spl178), inference(avatar_split_clause, [status(thm)], [p625, sdef178])).
tff(p629, plain, (~ ($less(sk0(sk3,sk4,sk2(sk3,sk4,sk5)),sk4)) | ~ (spl82)), inference(resolution, [status(thm)], [p77, p253])).
tff(ssp214, plain, (~ (spl82) | spl180), inference(avatar_split_clause, [status(thm)], [p629, sdef180])).
tff(sdef112, definition, (spl112 <=> ~ (ub(sk3,sk4,sk3))), introduced(definition, [new_symbols(naming, [spl112])], [avatar_definition])).
tff(p351, plain, (~ (ub(sk3,sk4,sk3)) | ~ (spl112)), inference(avatar_component_clause, [status(thm)], [sdef112])).
tff(p838, plain, ($less(sk3,sk3) | ($less(sk3,sk4) | ~ (spl112))), inference(resolution, [status(thm)], [p351, c6])).
tff(ssp289, plain, (~ (spl112) | (spl62 | spl237)), inference(avatar_split_clause, [status(thm)], [p838, sdef62, sdef237])).
tff(p469, plain, (! [X0:$int] : ($less(X0,summation(sk3)) | (~ ($less(X0,sk5)) | ~ (spl146)))), inference(avatar_component_clause, [status(thm)], [sdef146])).
tff(p842, plain, ($less(sk2(sk3,sk4,sk5),summation(sk3)) | (~ (spl84) | ~ (spl146))), inference(resolution, [status(thm)], [p469, p258])).
tff(ssp291, plain, (~ (spl84) | (~ (spl146) | spl239)), inference(avatar_split_clause, [status(thm)], [p842, sdef239])).
tff(p627, plain, (~ ($less(sk0(sk3,sk4,sk2(sk3,sk4,sk5)),sk3)) | ~ (spl178)), inference(avatar_component_clause, [status(thm)], [sdef178])).
tff(p980, plain, (~ ($less(summation(sk0(sk3,sk4,sk2(sk3,sk4,sk5))),summation(sk3))) | ~ (spl178)), inference(resolution, [status(thm)], [c0, p627])).
tff(ssp341, plain, (~ (spl178) | spl279), inference(avatar_split_clause, [status(thm)], [p980, sdef279])).
tff(p242, plain, (model_max(sk3,sk4,sk1(sk3,sk4,sk5)) | ~ (spl78)), inference(avatar_component_clause, [status(thm)], [sdef78])).
tff(p1137, plain, (~ ($less(sk1(sk3,sk4,sk5),summation(max(sk3,sk4)))) | ~ (spl78)), inference(resolution, [status(thm)], [c7, p242])).
tff(ssp397, plain, (~ (spl78) | spl321), inference(avatar_split_clause, [status(thm)], [p1137, sdef321])).
tff(sdef358, definition, (spl358 <=> ~ ($less(max(sk3,sk4),sk3))), introduced(definition, [new_symbols(naming, [spl358])], [avatar_definition])).
tff(ssp446, plain, (spl357 | spl358), inference(avatar_split_clause, [status(thm)], [p1271, sdef357, sdef358])).
tff(p2411, plain, ($less(sk3,sk4) | (~ (ub(sk3,sk4,sk3)) | ~ (spl60))), inference(superposition, [status(thm)], [c2, p191])).
tff(ssp800, plain, (~ (spl60) | (spl62 | spl112)), inference(avatar_split_clause, [status(thm)], [p2411, sdef62, sdef112])).
tff(p2412, plain, ($less(sk4,sk3) | (~ (ub(sk3,sk4,sk4)) | ~ (spl60))), inference(superposition, [status(thm)], [c3, p191])).
tff(ssp801, plain, (~ (spl60) | (spl66 | spl140)), inference(avatar_split_clause, [status(thm)], [p2412, sdef66, sdef140])).
tff(p190, plain, (ub(sk3,sk4,max(sk3,sk4)) | ~ (spl61)), inference(avatar_component_clause, [status(thm)], [sdef61])).
tff(p2416, plain, (~ ($less(max(sk3,sk4),sk4)) | ~ (spl61)), inference(resolution, [status(thm)], [c5, p190])).
tff(sdef360, definition, (spl360 <=> ~ ($less(max(sk3,sk4),sk4))), introduced(definition, [new_symbols(naming, [spl360])], [avatar_definition])).
tff(ssp805, plain, (~ (spl61) | spl360), inference(avatar_split_clause, [status(thm)], [p2416, sdef360])).
tff(p1270, plain, (~ ($less(max(sk3,sk4),sk3)) | ~ (spl358)), inference(avatar_component_clause, [status(thm)], [sdef358])).
tff(p3793, plain, (! [X0:$int] : (~ ($less(X0,sk5)) | ($less(X0,summation(max(sk3,sk4))) | ($less(max(sk3,sk4),sk4) | (~ (spl0) | ~ (spl358)))))), inference(resolution, [status(thm)], [p1068, p1270])).
tff(p247, plain, ($less(sk1(sk3,sk4,sk5),sk5) | ~ (spl80)), inference(avatar_component_clause, [status(thm)], [sdef80])).
tff(p3794, plain, ($less(sk1(sk3,sk4,sk5),summation(max(sk3,sk4))) | ($less(max(sk3,sk4),sk4) | (~ (spl0) | (~ (spl80) | ~ (spl358))))), inference(resolution, [status(thm)], [p3793, p247])).
tff(p1268, plain, (~ ($less(max(sk3,sk4),sk4)) | ~ (spl360)), inference(avatar_component_clause, [status(thm)], [sdef360])).
tff(p3795, plain, ($less(sk1(sk3,sk4,sk5),summation(max(sk3,sk4))) | (~ (spl0) | (~ (spl80) | (~ (spl358) | ~ (spl360))))), inference(resolution, [status(thm)], [p3794, p1268])).
tff(ssp1239, plain, (~ (spl0) | (~ (spl80) | (~ (spl358) | (~ (spl360) | spl322)))), inference(avatar_split_clause, [status(thm)], [p3795, sdef322])).
tff(p3805, plain, ($less(sk3,sk4) | (~ ($less(sk3,sk3)) | ~ (spl358))), inference(superposition, [status(thm)], [c2, p1270])).
tff(ssp1242, plain, (~ (spl358) | (spl62 | spl238)), inference(avatar_split_clause, [status(thm)], [p3805, sdef62, sdef238])).
tff(p3817, plain, ($less(sk4,sk3) | ~ (spl357)), inference(superposition, [status(thm)], [c3, p1271])).
tff(ssp1245, plain, (~ (spl357) | spl66), inference(avatar_split_clause, [status(thm)], [p3817, sdef66])).
tff(sat_ref, plain, $false, inference(avatar_sat_refutation, [status(thm)], [ssp0, ssp1, ssp7, ssp8, ssp9, ssp20, ssp26, ssp35, ssp36, ssp38, ssp44, ssp67, ssp68, ssp69, ssp70, ssp71, ssp87, ssp89, ssp91, ssp93, ssp96, ssp164, ssp165, ssp173, ssp188, ssp189, ssp209, ssp212, ssp214, ssp289, ssp291, ssp341, ssp397, ssp446, ssp800, ssp801, ssp805, ssp1239, ssp1242, ssp1245, sct38, sct66, sct85, sct90, sct133, sct161, sct170, sct176, sct183, sct362, sct388, sct500])).
% SZS output end Proof for input
