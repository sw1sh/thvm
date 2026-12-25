// Stands for the carry-save tree: its two outputs add up to the sum of the operands (lemmas `csa42` and `tree`), and
// what reads them depends on their sum alone (lemma `acc`).
module VX_csa_tree #(parameter N = 16, parameter W = 8, parameter K = 6, parameter BAL = 1, parameter S = W + $clog2(N)) (
    input  wire [N-1:0][W-1:0] operands,
    output wire [S-1:0]        sum, carry
);
    logic [S-1:0] v;
    always_comb begin
        v = S'(operands[0]);
        for (int i = 1; i < N; i++) begin
            v = v + S'(operands[i]);
        end
    end
    assign sum   = v;
    assign carry = '0;
endmodule
