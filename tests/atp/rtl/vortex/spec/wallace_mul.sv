// Stands for the Wallace-tree multiplier once lemma `mul` has shown it to be one.
module VX_wallace_mul #(parameter N = 8, parameter P = 2 * N, parameter CPA_KS = 1) (
    input  wire [N-1:0] a, b,
    output wire [P-1:0] p
);
    assign p = a * b;
endmodule
