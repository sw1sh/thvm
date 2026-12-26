// Stands for one 4:2 compressor in lemma `tree`.
module VX_csa_42 #(parameter N = 4, parameter WIDTH_O = N + 2) (
    input  wire [N-1:0] a, b, c, d,
    output wire [WIDTH_O-1:0] sum, carry
);
    assign sum   = WIDTH_O'(a) + WIDTH_O'(b) + WIDTH_O'(c) + WIDTH_O'(d);
    assign carry = '0;
endmodule
