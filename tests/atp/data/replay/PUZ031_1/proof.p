% SZS status Theorem for input
% SZS output start Proof for input
% SZS output start Proof for input
tff(proof_witness_1,type,sk1:snail>plant).
tff(f0, axiom, (! [X:animal] : ((! [Y:plant] : eats(X,plant_to_edible(Y))) | (! [Y1:animal] : ((much_smaller(Y1,X) & (? [Z:plant] : eats(Y1,plant_to_edible(Z)))) => eats(X,animal_to_edible(Y1)))))), file('input', pel47_7)).
tff(c0, plain, (! [X0:animal,X1:plant,X2:animal,X3:plant] : (eats(X0,plant_to_edible(X1)) | (~ (much_smaller(X2,X0)) | (~ (eats(X2,plant_to_edible(X3))) | eats(X0,animal_to_edible(X2)))))), inference(cnf_transformation, [status(thm)], [f0])).
tff(f1, axiom, (! [X:snail,Y:bird] : much_smaller(snail_to_animal(X),bird_to_animal(Y))), file('input', pel47_8)).
tff(c1, plain, (! [X0:snail,X1:bird] : much_smaller(snail_to_animal(X0),bird_to_animal(X1))), inference(cnf_transformation, [status(thm)], [f1])).
tff(p12, plain, (! [X0:bird,X1:plant,X2:snail,X3:plant] : (eats(bird_to_animal(X0),plant_to_edible(X1)) | (~ (eats(snail_to_animal(X2),plant_to_edible(X3))) | eats(bird_to_animal(X0),animal_to_edible(snail_to_animal(X2)))))), inference(resolution, [status(thm)], [c0, c1])).
tff(f10, axiom, (! [X:snail] : (? [Y:plant] : eats(snail_to_animal(X),plant_to_edible(Y)))), file('input', pel47_14a)).
tff(f10_nnf, plain, (! [X:snail] : (? [Y:plant] : eats(snail_to_animal(X),plant_to_edible(Y)))), inference(nnf_transformation, [status(thm)], [f10])).
tff(f10_sk, plain, (! [X:snail] : eats(snail_to_animal(X),plant_to_edible(sk1(X)))), inference(skolemisation, [status(esa), new_symbols(skolem, [sk1]), bind(Y,sk1(X))], [f10_nnf])).
tff(c10, plain, (! [X0:snail] : eats(snail_to_animal(X0),plant_to_edible(sk1(X0)))), inference(cnf_transformation, [status(esa)], [f10_sk])).
tff(p15, plain, (! [X0:bird,X1:plant,X2:snail] : (eats(bird_to_animal(X0),plant_to_edible(X1)) | eats(bird_to_animal(X0),animal_to_edible(snail_to_animal(X2))))), inference(resolution, [status(thm)], [p12, c10])).
tff(f8, axiom, (! [X:bird,Y:snail] : ~ (eats(bird_to_animal(X),animal_to_edible(snail_to_animal(Y))))), file('input', pel47_13)).
tff(c8, plain, (! [X0:bird,X1:snail] : ~ (eats(bird_to_animal(X0),animal_to_edible(snail_to_animal(X1))))), inference(cnf_transformation, [status(thm)], [f8])).
tff(p17, plain, (! [X0:bird,X1:plant] : eats(bird_to_animal(X0),plant_to_edible(X1))), inference(resolution, [status(thm)], [p15, c8])).
tff(f3, axiom, (! [X:bird,Y:fox] : much_smaller(bird_to_animal(X),fox_to_animal(Y))), file('input', pel47_9)).
tff(c3, plain, (! [X0:bird,X1:fox] : much_smaller(bird_to_animal(X0),fox_to_animal(X1))), inference(cnf_transformation, [status(thm)], [f3])).
tff(p13, plain, (! [X0:fox,X1:plant,X2:bird,X3:plant] : (eats(fox_to_animal(X0),plant_to_edible(X1)) | (~ (eats(bird_to_animal(X2),plant_to_edible(X3))) | eats(fox_to_animal(X0),animal_to_edible(bird_to_animal(X2)))))), inference(resolution, [status(thm)], [c0, c3])).
tff(p19, plain, (! [X0:fox,X1:plant,X2:bird] : (eats(fox_to_animal(X0),plant_to_edible(X1)) | eats(fox_to_animal(X0),animal_to_edible(bird_to_animal(X2))))), inference(resolution, [status(thm)], [p17, p13])).
tff(f11, conjecture, (? [X:animal,Y:animal,Z:grain] : (eats(Y,plant_to_edible(grain_to_plant(Z))) & eats(X,animal_to_edible(Y)))), file('input', pel47)).
tff(f11_neg, negated_conjecture, ~ ((? [X:animal,Y:animal,Z:grain] : (eats(Y,plant_to_edible(grain_to_plant(Z))) & eats(X,animal_to_edible(Y))))), inference(negated_conjecture, [status(cth)], [f11])).
tff(f11_nnf, plain, (! [X:animal,Y:animal,Z:grain] : (~ (eats(Y,plant_to_edible(grain_to_plant(Z)))) | ~ (eats(X,animal_to_edible(Y))))), inference(nnf_transformation, [status(thm)], [f11_neg])).
tff(f11_sk, plain, (! [Y:animal,Z:grain,X:animal] : (~ (eats(Y,plant_to_edible(grain_to_plant(Z)))) | ~ (eats(X,animal_to_edible(Y))))), inference(skolemisation, [status(esa)], [f11_nnf])).
tff(c11, plain, (! [X1:animal,X2:grain,X0:animal] : (~ (eats(X1,plant_to_edible(grain_to_plant(X2)))) | ~ (eats(X0,animal_to_edible(X1))))), inference(cnf_transformation, [status(esa)], [f11_sk])).
tff(p18, plain, (! [X0:animal,X1:bird] : ~ (eats(X0,animal_to_edible(bird_to_animal(X1))))), inference(resolution, [status(thm)], [p17, c11])).
tff(p21, plain, (! [X0:fox,X1:plant] : eats(fox_to_animal(X0),plant_to_edible(X1))), inference(resolution, [status(thm)], [p19, p18])).
tff(f4, axiom, (! [X:fox,Y:wolf] : much_smaller(fox_to_animal(X),wolf_to_animal(Y))), file('input', pel47_10)).
tff(c4, plain, (! [X0:fox,X1:wolf] : much_smaller(fox_to_animal(X0),wolf_to_animal(X1))), inference(cnf_transformation, [status(thm)], [f4])).
tff(p14, plain, (! [X0:wolf,X1:plant,X2:fox,X3:plant] : (eats(wolf_to_animal(X0),plant_to_edible(X1)) | (~ (eats(fox_to_animal(X2),plant_to_edible(X3))) | eats(wolf_to_animal(X0),animal_to_edible(fox_to_animal(X2)))))), inference(resolution, [status(thm)], [c4, c0])).
tff(p23, plain, (! [X0:wolf,X1:plant,X2:fox] : (eats(wolf_to_animal(X0),plant_to_edible(X1)) | eats(wolf_to_animal(X0),animal_to_edible(fox_to_animal(X2))))), inference(resolution, [status(thm)], [p21, p14])).
tff(f6, axiom, (! [X:wolf,Y:grain] : ~ (eats(wolf_to_animal(X),plant_to_edible(grain_to_plant(Y))))), file('input', pel47_11a)).
tff(c6, plain, (! [X0:wolf,X1:grain] : ~ (eats(wolf_to_animal(X0),plant_to_edible(grain_to_plant(X1))))), inference(cnf_transformation, [status(thm)], [f6])).
tff(p25, plain, (! [X0:wolf,X1:fox] : eats(wolf_to_animal(X0),animal_to_edible(fox_to_animal(X1)))), inference(resolution, [status(thm)], [p23, c6])).
tff(p22, plain, (! [X0:animal,X1:fox] : ~ (eats(X0,animal_to_edible(fox_to_animal(X1))))), inference(resolution, [status(thm)], [p21, c11])).
tff(p26, plain, $false, inference(resolution, [status(thm)], [p25, p22])).
% SZS output end Proof for input
% SZS output end Proof for input
