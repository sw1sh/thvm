// Stands for the comparison matrix once lemma `largest` has shown that it marks the first of the largest exponents.
module VX_tcu_tfr_max_exp #(parameter N = 5, parameter WIDTH = 8) (
    input  wire  [N-1:0][WIDTH-1:0] exponents,
    output logic [N-1:0]            sel_exp
);
    logic [WIDTH-1:0] top;
    always_comb begin
        top     = exponents[0];
        sel_exp = N'(1);
        for (int i = 1; i < N; i++) begin
            if (exponents[i] > top) begin
                top     = exponents[i];
                sel_exp = N'(1) << i;
            end
        end
    end
endmodule
