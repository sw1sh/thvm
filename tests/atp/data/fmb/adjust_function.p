% Status   : Satisfiable
% tile is a singleton. colour has exactly two elements.
% tag_tile is a user constant, so the fresh function must have another name.
tff(t_tile, type, tile: $tType).
tff(t_colour, type, colour: $tType).
tff(t_tag_tile, type, tag_tile: tile).
tff(t_r, type, red: colour).
tff(t_b, type, blue: colour).
tff(t_pick, type, pick: colour > tile).
tff(t_flip, type, flip: colour > colour).
tff(t_mark, type, mark: (tile * colour) > $o).
tff(one, axiom, ! [X:tile] : X = tag_tile).
tff(two, axiom, ! [C:colour] : (C = red | C = blue)).
tff(diff, axiom, red != blue).
tff(fwd, axiom, flip(red) = blue).
tff(bwd, axiom, flip(blue) = red).
tff(pos, axiom, mark(pick(red),flip(red))).
tff(neg, axiom, ~mark(pick(blue),flip(blue))).
tff(witness, axiom, ? [T:tile] : mark(T,blue)).
