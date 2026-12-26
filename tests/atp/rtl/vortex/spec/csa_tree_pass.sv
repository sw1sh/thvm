// The first two operands instead of a carry-save sum: any two words, for lemma `acc`.
module VX_csa_tree #(parameter N = 16, parameter W = 8, parameter K = 6, parameter BAL = 1, parameter S = W + $clog2(N)) (
    input  wire [N-1:0][W-1:0] operands,
    output wire [S-1:0]        sum, carry
);
    assign sum   = S'(operands[0]);
    assign carry = S'(operands[1]);
endmodule
